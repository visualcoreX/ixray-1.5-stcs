#include "stdafx.h"
#pragma hdrstop

#include "../xrEngine/xrLevel.h"

#include "SoundRender_Core.h"
#include "SoundRender_Source.h"
#include "SoundRender_Emitter.h"

#include <AL/efx.h>

int		psSoundTargets			= 64;	// 32 ran out once shots stopped cutting each other off
Flags32	psSoundFlags			= {ss_Hardware | ss_EFX | ss_ConvReverb};
float	psSoundReverbGain		= 1.0f;
int		psSoundReverbSpace		= -1;
char	psSoundReverbIR[srs_count][SND_REVERB_IR_LEN]	= { "", "", "" };
// The sounds and the reverb's impulse responses are all 44.1 kHz. Left to itself OpenAL Soft mixes at whatever
// the output device is set to in Windows, and the convolution reverb's cost grows with the square of that rate:
// a device at 192 kHz made it ~16 times heavier than at 48 kHz, more than a core, and the mixer fell behind
// (choppy sound, and every play/stop waited on it: 100 ms sound updates). Windows converts the 44.1 kHz stream.
int		psSoundMixRate			= 44100;
float	psSoundOcclusionScale	= 0.5f;
float	psSoundCull				= 0.01f;
float	psSoundRolloff			= 0.75f;
u32		psSoundModel			= 0;
float	psSoundVEffects			= 1.0f;
float	psSoundVFactor			= 1.0f;

float	psSoundVMusic			= 1.0f;
int		psSoundCacheSizeMB		= 32;

CSoundRender_Core*				SoundRender = nullptr;
CSound_manager_interface*		Sound		= nullptr;

CSoundRender_Core::CSoundRender_Core	()
{
	bPresent					= FALSE;
	bUserEnvironment			= FALSE;
	geom_MODEL					= NULL;
	geom_ENV					= NULL;
	geom_SOM					= NULL;
	s_environment				= NULL;
	Handler						= NULL;
	s_targets_pu				= 0;
	s_emitters_u				= 0;
    e_current.set_identity		();
    e_target.set_identity		();
    bListenerMoved				= FALSE;
    bReady						= FALSE;
    bLocked						= FALSE;
	fTimer_Value				= Timer.GetElapsed_sec();
	fTimer_Delta				= 0.0f;
	m_iPauseCounter				= 1;
}

CSoundRender_Core::~CSoundRender_Core()
{
#ifdef _EDITOR
	ETOOLS::destroy_model		(geom_ENV);
	ETOOLS::destroy_model		(geom_SOM);
#else
	xr_delete					(geom_ENV);
	xr_delete					(geom_SOM);
#endif
}

void CSoundRender_Core::_initialize(int stage)
{
	Timer.Start					( );

    // load environment
	env_load					();
	atten_load					();
	reverb_load					();
	occlusion_load();

	bPresent					= TRUE;

	// Cache
	cache_bytes_per_line		= (sdef_target_block/8)*276400/1000;
    cache.initialize			(psSoundCacheSizeMB*1024,cache_bytes_per_line);

    bReady						= TRUE;
}

extern xr_vector<u8> g_target_temp_data;
void CSoundRender_Core::_clear	()
{
    bReady						= FALSE;
	cache.destroy				();
	env_unload					();

    // remove sources
	for (u32 sit=0; sit<s_sources.size(); sit++)
    	xr_delete				(s_sources[sit]);
    s_sources.clear				();
    
    // remove emmiters
	for (u32 eit=0; eit<s_emitters.size(); eit++)
    	xr_delete				(s_emitters[eit]);
    s_emitters.clear			();

	g_target_temp_data.clear	();
}

void CSoundRender_Core::stop_emitters()
{
	for (u32 eit=0; eit<s_emitters.size(); eit++)
		s_emitters[eit]->stop	(FALSE);
}

int CSoundRender_Core::pause_emitters(bool val)
{
	m_iPauseCounter				+= val?+1:-1;
	VERIFY						(m_iPauseCounter>=0);

	for (u32 it=0; it<s_emitters.size(); it++)
		((CSoundRender_Emitter*)s_emitters[it])->pause	(val,val?m_iPauseCounter:m_iPauseCounter+1);

	return m_iPauseCounter;
}

void CSoundRender_Core::env_load	()
{
	// Load environment
	string_path					fn;
	if (FS.exist(fn,"$game_data$",SNDENV_FILENAME))
	{
		s_environment				= xr_new<SoundEnvironment_LIB>();
		s_environment->Load			(fn);
		Msg							("SOUND: env library loaded: %s", fn);
	}
	else
	{
		// DIAGNOSTIC: with no library the zone ids read off the geometry cannot be resolved at all
		Msg							("! SOUND: env library NOT FOUND (%s) -- no reverb zones", SNDENV_FILENAME);
	}

	// Load geometry

	// Assosiate geometry
}

#define SNDATTEN_FILENAME	"sound_attenuation.ltx"
#define SNDATTEN_SECTION	"sound_attenuation"

// [sound_attenuation] maps sound paths to curve sections, e.g. "weapons\ak74\ak74_shoot = atten_shot".
// The path is matched against the start of the file name (no extension, relative to $game_sounds$),
// so one line covers every numbered variant or a whole folder; the longest match wins.
void CSoundRender_Core::atten_load	()
{
	s_atten_rules.clear			();

	string_path					fn;
	if (!FS.path_exist("$game_config$") || !FS.exist(fn,"$game_config$",SNDATTEN_FILENAME))
		return;

	CInifile					ini(fn);
	if (!ini.section_exist(SNDATTEN_SECTION))
	{
		Msg						("! SOUND: %s has no [%s] section", SNDATTEN_FILENAME, SNDATTEN_SECTION);
		return;
	}

	CInifile::Sect& S			= ini.r_section(SNDATTEN_SECTION);
	for (CInifile::SectCIt it=S.Data.begin(); it!=S.Data.end(); ++it)
	{
		LPCSTR profile			= *it->second;
		if (!profile || !ini.section_exist(profile))
		{
			Msg					("! SOUND: %s: '%s' refers to a missing section '%s'", SNDATTEN_FILENAME, *it->first, profile?profile:"");
			continue;
		}

		atten_rule				r;
		string_path				prefix;
		xr_strcpy				(prefix, *it->first);
		_strlwr					(prefix);
		for (char* c=prefix; *c; ++c)
			if (*c=='/')		*c = '\\';
		if (strext(prefix))		*strext(prefix) = 0;
		r.prefix				= prefix;

		CSoundRender_Attenuation& C = r.curve;
		C.profile				= profile;
		if (ini.line_exist(profile,"min_distance"))	C.min_distance	= ini.r_float(profile,"min_distance");
		if (ini.line_exist(profile,"max_distance"))	C.max_distance	= ini.r_float(profile,"max_distance");
		if (ini.line_exist(profile,"falloff_db"))	C.falloff_db	= ini.r_float(profile,"falloff_db");
		if (ini.line_exist(profile,"shoulder"))		C.shoulder		= ini.r_float(profile,"shoulder");
		clamp					(C.falloff_db, 0.f, 120.f);
		C.shoulder				= _max(C.shoulder, 0.f);

		s_atten_rules.push_back	(r);
	}

	struct longer_first { bool operator() (const atten_rule& a, const atten_rule& b) const { return a.prefix.size()>b.prefix.size(); } };
	std::stable_sort			(s_atten_rules.begin(), s_atten_rules.end(), longer_first());
	Msg							("SOUND: %d custom attenuation rule(s) loaded from %s", s_atten_rules.size(), SNDATTEN_FILENAME);
}

const CSoundRender_Attenuation* CSoundRender_Core::atten_find	(LPCSTR fname) const
{
	for (u32 it=0; it<s_atten_rules.size(); it++)
	{
		const xr_string& p		= s_atten_rules[it].prefix;
		if (0==strncmp(fname, p.c_str(), p.size()))
			return				&s_atten_rules[it].curve;
	}
	return						NULL;
}

#define SNDREVERB_FILENAME	"sound_reverb.ltx"

CSoundRender_Core::reverb_config::reverb_config()
{
	enabled						= false;
	fade_time					= 0.75f;
	rolloff						= 1.f;
	normalize					= true;
	exclude_tagged				= true;
	for (int i=0; i<srs_count; ++i)
	{
		gain[i]					= 0.3f;
		skip_ms[i]				= 0.f;
	}
}

// configs\sound_reverb.ltx -- see the file itself for what each key does
void CSoundRender_Core::reverb_load	()
{
	s_reverb					= reverb_config();

	string_path					fn;
	if (!FS.path_exist("$game_config$") || !FS.exist(fn,"$game_config$",SNDREVERB_FILENAME))
	{
		Msg						("SOUND: no %s, convolution reverb off", SNDREVERB_FILENAME);
		return;
	}

	CInifile					ini(fn);
	LPCSTR const				sect = "sound_reverb";
	if (!ini.section_exist(sect))
	{
		Msg						("! SOUND: %s has no [%s] section", SNDREVERB_FILENAME, sect);
		return;
	}

	static LPCSTR const			names[srs_count] = { "outdoor", "indoor", "underground" };
	for (int i=0; i<srs_count; ++i)
	{
		string64				key;
		xr_sprintf				(key, "ir_%s", names[i]);
		if (ini.line_exist(sect,key))
		{
			string_path			v;
			xr_strcpy			(v, ini.r_string(sect,key));
			_strlwr				(v);
			for (char* c=v; *c; ++c)
				if (*c=='/')	*c = '\\';
			if (strext(v))		*strext(v) = 0;
			s_reverb.ir[i]		= v;
		}
		xr_sprintf				(key, "gain_%s", names[i]);
		if (ini.line_exist(sect,key))	s_reverb.gain[i]	= ini.r_float(sect,key);
		xr_sprintf				(key, "skip_ms_%s", names[i]);
		if (ini.line_exist(sect,key))	s_reverb.skip_ms[i]	= ini.r_float(sect,key);
		clamp					(s_reverb.gain[i], 0.f, 4.f);
		clamp					(s_reverb.skip_ms[i], 0.f, 500.f);
	}
	if (ini.line_exist(sect,"fade_time"))				s_reverb.fade_time		= ini.r_float(sect,"fade_time");
	if (ini.line_exist(sect,"normalize"))				s_reverb.normalize		= !!ini.r_bool(sect,"normalize");
	if (ini.line_exist(sect,"exclude_indoor_tails"))	s_reverb.exclude_tagged	= !!ini.r_bool(sect,"exclude_indoor_tails");
	if (ini.line_exist(sect,"rolloff"))					s_reverb.rolloff		= ini.r_float(sect,"rolloff");
	s_reverb.fade_time			= _max(s_reverb.fade_time, 0.f);
	clamp						(s_reverb.rolloff, 0.f, 2.f);

	// the paths kept dry, matched against the start of a sound's name like sound_attenuation.ltx's
	if (ini.line_exist(sect,"exclude"))
	{
		LPCSTR					list = ini.r_string(sect,"exclude");
		string_path				item;
		for (int i=0, n=_GetItemCount(list); i<n; ++i)
		{
			_GetItem			(list, i, item);
			_Trim				(item);
			if (!item[0])		continue;
			_strlwr				(item);
			for (char* c=item; *c; ++c)
				if (*c=='/')	*c = '\\';
			s_reverb.exclude.push_back	(xr_string(item));
		}
	}

	// levels heard in one space throughout: "<level> = outdoor | indoor | underground"
	if (ini.section_exist("sound_reverb_levels"))
	{
		CInifile::Sect& S		= ini.r_section("sound_reverb_levels");
		for (CInifile::SectCIt it=S.Data.begin(); it!=S.Data.end(); ++it)
		{
			int					space = -1;
			for (int i=0; i<srs_count; ++i)
				if (it->second.size() && 0==xr_strcmp(*it->second, names[i]))	space = i;
			if (space<0)
			{
				Msg				("! SOUND: %s: level '%s' has an unknown space '%s'", SNDREVERB_FILENAME, *it->first, it->second.size()?*it->second:"");
				continue;
			}
			s_reverb.levels.push_back	(std::make_pair(it->first, space));
		}
	}

	s_reverb.enabled			= true;
	Msg							("SOUND: convolution reverb config loaded: %d excluded path(s), %d pinned level(s)", s_reverb.exclude.size(), s_reverb.levels.size());
}

bool CSoundRender_Core::reverb_excluded	(LPCSTR fname) const
{
	for (u32 it=0; it<s_reverb.exclude.size(); it++)
	{
		const xr_string& p		= s_reverb.exclude[it];
		if (0==strncmp(fname, p.c_str(), p.size()))
			return				true;
	}
	return						false;
}

int CSoundRender_Core::reverb_level_space	(LPCSTR level) const
{
	if (!level)					return -1;
	for (u32 it=0; it<s_reverb.levels.size(); it++)
		if (0==_stricmp(*s_reverb.levels[it].first, level))
			return				s_reverb.levels[it].second;
	return						-1;
}

void CSoundRender_Core::env_unload	()
{
	// Unload 
	if (s_environment)
		s_environment->Unload	();
	xr_delete					(s_environment);

	// Unload geometry
}

void CSoundRender_Core::_restart		()
{
	occlusion_load();
	cache.destroy				();
	cache.initialize			(psSoundCacheSizeMB*1024,cache_bytes_per_line);
	env_apply					();
}

void CSoundRender_Core::set_handler(sound_event* E)
{
	Handler			= E;
}

static SoundOcclusion read_occlusion(CInifile& ini, LPCSTR name, SoundOcclusion fallback)
{
	if (!ini.line_exist("materials", name))
		return fallback;
	LPCSTR text = ini.r_string("materials", name);
	SoundOcclusion value;
	char extra;
	if (!text || sscanf(text, "%f , %f %c", &value.gain, &value.gain_hf, &extra) != 2 ||
		!_valid(value.gain) || !_valid(value.gain_hf) ||
		value.gain < 0.f || value.gain > 1.f || value.gain_hf < 0.f || value.gain_hf > 1.f)
	{
		Msg("! SOUND: sound_occlusion.ltx: invalid gain, gain_hf for '%s', using fallback", name);
		return fallback;
	}
	return value;
}

void CSoundRender_Core::occlusion_load()
{
	s_occlusion.clear();
	s_occlusion_default = { psSoundOcclusionScale, 1.f };
	string_path file;
	if (!FS.path_exist("$game_config$") || !FS.exist(file, "$game_config$", "sound_occlusion.ltx"))
		return;
	CInifile ini(file);
	if (!ini.section_exist("materials") ||
		(ini.line_exist("occlusion", "enabled") && !ini.r_bool("occlusion", "enabled")))
	{
		Msg("SOUND: using legacy occlusion");
		return;
	}

	// xrGame maps IDs to the order in CGameMtlLibrary::Load, including dynamic
	// entries. Read just the names in that order, without linking xrSound to xrGame.
	if (!FS.exist(file, "$game_data$", "gamemtl.xr"))
		return;
	IReader* library = FS.r_open(file);
	if (!library) return;
	enum { version = 0x1000, materials = 0x1002, material_main = 0x1000 };
	if (library->find_chunk(version) && library->r_u16() == 1)
	{
		if (IReader* list = library->open_chunk(materials))
		{
			s_occlusion_default = read_occlusion(ini, "default", s_occlusion_default);
			u32 id;
			for (IReader* item = list->open_chunk_iterator(id); item; item = list->open_chunk_iterator(id, item))
			{
				SoundOcclusion value = s_occlusion_default;
				if (item->find_chunk(material_main))
				{
					item->r_u32(); // material ID, not the CFORM index
					xr_string name;
					item->r_stringZ(name);
					value = read_occlusion(ini, name.c_str(), value);
				}
				s_occlusion.push_back(value);
			}
			list->close();
		}
	}
	FS.r_close(library);
	Msg("SOUND: sound_occlusion.ltx: %u material indices, fallback %.2f / %.2f",
		u32(s_occlusion.size()), s_occlusion_default.gain, s_occlusion_default.gain_hf);
}

void CSoundRender_Core::set_geometry_occ(CDB::MODEL* M)
{
	geom_MODEL		= M;
}

void CSoundRender_Core::set_geometry_som(IReader* I)
{
#ifdef _EDITOR
	ETOOLS::destroy_model	(geom_SOM);
#else
	xr_delete				(geom_SOM);
#endif
	if (0==I)		return;

	// check version
	R_ASSERT		(I->find_chunk(0));
	u32 version		= I->r_u32(); 
	VERIFY2			(version==0,"Invalid SOM version");
	// load geometry	
	IReader* geom	= I->open_chunk(1); 
	VERIFY2			(geom,"Corrupted SOM file");
	// Load tris and merge them
	struct SOM_poly{
		Fvector3	v1;
		Fvector3	v2;
		Fvector3	v3;
		u32			b2sided;
		float		occ;
	};
	// Create AABB-tree
#ifdef _EDITOR    
	CDB::Collector*	CL			= ETOOLS::create_collector();
	while (!geom->eof()){
		SOM_poly				P;
		geom->r					(&P,sizeof(P));
        ETOOLS::collector_add_face_pd		(CL,P.v1,P.v2,P.v3,*(u32*)&P.occ,0.01f);
		if (P.b2sided)
			ETOOLS::collector_add_face_pd	(CL,P.v3,P.v2,P.v1,*(u32*)&P.occ,0.01f);
	}
	geom_SOM					= ETOOLS::create_model_cl(CL);
    ETOOLS::destroy_collector	(CL);
#else
	CDB::Collector				CL;			
	while (!geom->eof()){
		SOM_poly				P;
		geom->r					(&P,sizeof(P));
		CL.add_face_packed_D	(P.v1,P.v2,P.v3,*(u32*)&P.occ,0.01f);
		if (P.b2sided)
			CL.add_face_packed_D(P.v3,P.v2,P.v1,*(u32*)&P.occ,0.01f);
	}
	geom_SOM			= xr_new<CDB::MODEL> ();
	geom_SOM->build		(CL.getV(),int(CL.getVS()),CL.getT(),int(CL.getTS()));
#endif

	geom->close();
}

void CSoundRender_Core::set_geometry_env(IReader* I)
{
#ifdef _EDITOR
	ETOOLS::destroy_model	(geom_ENV);
#else
	xr_delete				(geom_ENV);
#endif
	if (0==I)				return;
	if (0==s_environment)	return;

	// Assosiate names
	xr_vector<u16>			ids;
	IReader*				names	= I->open_chunk(0);
	while (!names->eof())
	{
		string256			n;
		names->r_stringZ	(n,sizeof(n));
		int id				= s_environment->GetID(n);
		R_ASSERT			(id>=0);
		ids.push_back		(u16(id));
	}
	names->close		();

	// Load geometry
	IReader*			geom_ch	= I->open_chunk(1);
	
	u8*	_data			= (u8*)xr_malloc(geom_ch->length());
	
	Memory.mem_copy		(_data, geom_ch->pointer(), geom_ch->length() );

	IReader* geom		= xr_new<IReader>(_data, geom_ch->length(), 0);
	
	hdrCFORM			H;
	geom->r				(&H,sizeof(hdrCFORM));
	Fvector*	verts	= (Fvector*)geom->pointer();
	CDB::TRI*	tris	= (CDB::TRI*)(verts+H.vertcount);
	for (u32 it=0; it<H.facecount; it++)
	{
		CDB::TRI*	T	= tris+it;
		u16		id_front= (u16)((T->dummy&0x0000ffff)>>0);		//	front face
		u16		id_back	= (u16)((T->dummy&0xffff0000)>>16);		//	back face
		R_ASSERT		(id_front<(u16)ids.size());
		R_ASSERT		(id_back<(u16)ids.size());
		T->dummy		= u32(ids[id_back]<<16) | u32(ids[id_front]);
	}
#ifdef _EDITOR    
	geom_ENV			= ETOOLS::create_model(verts, H.vertcount, tris, H.facecount);
	env_apply			();
#else
	geom_ENV			= xr_new<CDB::MODEL> ();
	geom_ENV->build		(verts, H.vertcount, tris, H.facecount);
#endif
	geom_ch->close			();
	geom->close				();
	xr_free					(_data);
}

void	CSoundRender_Core::create				( ref_sound& S, const char* fName, esound_type sound_type, int game_type )
{
	if (!bPresent)		return;
    S._p				= xr_new<ref_sound_data>(fName,sound_type,game_type);
}

void	CSoundRender_Core::attach_tail				( ref_sound& S, const char* fName)
{
	if (!bPresent)		return;
	string_path			fn;
	xr_strcpy			(fn,fName);
    if (strext(fn))		*strext(fn)	= 0;
	if(S._p->fn_attached[0].size()&&S._p->fn_attached[1].size())
	{
#ifdef DEBUG
		Msg("! 2 file already in queue [%s][%s]",S._p->fn_attached[0].c_str(),S._p->fn_attached[1].c_str());
#endif // #ifdef DEBUG
		return;
	}

	u32 idx = S._p->fn_attached[0].size()?1:0;
	
	S._p->fn_attached[idx]			= fn;

	CSoundRender_Source* s			= SoundRender->i_create_source(fn);
	S._p->dwBytesTotal				+= s->bytes_total();
	S._p->fTimeTotal				+= s->length_sec();
    if(S._feedback())
    	((CSoundRender_Emitter*)S._feedback())->fTimeToStop		+= s->length_sec();

	SoundRender->i_destroy_source	(s);
}

void	CSoundRender_Core::clone				( ref_sound& S, const ref_sound& from, esound_type sound_type, int	game_type )
{
	if (!bPresent)		return;
	S._p				= xr_new<ref_sound_data>();
	S._p->handle		= from._p->handle;
	S._p->dwBytesTotal	= from._p->dwBytesTotal;
	S._p->fTimeTotal	= from._p->fTimeTotal;
	S._p->fn_attached[0]	= from._p->fn_attached[0];
	S._p->fn_attached[1]	= from._p->fn_attached[1];
	S._p->g_type		= (game_type==sg_SourceType)?S._p->handle->game_type():game_type;
	S._p->s_type		= sound_type;
	S._p->no_reverb		= from._p->no_reverb;
}


void	CSoundRender_Core::play					( ref_sound& S, CObject* O, u32 flags, float delay)
{
	if (!bPresent || (0==S._handle()))return;
	S._p->g_object		= O;
	if (S._feedback())	((CSoundRender_Emitter*)S._feedback())->rewind ();
	else				i_play					(&S,flags&sm_Looped,delay);

	if ((flags & sm_2D) || (S._handle()->channels_num() == 2))
		S._feedback()->switch_to_2D();
}

void	CSoundRender_Core::play_no_feedback		( ref_sound& S, CObject* O, u32 flags, float delay, Fvector* pos, float* vol, float* freq, Fvector2* range, const sound_fade_out* fade)
{
	if (!bPresent || (0 == S._handle())) return;
	ref_sound_data_ptr	orig = S._p;
	S._p				= xr_new<ref_sound_data>();
	S._p->handle		= orig->handle;
	S._p->g_type		= orig->g_type;
	S._p->no_reverb		= orig->no_reverb;
	S._p->g_object		= O;
	S._p->dwBytesTotal	= orig->dwBytesTotal;
	S._p->fTimeTotal	= orig->fTimeTotal;
	S._p->fn_attached[0]	= orig->fn_attached[0];
	S._p->fn_attached[1]	= orig->fn_attached[1];

	i_play				(&S,flags&sm_Looped,delay);
	
	if (flags&sm_2D || S._handle()->channels_num()==2)	
		S._feedback()->switch_to_2D();

	if (pos)			S._feedback()->set_position	(*pos);
	if (freq)			S._feedback()->set_frequency(*freq);
	if (range)			S._feedback()->set_range   	((*range)[0],(*range)[1]);
	if (vol)			S._feedback()->set_volume   (*vol);
	if (fade)			S._feedback()->set_fade_out	(*fade);
	S._p				= orig;
}

void	CSoundRender_Core::play_at_pos			( ref_sound& S, CObject* O, const Fvector &pos, u32 flags, float delay)
{
	if (!bPresent || (0 == S._handle())) return;
	S._p->g_object		= O;
	if (S._feedback())	((CSoundRender_Emitter*)S._feedback())->rewind ();
	else				i_play					(&S,flags&sm_Looped,delay);
	
	S._feedback()->set_position					(pos);
	
	if ((flags & sm_2D) || (S._handle()->channels_num() == 2))
		S._feedback()->switch_to_2D();
}
void	CSoundRender_Core::destroy	(ref_sound& S )
{
	if (S._feedback()){                   
		CSoundRender_Emitter* E		= (CSoundRender_Emitter*)S._feedback();
		E->stop						(FALSE);
	}
	S._p				= 0;
}                                                    

void CSoundRender_Core::_create_data( ref_sound_data& S, LPCSTR fName, esound_type sound_type, int game_type)
{
	string_path			fn;
	xr_strcpy			(fn,fName);
    if (strext(fn))		*strext(fn)	= 0;
	S.handle			= (CSound_source*)SoundRender->i_create_source(fn);
	S.g_type			= (game_type==sg_SourceType)?S.handle->game_type():game_type;
	S.s_type			= sound_type;
	S.no_reverb			= false;
	S.feedback			= 0;
    S.g_object			= 0; 
    S.g_userdata		= 0;
	S.dwBytesTotal		= S.handle->bytes_total();
	S.fTimeTotal		= S.handle->length_sec();
}
void CSoundRender_Core::_destroy_data( ref_sound_data& S)
{
	if (S.feedback){                   
		CSoundRender_Emitter* E		= (CSoundRender_Emitter*)S.feedback;
		E->stop						(FALSE);
	}
	R_ASSERT						(0==S.feedback);
	SoundRender->i_destroy_source	((CSoundRender_Source*)S.handle);
	
	S.handle						= NULL;
}

CSoundRender_Environment*	CSoundRender_Core::get_environment			( const Fvector& P )
{
	static CSoundRender_Environment	identity;

	if (bUserEnvironment){
		return &s_user_environment;
	}else{
		if (geom_ENV){
			Fvector	dir				= {0,-1,0};
#ifdef _EDITOR
			ETOOLS::ray_options		(CDB::OPT_ONLYNEAREST);
			ETOOLS::ray_query		(geom_ENV,P,dir,1000.f);
			if (ETOOLS::r_count()){
				CDB::RESULT*		r	= ETOOLS::r_begin();
#else
			geom_DB.ray_options		(CDB::OPT_ONLYNEAREST);
			geom_DB.ray_query		(geom_ENV,P,dir,1000.f);
			if (geom_DB.r_count()){
				CDB::RESULT*		r	= geom_DB.r_begin();
#endif            
				CDB::TRI*			T	= geom_ENV->get_tris()+r->id;
				Fvector*			V	= geom_ENV->get_verts();
				Fvector tri_norm;
				tri_norm.mknormal		(V[T->verts[0]],V[T->verts[1]],V[T->verts[2]]);
				float	dot				= dir.dotproduct(tri_norm);
				if (dot<0){
					u16		id_front	= (u16)((T->dummy&0x0000ffff)>>0);		//	front face
					return	s_environment->Get(id_front);
				}else{
					u16		id_back		= (u16)((T->dummy&0xffff0000)>>16);	//	back face
					return	s_environment->Get(id_back);
				}
			}else{
				identity.set_identity	();
				return &identity;
			}
		}else{
			identity.set_identity	();
			return &identity;
		}
	}
}

void CSoundRender_Core::env_apply		()
{
    bListenerMoved			= TRUE;
}

void CSoundRender_Core::update_listener( const Fvector& P, const Fvector& D, const Fvector& N, float dt )
{
}

void CSoundRender_Core::object_relcase( CObject* obj )
{
	if (obj){
		for (u32 eit=0; eit<s_emitters.size(); eit++){
        	if (s_emitters[eit] && s_emitters[eit]->owner_data && (obj == s_emitters[eit]->owner_data->g_object))
	                    s_emitters[eit]->owner_data->g_object	= 0;     
        }
    }
}

#ifdef _EDITOR
void						CSoundRender_Core::set_user_env		( CSound_environment* E)
{
	if ((0 == E) && !bUserEnvironment) return;

	if (E)
	{
		s_user_environment	= *((CSoundRender_Environment*)E);
		bUserEnvironment	= TRUE;
	}
	else 
	{
		bUserEnvironment	= FALSE;
	}
	env_apply			();
}

void						CSoundRender_Core::refresh_env_library()
{
	env_unload			();
	env_load			();
	env_apply			();
}
void						CSoundRender_Core::refresh_sources()
{
	for (u32 eit=0; eit<s_emitters.size(); eit++)
    	s_emitters[eit]->stop(FALSE);
	for (u32 sit=0; sit<s_sources.size(); sit++){
    	CSoundRender_Source* s = s_sources[sit];
    	s->unload		();
		s->load			(*s->fname);
    }
}
void CSoundRender_Core::set_environment_size	(CSound_environment* src_env, CSound_environment** dst_env)
{
	if (bEAX){
		CSoundRender_Environment* SE 	= static_cast<CSoundRender_Environment*>(src_env); 
		CSoundRender_Environment* DE 	= static_cast<CSoundRender_Environment*>(*dst_env); 
		// set environment
		i_eax_set			    		(&DSPROPSETID_EAX_ListenerProperties, DSPROPERTY_EAXLISTENER_IMMEDIATE | DSPROPERTY_EAXLISTENER_ENVIRONMENTSIZE, &SE->EnvironmentSize, sizeof(SE->EnvironmentSize));
		i_eax_listener_set				(SE);
		i_eax_commit_setting			();
		i_eax_set			    		(&DSPROPSETID_EAX_ListenerProperties, DSPROPERTY_EAXLISTENER_IMMEDIATE | DSPROPERTY_EAXLISTENER_ENVIRONMENTSIZE, &DE->EnvironmentSize, sizeof(DE->EnvironmentSize));
		i_eax_listener_get				(DE);
	}
}
void CSoundRender_Core::set_environment	(u32 id, CSound_environment** dst_env)
{
	if (bEAX){
		CSoundRender_Environment* DE 	= static_cast<CSoundRender_Environment*>(*dst_env); 
		// set environment
		i_eax_set			    		(&DSPROPSETID_EAX_ListenerProperties, DSPROPERTY_EAXLISTENER_IMMEDIATE | DSPROPERTY_EAXLISTENER_ENVIRONMENTSIZE, &id, sizeof(id));
		i_eax_listener_get				(DE);
	}
}
#endif




