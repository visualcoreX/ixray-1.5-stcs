#include "stdafx.h"
#include "player_hud.h"
#include "HudItem.h"
#include "Weapon.h"		// GetCurrentFireMode() for the per-motion camera anm rule (single vs auto fire)
#include "ui_base.h"
#include "actor.h"
#include "physic_item.h"
#include "static_cast_checked.hpp"
#include "actoreffector.h"
#include "../xrEngine/IGame_Persistent.h"
#include "InertionData.h"
#include "HudRecoilData.h"
#include "WeaponLaserBeam.h"	// LaserBeam_HudToWorldK: the hud fov <-> world terms
#include "CustomDetector.h"	// the deferred hands swap puts an out detector away and back
#include "CustomOutfit.h"	// the hands section always follows the worn outfit
#include "object_broker.h"	// READ_IF_EXISTS
#include "Inventory.h"
#include "HUDmanager.h"		// HUD().Font() for the animation debug overlay
#include "../xrEngine/GameFont.h"
#include "Level.h"			// the hip shot's aim looks at what is under the middle of the view
#include "../xrEngine/gamemtllib.h"
#include "../xrEngine/EnnumerateVertices.h"	// the hands' geometry per bone, for pick_hands

player_hud* g_player_hud = NULL;
Fvector _ancor_pos;
Fvector _wpn_root_pos;

extern int g_block_wpn_switch;	// != 0 while an animated item-use / device gesture is playing (ActorInput.cpp)

// The hip shot's aim (player_hud::aim_ray), console-tunable:
//  hud_fire_zero_dist     m, the weapons' default hip_fire_zero_dist (0 = along the barrel, as before)
//  hud_fire_slide_time    s, how quickly the aim slides between the middle of the view and the barrel's line
//                         when what is in front of the weapon jumps nearer or further
//  hud_crosshair_sway     0..1, share of the sway (inertia) the crosshair follows; the recoil it follows in full
float g_hud_fire_zero_dist		= 0.5f;
float g_hud_fire_slide_time		= 0.08f;
float g_hud_crosshair_sway		= 0.2f;

float CalcMotionSpeed(const shared_str& anim_name)
{

	if(!IsGameTypeSingle() && (anim_name=="anm_show" || anim_name=="anm_hide") )
		return 2.0f;
	// Gunslinger-style: while an item is being used, the weapon holsters to free the hands for the
	// eat/heal gesture -> speed up that holster so the item comes up quickly. The item-use raises
	// g_block_wpn_switch before triggering the holster; only the hide is affected (the redraw runs
	// after the block is cleared, so it stays normal speed).
	// Match the whole anm_hide FAMILY, not the bare alias: PlayHUDMotion rewrites it to
	// anm_hide_jammed / anm_hide_empty (and the _g / _w_gl / BM16 _0.._2 twins) before playing, so
	// an exact compare silently missed every one of those -- a jammed or empty weapon holstered at
	// normal speed. anm_hide_fast is deliberately NOT in: that's the detector's own quick holster,
	// already fast, and gwr_eatable times its sound against that length (snd_delay_detector).
	if(g_block_wpn_switch != 0 && anim_name.size() >= 8 &&
		0 == strncmp(anim_name.c_str(), "anm_hide", 8) &&
		NULL == strstr(anim_name.c_str(), "_fast"))
		return 2.0f;
	return 1.0f;
}

player_hud_motion* player_hud_motion_container::find_motion(const shared_str& name)
{
	xr_vector<player_hud_motion>::iterator it	= m_anims.begin();
	xr_vector<player_hud_motion>::iterator it_e = m_anims.end();
	for(;it!=it_e;++it)
	{
		const shared_str& s = (true)?(*it).m_alias_name:(*it).m_base_name;
		if( s == name)
			return &(*it);
	}
	return NULL;
}

player_hud_motion* player_hud_motion_container::combine(const shared_str& alias, const shared_str& hands_alias, const shared_str& item_alias, float speed)
{
	if (player_hud_motion* have = find_motion(alias))	{ have->m_speed = speed; return have; }
	player_hud_motion* h	= find_motion(hands_alias);
	player_hud_motion* i	= find_motion(item_alias);
	if (!h || !i || h->m_animations.empty())			return NULL;

	player_hud_motion pm;
	pm.m_alias_name			= alias;
	pm.m_base_name			= h->m_base_name;
	pm.m_additional_name	= i->m_additional_name;		// a one-token alias names the item motion the same as the hands'
	pm.m_animations			= h->m_animations;
	pm.m_speed				= speed;
	m_anims.push_back		(pm);						// moves the vector: h and i are not used after this
	return					&m_anims.back();
}

void player_hud_motion_container::load(IKinematicsAnimated* model, const shared_str& sect)
{
	CInifile::Sect& _sect		= pSettings->r_section(sect);
	CInifile::SectCIt _b		= _sect.Data.begin();
	CInifile::SectCIt _e		= _sect.Data.end();
	player_hud_motion* pm		= NULL;
	
	string512					buff;
	MotionID					motion_ID;

	for(;_b!=_e;++_b)
	{
		if(strstr(_b->first.c_str(), "anm_")==_b->first.c_str())
		{
			const shared_str& anm	= _b->second;
			m_anims.resize			(m_anims.size()+1);
			pm						= &m_anims.back();
			//base and alias name
			pm->m_alias_name		= _b->first;
			
			if(_GetItemCount(anm.c_str())==1)
			{
				pm->m_base_name			= anm;
				pm->m_additional_name	= anm;
			}else
			{
				R_ASSERT2(_GetItemCount(anm.c_str())==2, anm.c_str());
				string512				str_item;
				_GetItem(anm.c_str(),0,str_item);
				pm->m_base_name			= str_item;

				_GetItem(anm.c_str(),1,str_item);
				pm->m_additional_name	= str_item;
			}

			//and load all motions for it

			for(u32 i=0; i<=8; ++i)
			{
				if(i==0)
					xr_strcpy				(buff,pm->m_base_name.c_str());		
				else
					sprintf				(buff,"%s%d",pm->m_base_name.c_str(),i);		

				motion_ID				= model->ID_Cycle_Safe(buff);
				if(motion_ID.valid())
				{
					pm->m_animations.resize			(pm->m_animations.size()+1);
					pm->m_animations.back().mid		= motion_ID;
					pm->m_animations.back().name	= buff;
#ifdef DEBUG
					Msg(" alias=[%s] base=[%s] name=[%s]",pm->m_alias_name.c_str(), pm->m_base_name.c_str(), buff);
#endif // #ifdef DEBUG
				}
			}
			R_ASSERT2(pm->m_animations.size(),make_string("motion not found [%s]", pm->m_base_name.c_str()).c_str());
		}
	}
}

Fvector& attachable_hud_item::hands_attach_pos()
{
	return m_measures.m_hands_attach[0];
}

Fvector& attachable_hud_item::hands_attach_rot()
{
	return m_measures.m_hands_attach[1];
}

Fvector& attachable_hud_item::hands_offset_pos()
{
	u8 idx	= m_parent_hud_item->GetCurrentHudOffsetIdx();
	return m_measures.m_hands_offset[0][idx];
}

Fvector& attachable_hud_item::hands_offset_rot()
{
	u8 idx	= m_parent_hud_item->GetCurrentHudOffsetIdx();
	return m_measures.m_hands_offset[1][idx];
}

void attachable_hud_item::set_bone_visible(const shared_str& bone_name, BOOL bVisibility, BOOL bSilent)
{
	u16  bone_id;
	BOOL bVisibleNow;
	bone_id			= m_model->LL_BoneID			(bone_name);
	if(bone_id==BI_NONE)
	{
		if(bSilent)	return;
		R_ASSERT2	(0,			make_string("model [%s] has no bone [%s]",pSettings->r_string(m_sect_name, "item_visual"), bone_name.c_str()).c_str());
	}
	bVisibleNow		= m_model->LL_GetBoneVisible	(bone_id);
	if(bVisibleNow!=bVisibility)
		m_model->LL_SetBoneVisible	(bone_id,bVisibility, TRUE);
}

void attachable_hud_item::update(bool bForce)
{
	if(!bForce && m_upd_firedeps_frame==Device.dwFrame)	return;
	bool is_16x9 = UI()->is_widescreen();
	
	if(!!m_measures.m_prop_flags.test(hud_item_measures::e_16x9_mode_now)!=is_16x9)
		m_measures.load(m_sect_name, m_model);

	Fvector ypr						= m_measures.m_item_attach[1];
	ypr.mul							(PI/180.f);
	m_attach_offset.setHPB			(ypr.x,ypr.y,ypr.z);
	m_attach_offset.translate_over	(m_measures.m_item_attach[0]);

	m_parent->calc_transform		(m_attach_place_idx, m_attach_offset, m_item_transform);

	// item_scale: grow/shrink the item model about its own attach origin. Post-multiplied, so
	// the hands and the attach point stay exactly where they were -- only the mesh changes size.
	if (!fsimilar(m_measures.m_item_scale, 1.0f)) {
		Fmatrix scale_m;
		scale_m.identity			();
		scale_m.scale				(m_measures.m_item_scale, m_measures.m_item_scale, m_measures.m_item_scale);
		m_item_transform.mulB_43	(scale_m);
	}

	m_upd_firedeps_frame			= Device.dwFrame;

	IKinematicsAnimated* ka			=	m_model->dcast_PKinematicsAnimated();
	if(ka)
	{
		ka->UpdateTracks									();
		ka->dcast_PKinematics()->CalculateBones_Invalidate	();
		ka->dcast_PKinematics()->CalculateBones				(TRUE);
	}
}

void attachable_hud_item::update_hud_additional(Fmatrix& trans)
{
	if(m_parent_hud_item)
	{
		m_parent_hud_item->UpdateHudAdditonal(trans);
	}
}

void attachable_hud_item::setup_firedeps(firedeps& fd)
{
	update							(false);
	// fire point&direction
	if(m_measures.m_prop_flags.test(hud_item_measures::e_fire_point))
	{
		Fmatrix& fire_mat								= m_model->LL_GetTransform(m_measures.m_fire_bone);
		fire_mat.transform_tiny							(fd.vLastFP, m_measures.m_fire_point_offset);
		m_item_transform.transform_tiny					(fd.vLastFP);

		fd.vLastFD.set									(0.f,0.f,1.f);
		m_item_transform.transform_dir					(fd.vLastFD);
		VERIFY(_valid(fd.vLastFD));
		VERIFY(_valid(fd.vLastFD));

		fd.m_FireParticlesXForm.identity				();
		fd.m_FireParticlesXForm.k.set					(fd.vLastFD);
		Fvector::generate_orthonormal_basis_normalized	(	fd.m_FireParticlesXForm.k,
															fd.m_FireParticlesXForm.j, 
															fd.m_FireParticlesXForm.i);
		VERIFY(_valid(fd.m_FireParticlesXForm));
	}

	if(m_measures.m_prop_flags.test(hud_item_measures::e_fire_point2))
	{
		Fmatrix& fire_mat			= m_model->LL_GetTransform(m_measures.m_fire_bone2);
		fire_mat.transform_tiny		(fd.vLastFP2,m_measures.m_fire_point2_offset);
		m_item_transform.transform_tiny	(fd.vLastFP2);
		VERIFY(_valid(fd.vLastFP2));
		VERIFY(_valid(fd.vLastFP2));
	}

	if(m_measures.m_prop_flags.test(hud_item_measures::e_shell_point))
	{
		Fmatrix& fire_mat			= m_model->LL_GetTransform(m_measures.m_shell_bone);
		fire_mat.transform_tiny		(fd.vLastSP,m_measures.m_shell_point_offset);
		m_item_transform.transform_tiny	(fd.vLastSP);
		VERIFY(_valid(fd.vLastSP));
		VERIFY(_valid(fd.vLastSP));
	}
}

bool  attachable_hud_item::need_renderable()
{
	return m_parent_hud_item->need_renderable();
}

void attachable_hud_item::render()
{
	// attached, but no motion started yet -- see CHudItem::HudSilentFrame
	if (m_parent_hud_item && m_parent_hud_item->HudSilentFrame())	return;

	::Render->set_Transform		(&m_item_transform);
	::Render->add_Visual		(m_model->dcast_RenderVisual());
	debug_draw_firedeps			();
	m_parent_hud_item->render_hud_mode();
}

bool attachable_hud_item::render_item_ui_query()
{
	return m_parent_hud_item->render_item_3d_ui_query();
}

void attachable_hud_item::render_item_ui()
{
	m_parent_hud_item->render_item_3d_ui();
}

void hud_item_measures::load(const shared_str& sect_name, IKinematics* K)
{
	bool is_16x9 = UI()->is_widescreen();
	string64	_prefix;
	xr_sprintf	(_prefix,"%s",is_16x9?"_16x9":"");
	string128	val_name;

	strconcat					(sizeof(val_name),val_name,"hands_position",_prefix);
	m_hands_attach[0]			= pSettings->r_fvector3(sect_name, val_name);
	strconcat					(sizeof(val_name),val_name,"hands_orientation",_prefix);
	m_hands_attach[1]			= pSettings->r_fvector3(sect_name, val_name);

	m_item_attach[0]			= pSettings->r_fvector3(sect_name, "item_position");
	m_item_attach[1]			= pSettings->r_fvector3(sect_name, "item_orientation");

	shared_str					 bone_name;
	m_prop_flags.set			 (e_fire_point,pSettings->line_exist(sect_name,"fire_bone"));
	if(m_prop_flags.test(e_fire_point))
	{
		bone_name				= pSettings->r_string(sect_name, "fire_bone");
		m_fire_bone				= K->LL_BoneID(bone_name);
		m_fire_point_offset		= pSettings->r_fvector3(sect_name, "fire_point");
	}else
		m_fire_point_offset.set(0,0,0);

	m_prop_flags.set			 (e_fire_point2,pSettings->line_exist(sect_name,"fire_bone2"));
	if(m_prop_flags.test(e_fire_point2))
	{
		bone_name				= pSettings->r_string(sect_name, "fire_bone2");
		m_fire_bone2			= K->LL_BoneID(bone_name);
		m_fire_point2_offset	= pSettings->r_fvector3(sect_name, "fire_point2");
	}else
		m_fire_point2_offset.set(0,0,0);

	m_prop_flags.set			 (e_shell_point,pSettings->line_exist(sect_name,"shell_bone"));
	if(m_prop_flags.test(e_shell_point))
	{
		bone_name				= pSettings->r_string(sect_name, "shell_bone");
		m_shell_bone			= K->LL_BoneID(bone_name);
		m_shell_point_offset	= pSettings->r_fvector3(sect_name, "shell_point");
	}else
		m_shell_point_offset.set(0,0,0);

	m_hands_offset[0][0].set	(0,0,0);
	m_hands_offset[1][0].set	(0,0,0);

	strconcat					(sizeof(val_name),val_name,"aim_hud_offset_pos",_prefix);
	m_hands_offset[0][1]		= pSettings->r_fvector3(sect_name, val_name);
	strconcat					(sizeof(val_name),val_name,"aim_hud_offset_rot",_prefix);
	m_hands_offset[1][1]		= pSettings->r_fvector3(sect_name, val_name);

	strconcat					(sizeof(val_name),val_name,"gl_hud_offset_pos",_prefix);
	m_hands_offset[0][2]		= pSettings->r_fvector3(sect_name, val_name);
	strconcat					(sizeof(val_name),val_name,"gl_hud_offset_rot",_prefix);
	m_hands_offset[1][2]		= pSettings->r_fvector3(sect_name, val_name);


	R_ASSERT2(pSettings->line_exist(sect_name,"fire_point")==pSettings->line_exist(sect_name,"fire_bone"),		sect_name.c_str());
	R_ASSERT2(pSettings->line_exist(sect_name,"fire_point2")==pSettings->line_exist(sect_name,"fire_bone2"),	sect_name.c_str());
	R_ASSERT2(pSettings->line_exist(sect_name,"shell_point")==pSettings->line_exist(sect_name,"shell_bone"),	sect_name.c_str());

	m_item_scale				= READ_IF_EXISTS(pSettings, r_float, sect_name, "item_scale", 1.0f);

	// the hip shot's ray (player_hud::update_fire_ray); without hip_fire_point it is taken off the barrel
	m_hip_fire_cfg				= false;
	m_hip_fire_dir_cfg			= false;
	m_hip_fire_set				= false;
	m_hip_fire_point.set		(0.f, 0.f, 0.f);
	m_hip_fire_dir.set			(0.f, 0.f, 1.f);
	m_hip_fire_converge			= 0.f;
	m_hip_fire_zero_dist		= -1.f;
	load_hip_fire				(sect_name, m_hip_fire_wpn);

	m_prop_flags.set(e_16x9_mode_now,is_16x9);
}

// hip_fire_point / hip_fire_dir / hip_fire_converge: the hud section first, then the weapon's own section
// (several weapons can share one hud section). A ray already taken off the barrel is kept, unless a key
// now says otherwise.
void hud_item_measures::load_hip_fire(const shared_str& sect_name, const shared_str& wpn_sect)
{
	m_hip_fire_wpn				= wpn_sect;
	LPCSTR hud					= sect_name.c_str();
	LPCSTR wpn					= wpn_sect.size() ? wpn_sect.c_str() : NULL;
	auto find = [hud, wpn](LPCSTR key) -> LPCSTR
	{
		if (pSettings->line_exist(hud, key))			return hud;
		if (wpn && pSettings->line_exist(wpn, key))		return wpn;
		return NULL;
	};

	LPCSTR s					= find("hip_fire_point");
	if (s)
	{
		m_hip_fire_point		= pSettings->r_fvector3(s, "hip_fire_point");
		m_hip_fire_set			= true;
	}
	else if (m_hip_fire_cfg)	// was configured for the weapon before, is not for this one: take it again
		m_hip_fire_set			= false;
	m_hip_fire_cfg				= (s != NULL);

	// hip_fire_dir: configured; else straight ahead for a configured point, or the barrel's own (taken
	// with the point -- so a dir that is configured no more has the barrel taken again)
	s							= find("hip_fire_dir");
	if (s)
	{
		m_hip_fire_dir			= pSettings->r_fvector3(s, "hip_fire_dir");
		if (m_hip_fire_dir.square_magnitude() < EPS_S)	m_hip_fire_dir.set(0.f, 0.f, 1.f);
		m_hip_fire_dir.normalize();
	}
	else if (m_hip_fire_cfg)
		m_hip_fire_dir.set		(0.f, 0.f, 1.f);
	else if (m_hip_fire_dir_cfg)
		m_hip_fire_set			= false;
	m_hip_fire_dir_cfg			= (s != NULL);

	s							= find("hip_fire_converge");
	m_hip_fire_converge			= s ? _max(0.f, pSettings->r_float(s, "hip_fire_converge")) : 0.f;

	s							= find("hip_fire_zero_dist");
	m_hip_fire_zero_dist		= s ? _max(0.f, pSettings->r_float(s, "hip_fire_zero_dist")) : -1.f;
}

attachable_hud_item::~attachable_hud_item()
{
	IRenderVisual* v			= m_model->dcast_RenderVisual();
	::Render->model_Delete		(v);
	m_model						= NULL;
}

void attachable_hud_item::load(const shared_str& sect_name)
{
	m_sect_name					= sect_name;

	// Visual
	const shared_str& visual_name = pSettings->r_string(sect_name, "item_visual");
	m_model						 = smart_cast<IKinematics*>(::Render->model_Create(visual_name.c_str()));

	m_attach_place_idx			= pSettings->r_u16(sect_name, "attach_place_idx");
	m_measures.load				(sect_name, m_model);
}

u32 attachable_hud_item::anim_play(const shared_str& anm_name_b, BOOL bMixIn, const CMotionDef*& md, u8& rnd_idx)
{
	// Guard a NULL/empty animation name. An empty string becomes a NULL shared_str (the string container
	// docks "" -> null), and the R_ASSERT's strstr(anm_name_b.c_str(),...) below then dereferences null ->
	// silent access violation (seen "иногда при доставании ПДА": the 3D-PDA phantom occasionally plays an
	// empty alias). Bail gracefully + log the section so the offending item is visible instead of a no-log crash.
	if (!anm_name_b.c_str() || !anm_name_b.c_str()[0])
	{
		Msg("! [attachable_hud_item::anim_play] empty/NULL animation name on [%s] -- skipped", m_sect_name.c_str());
		md = nullptr;
		rnd_idx = 0;
		return 0;
	}

	float speed				= CalcMotionSpeed(anm_name_b);

	R_ASSERT				(strstr(anm_name_b.c_str(),"anm_")==anm_name_b.c_str());
	string256				anim_name_r;
	bool is_16x9			= UI()->is_widescreen();
	xr_sprintf				(anim_name_r,"%s%s",anm_name_b.c_str(),((m_attach_place_idx==1)&&is_16x9)?"_16x9":"");

	player_hud_motion* anm	= m_hand_motions.find_motion(anim_name_r);
	R_ASSERT2				(anm, make_string("model [%s] has no motion alias defined [%s]", m_sect_name.c_str(), anim_name_r).c_str());
	R_ASSERT2				(anm->m_animations.size(), make_string("model [%s] has no motion defined in motion_alias [%s]", pSettings->r_string(m_sect_name, "item_visual"), anim_name_r).c_str());
	
	speed					*= anm->m_speed;
	rnd_idx					= (u8)Random.randI(anm->m_animations.size()) ;
	const motion_descr& M	= anm->m_animations[ rnd_idx ];

	// one-shot blend-in override requested by the parent CHudItem (e.g. a soft sprint enter). 0 = none.
	float blend_accrue		= m_parent_hud_item ? m_parent_hud_item->ConsumeNextBlendAccrue() : 0.f;

	u32 ret					= g_player_hud->anim_play(m_attach_place_idx, M.mid, bMixIn, md, speed, blend_accrue);
	
	if(m_model->dcast_PKinematicsAnimated())
	{
		IKinematicsAnimated* ka			= m_model->dcast_PKinematicsAnimated();

		shared_str item_anm_name;
		if(anm->m_base_name!=anm->m_additional_name)
			item_anm_name = anm->m_additional_name;
		else
			item_anm_name = M.name;

		MotionID M2						= ka->ID_Cycle_Safe(item_anm_name);
		if(!M2.valid())
			M2							= ka->ID_Cycle_Safe("idle");
		else
			if(bDebug)
				Msg						("playing item animation [%s]",item_anm_name.c_str());
		
		R_ASSERT3(M2.valid(),"model has no motion [idle] ", pSettings->r_string(m_sect_name, "item_visual"));

		u16 root_id						= m_model->LL_GetBoneRoot();
		CBoneInstance& root_binst		= m_model->LL_GetBoneInstance(root_id);
		root_binst.set_callback_overwrite(TRUE);
		root_binst.mTransform.identity	();

		u16 pc							= ka->partitions().count();
		for(u16 pid=0; pid<pc; ++pid)
		{
			CBlend* B					= ka->PlayCycle(pid, M2, bMixIn);
			R_ASSERT					(B);
			B->speed					*= speed;
			if(blend_accrue > 0.f)		B->blendAccrue = blend_accrue;	// softer mix-in (e.g. sprint enter)
		}

		m_model->CalculateBones_Invalidate	();
	}

	R_ASSERT2		(m_parent_hud_item, "parent hud item is NULL");
	CPhysicItem&	parent_object = m_parent_hud_item->object();

	//R_ASSERT2		(parent_object, "object has no parent actor");
	//CObject*		parent_object = static_cast_checked<CObject*>(&m_parent_hud_item->object());

	if (IsGameTypeSingle() && parent_object.H_Parent() == Level().CurrentControlEntity())
	{
		CActor* current_actor	= static_cast_checked<CActor*>(Level().CurrentControlEntity());
		VERIFY					(current_actor);
		CEffectorCam* ec		= current_actor->Cameras().GetCamEffector(eCEWeaponAction);

		string_path			ce_path;
		string_path			anm_name;
		strconcat			(sizeof(anm_name),anm_name,"camera_effects\\weapon\\", M.name.c_str(),".anm");

		// The name above is the HANDS motion. For a single-token alias that is also the item motion, so
		// every weapon (anm_show = ak74_draw) resolves either way -- but a two-token alias names the
		// hands first and the item second, and the shipped camera files are named after the ITEM:
		//     anm_show_fastzoom = pda_aim_draw_1stpart, pda_draw   ->   pda_draw.anm
		// Without this fallback the PDA's at-face draw asked for pda_aim_draw_1stpart.anm, found
		// nothing, and moved no camera at all. Hands name first so nothing that already works changes.
		shared_str			cam_motion = M.name;
		if (anm->m_additional_name != anm->m_base_name &&
			!FS.exist(ce_path, "$game_anims$", anm_name))
		{
			string_path		alt_name;
			strconcat		(sizeof(alt_name), alt_name, "camera_effects\\weapon\\",
							 anm->m_additional_name.c_str(), ".anm");
			if (FS.exist(ce_path, "$game_anims$", alt_name))
			{
				xr_strcpy	(anm_name, sizeof(anm_name), alt_name);
				cam_motion	= anm->m_additional_name;
			}
		}

		// BASE motion name = M.name minus any trailing digits. A looping idle picks RANDOM numbered
		// variants each cycle (Gunslinger's burn idle alternates "fire_on_the_hand" / "fire_on_the_hand1",
		// each with its own camera anm), so keying suppression on the exact name re-fired the camera on
		// every switch. Comparing bases makes all variants of one gesture count as the same.
		string_path			cam_base;
		xr_strcpy			(cam_base, cam_motion.c_str());
		{ int n = (int)xr_strlen(cam_base); while (n > 0 && cam_base[n-1] >= '0' && cam_base[n-1] <= '9') cam_base[--n] = 0; }

		// Fire the weapon-action camera ONCE per gesture. A motion reused for the action AND the idle/hide
		// of one gesture (GS burn "fire_on_the_hand" is anm_show/idle/hide, and the idle loops through
		// RANDOM numbered variants fire_on_the_hand / fire_on_the_hand1, each with its own camera anm)
		// must not re-lurch the camera every idle/hide cycle. Rule: a DRAW (eShowing state) ALWAYS plays
		// and (re)seeds the tracker -- so every fresh gesture, including a REPEAT burn (a new phantom's
		// draw), starts clean with NO reliance on object identity (freed phantom pointers get reused, so
		// keying on the item pointer wrongly suppressed the 3rd+ burn). Any NON-draw motion whose BASE
		// (name minus trailing digits, collapsing the variants) matches the last one we started is
		// suppressed. A motion with no camera anm (idle/hide/settle) clears the tracker, so genuine
		// re-triggers (reload-then-reload) still play. Shoots are exempt (recoil re-fires per shot).
		static shared_str	s_last_action_cam;
		bool is_show = (m_parent_hud_item->GetState() == CHUDState::eShowing);

		if (FS.exist( ce_path, "$game_anims$", anm_name))
		{
			// if a different action's camera effector is still running (e.g. a shot's, when a
			// reload/draw starts right after), replace it so this motion's camera anim plays.
			// Skip when the same anim is already active, or when both are shots (so rapid auto
			// fire doesn't restart the recoil effector every shot -> stutter).
			CAnimatorCamEffector* cur = smart_cast<CAnimatorCamEffector*>(ec);
			bool same_anim	= cur && cur->AnimName()==anm_name;
			bool is_shoot	= (0 != strstr(M.name.c_str(), "shoot"));				// shoots re-fire recoil every shot

			// The anti-stutter rule for shots must apply to CONTINUOUS AUTO fire only. A single-shot
			// weapon (pump/semi -- the protecta at 155 rpm) fires slower than its own camera anm, so
			// suppressing while the previous one still runs made the camera visibly play on every OTHER
			// shot. Each trigger pull of a single-fire weapon is its own gesture -> always restart.
			bool auto_fire	= false;
			if (CWeapon* pw = smart_cast<CWeapon*>(m_parent_hud_item))
				auto_fire = (pw->GetCurrentFireMode() != 1);
			bool both_shoot	= cur && auto_fire && strstr(M.name.c_str(),"shoot") && strstr(cur->AnimName().c_str(),"shoot");

			// Suppressing a repeat of the same gesture is meant for a PASSIVE state that re-plays one
			// motion forever (the GS burn idle/hide reuse the draw's motion). An ACTION that legitimately
			// LOOPS -- the shotgun tri-state reload replays its add-cartridge motion once per shell --
			// must re-fire the camera anm every iteration, so only idle/hide keep the suppression.
			const u32 hud_state = m_parent_hud_item->GetState();
			const bool passive_state = (hud_state == CHUDState::eIdle) || (hud_state == CHUDState::eHiding);
			bool replay_same= (!is_shoot) && (!is_show) && passive_state					// a draw always plays; an idle/hide
							&& (s_last_action_cam == cam_base);							// repeat of the same base does not

			if(!same_anim && !both_shoot && !replay_same)
			{
				// grab the outgoing effector's current offset so the new one can ease in from it
				Fmatrix	from_offset;
				bool	has_from = false;
				if(cur)	{ from_offset = cur->OffsetXForm(); has_from = true; }

				// NO early RemoveCamEffector here: AddCamEffector below only QUEUES, and CCameraManager::Update
				// processes effectors and applies the device BEFORE UpdateDeffered swaps the queue in -- so removing
				// now rendered one frame with no weapon effector (camera at its neutral pose, then back = a torn
				// frame mid-reload). UpdateDeffered removes the same type itself, at the same point: atomic swap.

				CAnimatorCamEffector* e		= xr_new<CAnimatorCamEffector>();
				e->SetType					(eCEWeaponAction);
				e->SetHudAffect				(false);
				e->SetCyclic				(false);
				e->Start					(anm_name);
				if (anm->m_speed != 1.f)	e->SetSpeed(anm->m_speed);	// the camera keeps up with a slowed motion
				if(has_from)
					e->SetBlendFrom			(from_offset, 0.15f);	// smooth take-over, no snap
				current_actor->Cameras().AddCamEffector(e);
				s_last_action_cam		= cam_base;
			}
		}
		else
		{
			s_last_action_cam = "";			// a motion with no camera anm (idle/hide/settle) ends the current gesture's tracking
		}
	}
	return ret;
}

player_hud::player_hud()
{
	m_model					= NULL;
	m_attached_items[0]		= NULL;
	m_attached_items[1]		= NULL;
	m_transform.identity	();
	m_restore_slot			= NO_ACTIVE_SLOT;
	m_restore_detector		= false;
	m_want_frames			= 0;
	m_lower_before.identity	();
	m_lower_after.identity	();
	m_lower_reported		= false;
	reset_sway				();
	m_cam_trans.identity	();
	m_proc_trans.identity	();
	m_fire_frame			= 0;
	m_fire_item				= NULL;
	m_fire_rest_since		= -1.f;
	m_xhair_corr.identity	();
	m_ray_slide[0]			= -1.f;
	m_ray_slide[1]			= -1.f;
	m_ray_zero				= 0.f;
	m_ray_aim				= 0.f;
	m_ray_optic				= 0.f;
	m_slide_frame			= 0;
	m_left_hold.identity	();
	m_left_hold_on			= false;
}


player_hud::~player_hud()
{
	IRenderVisual* v			= m_model->dcast_RenderVisual();
	::Render->model_Delete		(v);
	m_model						= NULL;

	xr_vector<attachable_hud_item*>::iterator it	= m_pool.begin();
	xr_vector<attachable_hud_item*>::iterator it_e	= m_pool.end();
	for(;it!=it_e;++it)
	{
		attachable_hud_item* a	= *it;
		xr_delete				(a);
	}
	m_pool.clear				();
}

// GS player_hud__onloadrequest (ActorUtils.pas:507): a hands change is a REQUEST, not an immediate
// swap. Deleting the model under a drawn weapon restarts whatever it was playing, so GS parks the
// change until the hands are empty and lets the weapon holster and draw again normally.
//
// Ours is driven by the WORN OUTFIT rather than by a stored request, because a stored one cannot be
// taken back: the engine destroys and respawns the worn outfit object whenever anything is picked
// up, and for the frame it is gone CCustomOutfit asks for the default hands. Acting on that blip is
// what put the weapon away and took it out again on every single pickup. Reading the outfit each
// frame makes the blip self-cancelling, and the debounce below rides out the gap.
void player_hud::load(const shared_str& player_hud_sect)
{
	// Nothing on screen to protect -- no model yet (level load), no actor, or truly idle hands: swap
	// on the spot. This is the save-load case: the outfit is put on while the weapon has not been
	// drawn yet, and waiting for the pump there showed bare default hands until it caught up.
	// `g_block_wpn_switch` is part of the test on purpose. An item-use gesture (gwr_eatable) raises
	// it and juggles its phantom through slot 10, so there are frames with nothing attached in the
	// MIDDLE of the animation -- swapping the model there left the phantom holding motion ids that
	// belong to the deleted model, and the next PlayCycle walked off the end of its motion vector.
	extern int g_block_wpn_switch;
	if (!m_model || !Actor() || (!m_attached_items[0] && !m_attached_items[1] && !g_block_wpn_switch))
	{
		load_now		(player_hud_sect);
		m_want_frames	= 0;
		return;
	}
	// Otherwise ignore it -- update_pending_load works the change out from the outfit itself.
}

void player_hud::update_pending_load()
{
	CActor* A = Actor();
	if (!A || !m_model)		return;

	extern int g_block_wpn_switch;

	// Someone else owns the hands right now -- an item-use animation holds the phantom and the block.
	// Touching slots or the model under it is what crashed in CKinematicsAnimated::PlayCycle.
	const bool swap_in_progress = (m_restore_slot != NO_ACTIVE_SLOT) || m_restore_detector;
	if (g_block_wpn_switch && !swap_in_progress)	return;

	// the hands the actor SHOULD have right now
	CCustomOutfit*		o = A->GetOutfit();
	const shared_str	want = o
		? shared_str(READ_IF_EXISTS(pSettings, r_string, o->cNameSect().c_str(), "player_hud_section", "actor_hud"))
		: shared_str("actor_hud");

	if (want == m_sect_name)	m_want_frames = 0;
	else						++m_want_frames;

	// A real change of clothes stays different; the respawn blip lasts a single frame.
	if (m_want_frames > 5)
	{
		PIItem				itm = A->inventory().ActiveItem();
		CCustomDetector*	det = smart_cast<CCustomDetector*>(A->inventory().ItemFromSlot(DETECTOR_SLOT));
		const bool			det_out = det && det->IsWorking();

		if (!itm && !det_out)					// hands are clear -- swap invisibly
		{
			load_now		(want);
			m_want_frames	= 0;
			return;
		}

		if (m_restore_slot == NO_ACTIVE_SLOT && !m_restore_detector)
		{
			// GS waits for a settled weapon before holstering: cutting a reload or a gesture here
			// would be the very jerk this whole mechanism exists to avoid.
			CHudItem* hi = itm ? itm->cast_hud_item() : NULL;
			if (hi && (hi->GetState() != CHUDState::eIdle || hi->IsPending()))	return;
			// The detector has to be settled too. HideDetector() only acts from eIdle, so arming the
			// restore while the detector is still coming up -- take the outfit off and put it back on
			// fast enough and the previous swap's re-show is still playing -- swallowed the holster
			// silently. The pump then waited forever for hands that never clear, with
			// g_block_wpn_switch stuck at 1: that is what blocked eating until the detector was put
			// away by hand.
			if (det_out && det->GetState() != CHUDState::eIdle)					return;

			g_block_wpn_switch	= 1;			// no slot switching while the hands are mid-swap
			m_restore_slot		= A->inventory().GetActiveSlot();
			m_restore_detector	= det_out;
			A->inventory().Activate(NO_ACTIVE_SLOT);
			if (det_out)	det->HideDetector(true);
		}
		return;
	}

	if (m_restore_slot != NO_ACTIVE_SLOT || m_restore_detector)
	{
		if (A->inventory().ActiveItem())		return;		// still putting the old one away

		CCustomDetector* det = m_restore_detector
			? smart_cast<CCustomDetector*>(A->inventory().ItemFromSlot(DETECTOR_SLOT)) : NULL;
		// ...and the detector's holster has to finish: ShowDetector() only acts from eHidden, so
		// firing it mid-hide (outfit put back on while the swap's hide is still playing) was
		// swallowed and left the detector down. Wait only while eHiding, never on any other state,
		// so a detector that came back some other way can't wedge the pump here.
		if (det && det->GetState() == CHUDState::eHiding)	return;

		g_block_wpn_switch	= 0;

		if (det)	det->ShowDetector(true);
		if (m_restore_slot != NO_ACTIVE_SLOT && A->inventory().ItemFromSlot(m_restore_slot))
			A->inventory().Activate(m_restore_slot);

		m_restore_slot		= NO_ACTIVE_SLOT;
		m_restore_detector	= false;
	}
}

void player_hud::load_now(const shared_str& player_hud_sect)
{
	if(player_hud_sect ==m_sect_name)	return;
	bool b_reload = (m_model!=NULL);
	if(m_model)
	{
		IRenderVisual* v			= m_model->dcast_RenderVisual();
		::Render->model_Delete		(v);
	}
	m_hand_bounds.clear			();

	m_sect_name					= player_hud_sect;
	const shared_str& model_name= pSettings->r_string(player_hud_sect, "visual");
	m_model						= smart_cast<IKinematicsAnimated*>(::Render->model_Create(model_name.c_str()));

	CInifile::Sect& _sect		= pSettings->r_section(player_hud_sect);
	CInifile::SectCIt _b		= _sect.Data.begin();
	CInifile::SectCIt _e		= _sect.Data.end();
	for(;_b!=_e;++_b)
	{
		if(strstr(_b->first.c_str(), "ancor_")==_b->first.c_str())
		{
			const shared_str& _bone	= _b->second;
			m_ancors.push_back		(m_model->dcast_PKinematics()->LL_BoneID(_bone));
		}
	}
	if(!b_reload)
	{
		m_model->PlayCycle("hand_idle_doun");
	}else
	{
		if(m_attached_items[1])
			m_attached_items[1]->m_parent_hud_item->on_a_hud_attach();

		if(m_attached_items[0])
			m_attached_items[0]->m_parent_hud_item->on_a_hud_attach();

		// Deferred swap: the hands are EMPTY here, so neither branch above played anything and the
		// fresh model would sit in its BIND POSE -- that is the frame of arms stuck in the middle of
		// the screen between the holster and the draw. Give it the empty-hands idle, exactly like a
		// first load does.
		if(!m_attached_items[0] && !m_attached_items[1])
			m_model->PlayCycle("hand_idle_doun");
	}
	m_model->dcast_PKinematics()->CalculateBones_Invalidate	();
	m_model->dcast_PKinematics()->CalculateBones(TRUE);

	setup_left_hold				();

	// Warm the hud visuals of the item-use PHANTOMS. They are created the first time the gesture runs
	// (attachable_hud_item::load -> model_Create), which for the 3D PDA means loading its model and
	// motions at the exact moment the player opens it -- a visible hitch on the first open, and the
	// same cause as the freeze at the start of the controller's psi attack. Creating and dropping the
	// model here leaves it in the render model pool, so the real load is instant. Data-driven: any
	// section listed in [gunslinger_base] preload_hud_visuals is warmed.
	{
		LPCSTR list = READ_IF_EXISTS(pSettings, r_string, "gunslinger_base", "preload_hud_visuals", (LPCSTR)0);
		string256 sect;
		// count FIRST: _GetItem hands back its buffer whatever the index, so using it as the loop
		// condition never terminates -- that hung the game solid on level load.
		const u32 cnt = list ? _GetItemCount(list) : 0;
		for (u32 i = 0; i < cnt; ++i)
		{
			_GetItem(list, i, sect);
			if (!pSettings->section_exist(sect) || !pSettings->line_exist(sect, "item_visual"))	continue;
			LPCSTR vis = pSettings->r_string(sect, "item_visual");
			IRenderVisual* v = ::Render->model_Create(vis);
			if (v)	::Render->model_Delete(v);
		}
	}
}

bool player_hud::render_item_ui_query()
{
	bool res = false;
	if(m_attached_items[0])
		res |= m_attached_items[0]->render_item_ui_query();

	if(m_attached_items[1])
		res |= m_attached_items[1]->render_item_ui_query();

	return res;
}

void player_hud::render_item_ui()
{
	if(m_attached_items[0])
		m_attached_items[0]->render_item_ui();

	if(m_attached_items[1])
		m_attached_items[1]->render_item_ui();
}

void player_hud::render_hud()
{
	if(!m_attached_items[0] && !m_attached_items[1])	return;

	bool b_r0 = (m_attached_items[0] && m_attached_items[0]->need_renderable());
	bool b_r1 = (m_attached_items[1] && m_attached_items[1]->need_renderable());

	if(!b_r0 && !b_r1)									return;

	::Render->set_Transform		(&m_transform);
	::Render->add_Visual		(m_model->dcast_RenderVisual());
	
	if(m_attached_items[0])
		m_attached_items[0]->render();
	
	if(m_attached_items[1])
		m_attached_items[1]->render();
}

// --- animation debug overlay ---------------------------------------------------------------
// Deliberately NOT under DEBUG: the whole point is to inspect animations in a Release build.
// LL_IterateBlends / LL_MotionsSlot are release-safe, but LL_MotionDefName_dbg is DEBUG-only,
// so the motion name is resolved here by walking the slot's motion map.
BOOL  g_show_hud_anim_info = FALSE;
float g_hud_anim_info_size = 1.0f;	// "hud_dbg_anim_size", multiplier over the stat font height

namespace
{
	struct hud_anim_dump : public IterateBlendsCallback
	{
		IKinematicsAnimated*	m_k;
		LPCSTR					m_tag;

		hud_anim_dump(IKinematicsAnimated* k, LPCSTR tag) : m_k(k), m_tag(tag) {}

		static LPCSTR state_of(const CBlend& B)
		{
			if (CBlend::eFalloff == B.blend)	return "falloff";
			if (!B.playing)						return "stopped";
			return B.stop_at_end ? "playing (once)" : "playing (loop)";
		}

		virtual void operator() (CBlend& B)
		{
			if (!B.motionID.valid())							return;
			if (B.motionID.slot >= m_k->LL_MotionsSlotCount())	return;

			// motions_value::m_id is the KEY the motion set was registered under, relative to
			// $game_meshes$ (i.e. gamedata\meshes). It is not proof that a file is being read:
			// once g_pMotionsContainer holds that key the data is reused without touching the
			// disk, so a file deleted mid-session still shows up here. Hence the [MISSING] mark,
			// and note even that answers from the virtual file table, not from the disk.
			shared_motions&	slot	= const_cast<shared_motions&>(m_k->LL_MotionsSlot(B.motionID.slot));
			LPCSTR			omf		= *slot.id();
			LPCSTR			gone	= FS.exist("$game_meshes$", omf) ? "" : "   [MISSING]";

			LPCSTR			motion	= "<not found>";
			accel_map*		mm		= slot.motion_map();
			for (accel_map::iterator it = mm->begin(); it != mm->end(); ++it)
				if (it->second == B.motionID.idx)	{ motion = *it->first; break; }

			CGameFont* F = HUD().Font().pFontStat;
			F->OutNext	("%s  [slot %d, part %d, ch %d]", m_tag, B.motionID.slot, B.bone_or_part, B.channel);
			F->OutNext	("    omf    meshes\\%s%s   (%s)   %.3f / %.3f s",
						 omf, gone, motion, B.timeCurrent, B.timeTotal);
			F->OutNext	("    state  %s   speed x%.2f   blend %.2f",
						 state_of(B), B.speed, B.blendAmount);
		}
	};
}

void player_hud::draw_anim_debug()
{
	if (!g_show_hud_anim_info)		return;

	CGameFont* F = HUD().Font().pFontStat;
	F->SetColor	(0xffffe000);
	F->OutSetI	(-0.99f, -0.98f);	// device-independent space is -1..1, so this is the top-left corner

	// pFontStat is shared, so bump the height only for our lines and put it back. Safe because
	// each queued string keeps its own height (CGameFont::String::height), applied at flush time.
	const float saved_height = F->GetHeight();
	const float saved_wscale = F->GetWidthScale();
	F->SetHeight		(saved_height * g_hud_anim_info_size);
	F->SetWidthScale	(saved_wscale * g_hud_anim_info_size);

	if (m_model)
	{
		hud_anim_dump	hands(m_model, "HANDS");
		m_model->LL_IterateBlends(hands);
	}

	for (u16 i = 0; i < 2; ++i)
	{
		attachable_hud_item* itm = m_attached_items[i];
		if (!itm || !itm->m_model)	continue;

		IKinematicsAnimated* ka = itm->m_model->dcast_PKinematicsAnimated();
		if (!ka)					continue;

		string128 tag;
		xr_sprintf		(tag, sizeof(tag), "ITEM %d  %s", i, itm->m_sect_name.c_str());
		hud_anim_dump	item(ka, tag);
		ka->LL_IterateBlends(item);
	}

	F->SetHeight		(saved_height);
	F->SetWidthScale	(saved_wscale);
}


#include "../xrEngine/motion.h"

u32 player_hud::motion_length(const shared_str& anim_name, const shared_str& hud_name, const CMotionDef*& md)
{
	float speed						= CalcMotionSpeed(anim_name);
	attachable_hud_item* pi			= create_hud_item(hud_name);
	player_hud_motion*	pm			= pi->m_hand_motions.find_motion(anim_name);
	if(!pm)
		return						100; // ms TEMPORARY
	R_ASSERT2						(pm, 
		make_string	("hudItem model [%s] has no motion with alias [%s]", hud_name.c_str(), anim_name.c_str() ).c_str() 
		);
	return motion_length			(pm->m_animations[0].mid, md, speed * pm->m_speed);
}

u32 player_hud::motion_length(const MotionID& M, const CMotionDef*& md, float speed)
{
	md					= m_model->LL_GetMotionDef(M);
	VERIFY				(md);
	if (md->flags & esmStopAtEnd) 
	{
		CMotion*			motion		= m_model->LL_GetRootMotion(M);
		return				iFloor( 0.5f + 1000.f*motion->GetLength() / (md->Dequantize(md->speed) * speed) );
	}
	return					0;
}


const Fvector& player_hud::attach_rot() const {
	if (m_attached_items[0]) {
		return m_attached_items[0]->hands_attach_rot();
	} else {
		if (m_attached_items[1]) {
			return m_attached_items[1]->hands_attach_rot();
		} else {
			static Fvector default_attach_rot {};
			default_attach_rot.set(0, 0, 0);
			return default_attach_rot;
		}
	}
}

const Fvector& player_hud::attach_pos() const {
	if (m_attached_items[0]) {
		return m_attached_items[0]->hands_attach_pos();
	} else {
		if (m_attached_items[1]) {
			return m_attached_items[1]->hands_attach_pos();
		} else {
			static Fvector default_attach_pos {};
			default_attach_pos.set(0, 0, 0);
			return default_attach_pos;
		}
	}
}

// The dominant looping blend on a bone partition: playing, not stop-at-end (a loop, not a one-shot),
// not fading out, biggest blend amount. During sprint that's the sprint loop for that hand.
static CBlend* hud_dominant_loop_blend(IKinematicsAnimated* ka, u16 part_id)
{
	if (part_id == u16(-1))	return NULL;
	CBlend* best = NULL;
	u32 cnt = ka->LL_PartBlendsCount(part_id);
	for (u32 i = 0; i < cnt; ++i)
	{
		CBlend* B = ka->LL_PartBlend(part_id, i);
		if (!B || !B->playing || B->stop_at_end)	continue;	// loops only
		if (B->blend == CBlend::eFalloff)			continue;	// fading out
		if (!best || B->blendAmount > best->blendAmount)	best = B;
	}
	return best;
}

// True for a sprint LOOP motion (not the one-shot _start/_end transitions).
static bool hud_is_sprint_loop(const shared_str& m)
{
	LPCSTR s = m.c_str();
	return s && strstr(s, "sprint") && !strstr(s, "_start") && !strstr(s, "_end");
}

bool player_hud::hands_bone_frame(LPCSTR bone, Fmatrix& out) const
{
	if (!m_model)							return false;
	IKinematics* K	= m_model->dcast_PKinematics();
	const u16 id	= K->LL_BoneID(bone);
	if (id == BI_NONE)						return false;
	out.mul_43		(m_attach_offset, K->LL_GetTransform(id));
	return			true;
}

void player_hud::update(const Fmatrix& cam_trans)
{
	Fmatrix	trans					= cam_trans;
	update_inertion					(trans);
	m_cam_trans						= cam_trans;
	m_proc_trans					= trans;
	m_lower_reported				= false;
	update_additional				(trans);

	// SNAP FIX (#6): attach_pos()/attach_rot() return the WEAPON[0]'s hands_attach, or the DETECTOR[1]'s when
	// no weapon is up. The instant a weapon holsters/draws (attach source flips [0]<->[1]) the base hud jumps,
	// which snaps the left-hand detector (its hands_position differs from the weapon's). While a detector
	// companion is out, ease the base attach toward the target instead of snapping. No detector -> instant
	// (the switch is masked by the show/hide anim anyway, so normal weapon feel is unchanged).
	Fvector tgt_pos					= attach_pos();
	Fvector tgt_ypr					= attach_rot();
	static Fvector s_pos{}, s_ypr{};
	static bool s_have = false;
	// Only the SWITCH needs easing. Running it for as long as a detector is out left the whole hud base
	// permanently lagging its target, which reads as sluggish hands on jumps/leans (user 2026-08-03).
	// Arm a short window when the attach source actually changes, and go instant outside it.
	static const void* s_src = nullptr;
	static u32 s_ease_until = 0;
	const void* src = m_attached_items[0] ? (const void*)m_attached_items[0] : (const void*)m_attached_items[1];
	if (src != s_src)
	{
		if (s_src && m_attached_items[1])	s_ease_until = Device.dwTimeGlobal + 200;	// ~0.2s, detector out only
		s_src = src;
	}
	if (s_have && s_ease_until && Device.dwTimeGlobal < s_ease_until)
	{
		float k = Device.fTimeDelta / 0.2f;	clamp(k, 0.f, 1.f);	// ~0.2s ease
		s_pos.lerp(s_pos, tgt_pos, k);
		s_ypr.lerp(s_ypr, tgt_ypr, k);
	}
	else { s_pos = tgt_pos; s_ypr = tgt_ypr; s_ease_until = 0; }
	s_have = true;

	Fvector ypr						= s_ypr;
	ypr.mul							(PI/180.f);
	m_attach_offset.setHPB			(ypr.x,ypr.y,ypr.z);
	m_attach_offset.translate_over	(s_pos);
	m_transform.mul					(trans, m_attach_offset);

	// Weapon down with a detector in the left hand: the motion is the weapon's, the detector is not to
	// go down with it. The motion was put on the hud base as a whole (CHudItem::UpdateLoweredPose), and
	// after it the weapon's other offsets and the detector's own were added on top. Had the motion not
	// been there, the base would be  before * after^-1 * trans  -- the same later offsets, without it. The
	// left arm's root bones get the difference in model space, so the arm and the detector it holds stand
	// exactly where they would, and the right arm with the weapon goes down. Without a detector the left
	// hand is on the weapon and goes down with it, as before.
	// The same hold gives a detector next to a weapon its own sway: m_sway_left_corr swaps the weapon's
	// sway for the detector's (update_inertion), on top of whatever the weapon-down part did.
	const bool lower_hold			= m_lower_reported && m_attached_items[0] && m_attached_items[1];
	m_left_hold_on					= (lower_hold || m_sway_split) && !m_left_roots.empty();
	if (m_left_hold_on)
	{
		Fmatrix	base;
		if (lower_hold)
		{
			Fmatrix	after_i;	after_i.invert	(m_lower_after);
			base.mul					(m_lower_before, after_i);
			base.mulB_44				(trans);
		}
		else
			base.set					(trans);
		base.mulB_44					(m_attach_offset);			// where the hands would stand
		if (m_sway_split)
			base.mulA_44				(m_sway_left_corr);			// ...swaying as the detector does
		Fmatrix	cur_i;		cur_i.invert	(m_transform);
		m_left_hold.mul					(cur_i, base);				// model space: where they stand -> where they would
	}
	// insert inertion here

	m_model->UpdateTracks				();

	// SPRINT PHASE-LOCK: hard-sync the left-hand detector's sprint loop to the weapon's (right hand),
	// so a staggered entry (drawing/holstering or reloading while running -> the weapon reaches the
	// sprint loop before the detector) doesn't leave the two hands bobbing out of phase. Gunslinger
	// keeps them together by entering sprint on the same movement event; we additionally clamp the
	// loop phase every frame so a late-joining detector snaps to the weapon's cadence and stays locked.
	// Only touches the pure sprint loop of BOTH hands (the _start/_end transitions run free).
	if (m_attached_items[0] && m_attached_items[1])
	{
		CHudItem* wi = m_attached_items[0]->m_parent_hud_item;
		CHudItem* di = m_attached_items[1]->m_parent_hud_item;
		if (wi && di && hud_is_sprint_loop(wi->CurrentMotion()) && hud_is_sprint_loop(di->CurrentMotion()))
		{
			u16 rp = m_model->partitions().part_id("right_hand");
			u16 lp = m_model->partitions().part_id("left_hand");
			CBlend* wB = hud_dominant_loop_blend(m_model, rp);
			CBlend* dB = hud_dominant_loop_blend(m_model, lp);
			if (wB && dB && wB->timeTotal > 0.001f && dB->timeTotal > 0.001f)
				dB->timeCurrent = (wB->timeCurrent / wB->timeTotal) * dB->timeTotal;	// normalized phase lock
		}
	}

	m_model->dcast_PKinematics()->CalculateBones_Invalidate	();
	m_model->dcast_PKinematics()->CalculateBones				(TRUE);

	if(m_attached_items[0])
		m_attached_items[0]->update(true);

	if(m_attached_items[1])
		m_attached_items[1]->update(true);

	update_fire_ray						();
}

u32 player_hud::anim_play(u16 part, const MotionID& M, BOOL bMixIn, const CMotionDef*& md, float speed, float blend_accrue)
{

	u16 part_id							= u16(-1);
	if(attached_item(0) && attached_item(1))
		part_id = m_model->partitions().part_id((part==0)?"right_hand":"left_hand");

	u16 pc					= m_model->partitions().count();
	for(u16 pid=0; pid<pc; ++pid)
	{
		if(pid==0 || pid==part_id || part_id==u16(-1))
		{
			CBlend* B	= m_model->PlayCycle(pid, M, bMixIn);
			R_ASSERT	(B);
			B->speed	*= speed;
			if(blend_accrue > 0.f)	B->blendAccrue = blend_accrue;	// softer mix-in (e.g. sprint enter)
		}
	}
	m_model->dcast_PKinematics()->CalculateBones_Invalidate	();

	return				motion_length(M, md, speed);
}

void player_hud::update_additional	(Fmatrix& trans)
{
	if(m_attached_items[0])
		m_attached_items[0]->update_hud_additional(trans);

	if(m_attached_items[1])
		m_attached_items[1]->update_hud_additional(trans);
}

void player_hud::SSway::reset()
{
	rot.set		(0.f, 0.f, 0.f);
	rot_v.set	(0.f, 0.f, 0.f);
	pos.set		(0.f, 0.f, 0.f);
	pos_v.set	(0.f, 0.f, 0.f);
}

void player_hud::reset_sway()
{
	m_sway.reset		();
	m_sway_left.reset	();
	m_sway_split		= false;
	m_sway_left_corr.identity();
	m_xhair_corr.identity();
	m_sway_prev_dir.set	(0.f, 0.f, 1.f);
	m_sway_frame		= 0;
	m_recoil.reset		();
	m_recoil_item		= NULL;
}

// One sub-step of a damped spring per axis, x chasing tgt. The spring term is semi-implicit and the
// damping implicit, so a stiff or heavily damped setting cannot blow up. Held inside +-lim.
static void sway_spring(Fvector& x, Fvector& v, const Fvector& tgt, float freq, float damp, float lim, float h)
{
	const float w	= PI_MUL_2 * freq;
	float* px		= &x.x;
	float* pv		= &v.x;
	const float* pt	= &tgt.x;
	for (int a = 0; a < 3; ++a)
	{
		pv[a]	= (pv[a] + w * w * (pt[a] - px[a]) * h) / (1.f + 2.f * damp * w * h);
		px[a]	+= pv[a] * h;
		if (px[a] > lim)		{ px[a] = lim;	if (pv[a] > 0.f) pv[a] = 0.f; }
		else if (px[a] < -lim)	{ px[a] = -lim;	if (pv[a] < 0.f) pv[a] = 0.f; }
	}
}

// One frame of one sway: the camera rate (rad/s, x = turning right, y = looking up) sets the target,
// the offsets chase it in fixed sub-steps.
void player_hud::SSway::step(const InertionData& in, const Fvector& rate, float dt)
{
	// targets in setHPB terms: +h turns the muzzle left, +p up, +b drops the right side
	const float rmax	= _max(in.RotMax, 0.f);
	const float pmax	= _max(in.PosMax, 0.f);
	Fvector rt, pt;
	rt.set				( in.RotYaw * rate.x, -in.RotPitch * rate.y, in.RotRoll * rate.x);
	pt.set				(-in.PosX * rate.x,   -in.PosY * rate.y,     0.f);
	clamp				(rt.x, -rmax, rmax);	clamp(rt.y, -rmax, rmax);	clamp(rt.z, -rmax, rmax);
	clamp				(pt.x, -pmax, pmax);	clamp(pt.y, -pmax, pmax);

	float rf = in.RotFreq, rd = in.RotDamp, pf = in.PosFreq, pd = in.PosDamp;
	clamp				(rf, 0.1f, 30.f);	clamp(pf, 0.1f, 30.f);
	clamp				(rd, 0.05f, 4.f);	clamp(pd, 0.05f, 4.f);

	const float span	= _min(dt, 0.1f);	// a hitch is not a long flight
	const int n			= _max(1, _min(48, iCeil(span * 240.f)));
	const float h		= span / float(n);
	for (int s = 0; s < n && h > 0.f; ++s)
	{
		sway_spring		(rot, rot_v, rt, rf, rd, rmax, h);
		sway_spring		(pos, pos_v, pt, pf, pd, pmax, h);
	}
}

void player_hud::SSway::xform(const InertionData& in, Fmatrix& L, float part) const
{
	L.setHPB			(rot.x * part, rot.y * part, rot.z * part);
	Fvector rp;			L.transform_dir(rp, in.RotPivot);
	L.c.set				(in.RotPivot.x - rp.x + pos.x * part, in.RotPivot.y - rp.y + pos.y * part, in.RotPivot.z - rp.z);
}

// Spring-damper sway. How fast the view turned this frame, measured in the camera's own axes, sets
// where the hud should hang (gain * rate, behind the turn); the hud's offset chases that as a damped
// spring, stepped at a fixed rate so the feel does not change with fps. Rotation is underdamped by
// default -- it trails the turn, then swings past centre once the turn stops; translation is
// critically damped and only trails. The rotation is about RotPivot, the shift is added after it.
// The vanilla pitch compensation (a static pose by look pitch) is kept as it was.
//
// The sway of the hud base (the weapon, or the detector when it is alone) moves the whole hands
// frame. A detector next to a weapon has its own sway, with its own parameters and pivot: update()
// puts it on the left arm through m_left_hold, in place of the weapon's (m_sway_left_corr).
void player_hud::update_inertion(Fmatrix& trans)
{
	auto hi = m_attached_items[0] ? m_attached_items[0] : m_attached_items[1];
	if (!hi || !hi->m_parent_hud_item)
	{
		reset_sway	();
		return;
	}
	const InertionData& in	= hi->m_parent_hud_item->CurrentInertionData();

	attachable_hud_item* det = m_attached_items[0] ? m_attached_items[1] : NULL;
	const bool split		= det && det->m_parent_hud_item && !m_left_roots.empty();
	// hand the motion over, so neither arm jumps: a detector drawn next to the weapon starts where the
	// arm is; a weapon put away leaves the base to the detector, which carries on from its own sway
	if (split && !m_sway_split)							m_sway_left	= m_sway;
	else if (!split && m_sway_split && !m_attached_items[0])	m_sway		= m_sway_left;
	m_sway_split			= split;
	const InertionData* ind	= split ? &det->m_parent_hud_item->CurrentInertionData() : NULL;

	// the weapon's own recoil: only a weapon (the right hand) has it, and it starts over with each one
	CHudItem* wpn			= m_attached_items[0] ? m_attached_items[0]->m_parent_hud_item : NULL;
	const HudRecoilData* rd	= wpn ? wpn->CurrentHudRecoilData() : NULL;
	if (wpn != m_recoil_item)
	{
		m_recoil.reset		();
		m_recoil_item		= wpn;
	}

	if (m_sway_frame != Device.dwFrame)		// once per frame, however often the hud is updated
	{
		// Last frame's view direction seen in this frame's axes. A skipped frame (menu, load, another
		// camera) or a jump over 30 degrees (teleport, camera reset) is not a turn.
		Fvector rate;		rate.set(0.f, 0.f, 0.f);
		const float dt		= Device.fTimeDelta;
		if (m_sway_frame && m_sway_frame + 1 == Device.dwFrame && dt > EPS_S)
		{
			const float px	= m_sway_prev_dir.dotproduct(trans.i);
			const float py	= m_sway_prev_dir.dotproduct(trans.j);
			const float pz	= m_sway_prev_dir.dotproduct(trans.k);
			if (pz > 0.866f)
			{
				rate.x		= atan2f(-px, pz) / dt;		// + = turning right
				rate.y		= atan2f(-py, pz) / dt;		// + = looking up
			}
		}
		m_sway_prev_dir		= trans.k;
		m_sway_frame		= Device.dwFrame;

		m_sway.step			(in, rate, dt);
		if (ind)	m_sway_left.step(*ind, rate, dt);
		if (rd)
		{
			const CHudItem* ri	= m_attached_items[0] ? m_attached_items[0]->m_parent_hud_item : NULL;
			m_recoil.step		(*rd, dt, ri && ri->HudRecoilFiringNow());
		}
	}

	// pitch compensation (vanilla)
	const Fmatrix xform		= trans;
	Fvector& origin			= trans.c;
	float pitch				= angle_normalize_signed(xform.k.getP());
	origin.mad				(xform.k, -pitch * in.PitchOffsetD);
	origin.mad				(xform.i, -pitch * in.PitchOffsetR);
	origin.mad				(xform.j, -pitch * in.PitchOffsetN);

	Fmatrix L;				m_sway.xform(in, L);
	// The crosshair's frame: the same, with only hud_crosshair_sway of the sway in it. Kept as what turns
	// the shot's frame into it, put on from the left: cam * Lx * L^-1 * cam^-1 (see m_sway_left_corr).
	float xs				= g_hud_crosshair_sway;
	clamp					(xs, 0.f, 1.f);
	Fmatrix Lx;				m_sway.xform(in, Lx, xs);
	// The recoil goes on after the sway, about the same pivot unless it has its own. It is part of L
	// for the left arm below too, so a detector next to the weapon does not kick with it. The crosshair
	// takes it in full.
	if (rd)
	{
		Fmatrix R;			recoil_xform(*rd, in, R);
		L.mulB_43			(R);
		Lx.mulB_43			(R);
	}
	{
		Fmatrix L_i;		L_i.invert(L);
		Fmatrix cam_i;		cam_i.invert(trans);
		m_xhair_corr.mul_43	(trans, Lx);
		m_xhair_corr.mulB_43(L_i);
		m_xhair_corr.mulB_43(cam_i);
	}
	if (ind)
	{
		// Everything after this point is multiplied on from the right, so the left arm, wanting
		// cam * Ld * rest instead of cam * L * rest, takes (cam * Ld * L^-1 * cam^-1) on from the left.
		Fmatrix Ld;			m_sway_left.xform(*ind, Ld);
		Fmatrix L_i;		L_i.invert(L);
		Fmatrix cam_i;		cam_i.invert(trans);
		m_sway_left_corr.mul_43	(trans, Ld);
		m_sway_left_corr.mulB_43(L_i);
		m_sway_left_corr.mulB_43(cam_i);
	}
	else
		m_sway_left_corr.identity();
	trans.mulB_43			(L);
}


// ---- the weapon's own recoil ------------------------------------------------------------------------
// Each shot the camera kicks (CWeaponShotEffector); the weapon takes HudRecoilData::Inherit of that same
// kick on top of the camera and so leads it, inside a zone about the centre of the view. The lead is
// kept in screen terms (world angles, the hud's own fov taken out): recoil_xform turns it into the hud
// rotation that draws the barrel that far off the centre, and update_fire_ray widens it back, so the
// shot leaves along the barrel as it is seen. A quick spring carries the weapon to a kick, a softer one
// brings it back once the shooting has stopped, swinging a little past the centre.

void player_hud::SRecoil::reset()
{
	tgt.set		(0.f, 0.f);
	x.set		(0.f, 0.f);
	v.set		(0.f, 0.f);
	last_shot	= -1000.f;
	last_input	= -1000.f;
	push_tgt	= 0.f;
	push		= 0.f;
	push_v		= 0.f;
	wave_count	= 0;
	settle_count	= 0;
	settle_armed	= false;
}

// One sub-step of a damped spring, x chasing t: the same scheme as sway_spring, for one axis.
static void recoil_spring(float& x, float& v, float t, float freq, float damp, float h)
{
	const float w	= PI_MUL_2 * freq;
	v				= (v + w * w * (t - x) * h) / (1.f + 2.f * damp * w * h);
	x				+= v * h;
}

// Holds a lead inside a disc of radius r about the centre of the view, cut off at lo (rad, up) below it.
static void recoil_zone(Fvector2& t, float r, float lo)
{
	if (r <= EPS_S)	{ t.set(0.f, 0.f); return; }
	if (t.y < lo)	t.y = lo;
	const float m	= t.magnitude();
	if (m > r)		t.mul(r / m);
}

void player_hud::SRecoil::step(const HudRecoilData& d, float dt, bool firing)
{
	const float now		= Device.fTimeGlobal;
	const float lo		= -d.ZoneDown * d.Radius;

	// the zone can shrink under the lead (aiming in): it stays inside
	recoil_zone			(tgt, d.Radius, lo);
	// nothing has kicked it for RelaxDelay: the lead itself goes back to the centre, and the slide back
	// with it, as fast as a lead of the same size would
	const bool relaxing	= now - last_shot > d.RelaxDelay;
	if (relaxing)
	{
		const float m	= tgt.magnitude();
		const float s	= d.RelaxSpeed * dt;
		if (m <= s)		tgt.set(0.f, 0.f);
		else			tgt.mul((m - s) / m);
		push_tgt		= _max(0.f, push_tgt - d.PushBack * rad2deg(d.RelaxSpeed) * dt);
	}
	push_tgt			= _min(push_tgt, d.PushMax);
	// ...and as it starts back once the shooting has STOPPED it settles with a small roll that dies away: usually
	// to the side it comes back from, mirrored now and then (a random side when it is straight above the centre),
	// by how far it had gone -- in proportion, down to settle_roll_min of the full roll. No two alike: the length, the peak,
	// how many swings and how fast they die away are drawn anew each time. Armed by a shot, fired once the shooting
	// is over -- the weapon stopped working: the trigger let go, the magazine empty, or (pistols, the SVD) the one
	// shot done -- and the way back has begun; "relaxing" alone also comes between the shots of a burst (600 rpm
	// is 0.1 s). Only right then: a settle the shooting ends long after the last shot is dropped, so none ever plays
	// on its own once the weapon is back at rest. Each roll is a wave of its own, added to whatever is left of the
	// one before: tapping does not snap the weapon upright.
	if (relaxing && !firing && settle_armed)
	{
		settle_armed	= false;
		const float m	= x.magnitude();
		const bool fresh	= (now - last_shot) <= d.RelaxDelay + 0.25f;
		if (fresh && d.SettleRoll > EPS_S && d.SettleRollTime > EPS_S && m > EPS_S)
		{
			if (settle_count >= MAX_SETTLES)		// absurdly fast tapping: drop the oldest
			{
				for (int i = 1; i < MAX_SETTLES; ++i)	settles[i - 1] = settles[i];
				--settle_count;
			}
			const float share	= _max(_min(1.f, m / _max(d.Radius, EPS_S)), d.SettleRollMin);
			float side			= (_abs(x.x) > 0.1f * m) ? ((x.x > 0.f) ? 1.f : -1.f) : (::Random.randI(2) ? 1.f : -1.f);
			if (::Random.randF(0.f, 1.f) < 0.4f)	side = -side;		// mirrored
			SSettle& w			= settles[settle_count++];
			w.t					= 0.f;
			w.len				= d.SettleRollTime * ::Random.randF(0.8f, 1.2f);
			w.amp				= side * d.SettleRoll * share * ::Random.randF(0.8f, 1.15f);
			w.cycles			= ::Random.randF(1.f, 1.6f);			// 1: over and a little back; 1.6: one more swing
			w.decay				= ::Random.randF(1.6f, 2.6f);			// how fast the swings die away
		}
	}
	{
		int k = 0;
		for (int i = 0; i < settle_count; ++i)
		{
			settles[i].t	+= dt;
			if (settles[i].t < settles[i].len)
				settles[k++]	= settles[i];
		}
		settle_count	= k;
	}

	// a kick or the mouse is followed by the rise spring, the way back by the relax one
	const bool rising	= (now - last_input) <= d.RelaxDelay;
	float f				= rising ? d.RiseFreq : d.RelaxFreq;
	float z				= rising ? d.RiseDamp : d.RelaxDamp;
	clamp				(f, 0.1f, 40.f);
	clamp				(z, 0.05f, 4.f);

	const float span	= _min(dt, 0.1f);	// a hitch is not a long flight
	const int n			= _max(1, _min(48, iCeil(span * 240.f)));
	const float h		= span / float(n);
	// the slide back follows the shots only: rises with the kicks, goes back once they stop
	float pf			= relaxing ? d.RelaxFreq : d.RiseFreq;
	float pz			= relaxing ? d.RelaxDamp : d.RiseDamp;
	clamp				(pf, 0.1f, 40.f);
	clamp				(pz, 0.05f, 4.f);
	for (int s = 0; s < n && h > 0.f; ++s)
	{
		recoil_spring	(x.x, v.x, tgt.x, f, z, h);
		recoil_spring	(x.y, v.y, tgt.y, f, z, h);
		recoil_spring	(push, push_v, push_tgt, pf, pz, h);
	}
	// a swing past the rest may push it a little forward, not far
	const float pmax	= d.PushMax * 1.25f, pmin = -d.PushMax * 0.25f;
	if (push > pmax)		{ push = pmax;	if (push_v > 0.f) push_v = 0.f; }
	else if (push < pmin)	{ push = pmin;	if (push_v < 0.f) push_v = 0.f; }
	// a swing past the centre may leave the zone a little, not far
	Fvector2 held		= x;
	recoil_zone			(held, d.Radius * 1.25f, lo - 0.25f * d.Radius);
	if (held.x != x.x || held.y != x.y)
	{
		x				= held;
		v.set			(0.f, 0.f);
	}

	int w = 0;
	for (int i = 0; i < wave_count; ++i)
	{
		waves[i].t		+= dt;
		if (waves[i].t < waves[i].len)
			waves[w++]	= waves[i];
	}
	wave_count			= w;
}

// The per-shot roll: one damped sine cycle per shot, to a random side, the camera's own shape
// (CWeaponShotEffector::GetRoll). Overlapping shots add up.
float player_hud::SRecoil::roll() const
{
	float r = 0.f;
	for (int i = 0; i < wave_count; ++i)
	{
		const float t	= waves[i].t / waves[i].len;
		if (t < 1.f)	r += waves[i].amp * _sin(PI_MUL_2 * t) * (1.f - t);
	}
	// the settle rolls: `cycles` swings each, eased in over the first 12% and dying away by (1 - u)^decay --
	// over to the side, past the centre once or twice, and still. They add up.
	for (int i = 0; i < settle_count; ++i)
	{
		const SSettle& w	= settles[i];
		const float u	= w.t / w.len;
		if (u >= 1.f)	continue;
		const float e	= _min(u / 0.12f, 1.f);
		const float in	= e * e * (3.f - 2.f * e);
		r				+= w.amp * _sin(PI_MUL_2 * w.cycles * u) * powf(1.f - u, w.decay) * in;
	}
	return r;
}

// The lead as a hud rotation about the recoil's pivot (the sway's when it has none of its own).
void player_hud::recoil_xform(const HudRecoilData& d, const InertionData& in, Fmatrix& L) const
{
	float k				= LaserBeam_HudToWorldK();
	if (k < EPS_S)		k = 1.f;
	// setHPB: +h turns the muzzle left, +p up
	L.setHPB			(-m_recoil.x.x / k, m_recoil.x.y / k, m_recoil.roll());
	const Fvector& pv	= d.HasPivot ? d.Pivot : in.RotPivot;
	Fvector rp;			L.transform_dir(rp, pv);
	L.c.sub				(pv, rp);
	// the weapon slides back by the kicks upwards (push_back m per degree, up to push_max)
	L.c.z				-= m_recoil.push;
}

void player_hud::recoil_shot(float kick_vert, float kick_horz, float& over_vert, float& over_horz)
{
	over_vert				= 0.f;
	over_horz				= 0.f;
	CHudItem* wpn			= m_attached_items[0] ? m_attached_items[0]->m_parent_hud_item : NULL;
	const HudRecoilData* d	= wpn ? wpn->CurrentHudRecoilData() : NULL;
	if (!d)					return;
	if (wpn != m_recoil_item)
	{
		m_recoil.reset		();
		m_recoil_item		= wpn;
	}

	// the shot effector's horizontal kick turns the camera left (ChangeHP: yaw -= ...)
	Fvector2 want;			want.set(-kick_horz * d->InheritHorz, kick_vert * d->Inherit);
	Fvector2 t;				t.set(m_recoil.tgt.x + want.x, m_recoil.tgt.y + want.y);
	recoil_zone				(t, d->Radius, -d->ZoneDown * d->Radius);
	// With camera_split the weapon's lead is the camera's kick taken away from it: what the zone had no
	// room for goes back to the camera, so the shot as a whole still turns by the full kick.
	if (d->CameraSplit > 0.f)
	{
		over_vert			=  (want.y - (t.y - m_recoil.tgt.y)) * d->CameraSplit;
		over_horz			= -(want.x - (t.x - m_recoil.tgt.x)) * d->CameraSplit;
	}
	m_recoil.tgt			= t;
	// the slide back takes the kick as the weapon was given it -- not what the zone or the mouse left of
	// it -- so it builds up over a burst whether the climb is held down or not
	if (want.y > 0.f)
		m_recoil.push_tgt	= _min(m_recoil.push_tgt + d->PushBack * rad2deg(want.y), d->PushMax);
	m_recoil.last_shot		= Device.fTimeGlobal;
	m_recoil.last_input		= Device.fTimeGlobal;
	m_recoil.settle_armed	= true;		// the settle roll comes once the trigger is let go

	if (d->Roll > EPS_S && d->RollTime > EPS_S)
	{
		if (m_recoil.wave_count >= SRecoil::MAX_WAVES)		// absurdly fast fire: drop the oldest
		{
			for (int i = 1; i < SRecoil::MAX_WAVES; ++i)	m_recoil.waves[i - 1] = m_recoil.waves[i];
			--m_recoil.wave_count;
		}
		SRecoil::SWave& w	= m_recoil.waves[m_recoil.wave_count++];
		w.t					= 0.f;
		w.len				= d->RollTime;
		w.amp				= ::Random.randI(2) ? d->Roll : -d->Roll;
	}
}

// While the trigger is held the weapon takes Mouse of the mouse inside its zone: the shot moves with the
// mouse as fast as ever, the camera follows at the rest of the speed, and all of it once the weapon is at
// the edge. right/up (rad) come back as what is left for the camera.
void player_hud::recoil_mouse(float& right, float& up)
{
	CHudItem* wpn			= m_attached_items[0] ? m_attached_items[0]->m_parent_hud_item : NULL;
	if (!wpn || wpn != m_recoil_item || !wpn->HudRecoilFiringNow())	return;
	const HudRecoilData* d	= wpn->CurrentHudRecoilData();
	if (!d || (d->Mouse <= 0.f && d->MouseHorz <= 0.f))	return;

	Fvector2 t;				t.set(m_recoil.tgt.x + right * d->MouseHorz, m_recoil.tgt.y + up * d->Mouse);
	recoil_zone				(t, d->Radius, -d->ZoneDown * d->Radius);
	right					-= t.x - m_recoil.tgt.x;
	up						-= t.y - m_recoil.tgt.y;
	m_recoil.tgt			= t;
	m_recoil.last_input		= Device.fTimeGlobal;
}

void player_hud::recoil_reset()
{
	m_recoil.reset			();
}

// ---- the shot's ray -----------------------------------------------------------------------------------

// Where the hud weapon's shot goes this frame (fire_ray_local): from the hip, the hands model's own ray
// (hud_item_measures::m_hip_fire_*), with every procedural offset on the hands -- sway, recoil, aim and
// lowering offsets -- and none of the weapon's animation; aiming, the eye's own line, carried by the sway
// and the recoil only, so the sights and the shot move together. Blended by the aim factor, then widened
// out of the hud's fov into world terms (as LaserBeam_HudPointToWorld does), kept in the hud camera's axes.
void player_hud::update_fire_ray()
{
	const CHudItem* prev	= m_fire_item;
	m_fire_item				= NULL;
	attachable_hud_item* hi	= m_attached_items[0];
	if (!hi || !hi->m_parent_hud_item || !hi->m_model)	{ m_fire_rest_since = -1.f; return; }
	CHudItem* item			= hi->m_parent_hud_item;
	hud_item_measures& M	= hi->m_measures;
	if (item != prev)
	{
		m_fire_rest_since	= -1.f;
		const shared_str& ws = item->object().cNameSect();
		if (ws != M.m_hip_fire_wpn)
			M.load_hip_fire	(hi->m_sect_name, ws);	// the weapon's own section may set the hip ray
	}

	Fmatrix hands_i;		hands_i.invert(m_transform);

	// No hip_fire_point: take the ray off the weapon's fire point and barrel (setup_firedeps -- fire_bone +
	// fire_point, along the item's forward axis) once it has stood at rest for a moment, idle, not aiming,
	// not lowered, the actor standing, and keep it in the hands' space from then on.
	if (!M.m_hip_fire_cfg && M.m_prop_flags.test(hud_item_measures::e_fire_point))
	{
		bool rest			= item->GetState() == CHUDState::eIdle && item->GetInertionAimFactor() <= 0.f && !m_lower_reported;
		if (rest)
			if (CActor* A = Actor())	rest = !(A->MovingState() & (mcAnyMove | mcSprint | mcJump | mcFall));
		const float now		= Device.fTimeGlobal;
		if (!rest)							m_fire_rest_since = -1.f;
		else if (m_fire_rest_since < 0.f)	m_fire_rest_since = now;
		else if (!M.m_hip_fire_set && now - m_fire_rest_since > 0.5f)
		{
			firedeps fd;
			hi->setup_firedeps		(fd);
			hands_i.transform_tiny	(M.m_hip_fire_point, fd.vLastFP);
			if (!M.m_hip_fire_dir_cfg)
			{
				hands_i.transform_dir	(M.m_hip_fire_dir, fd.vLastFD);
				M.m_hip_fire_dir.normalize_safe();
			}
			M.m_hip_fire_set		= _valid(M.m_hip_fire_point) && _valid(M.m_hip_fire_dir);
		}
	}

	if (item != prev)
		m_ray_slide[0] = m_ray_slide[1] = -1.f;
	const bool gl			= item->InertionGrenadeModeNow();
	// the grenade launcher keeps its hip shot along the barrel: it is aimed with its own sight
	m_ray_zero				= gl ? 0.f : (M.m_hip_fire_zero_dist >= 0.f ? M.m_hip_fire_zero_dist : g_hud_fire_zero_dist);
	m_ray_aim				= gl ? 0.f : item->GetInertionAimFactor();
	clamp					(m_ray_aim, 0.f, 1.f);
	m_ray_optic				= item->HudOpticAimFactor();
	const float k			= LaserBeam_HudToWorldK();
	Fmatrix cam_i;			cam_i.invert(m_cam_trans);
	// the slide eases once per frame, however often the hud is updated in it
	const float slide_dt	= m_slide_frame != Device.dwFrame ? _min(Device.fTimeDelta, 0.1f) : 0.f;
	m_slide_frame			= Device.dwFrame;

	// One ray, given the hands' frame and the sway-and-recoil frame of the view it is taken in: the shot's
	// own (m_transform, m_proc_trans) or the crosshair's (the same with m_xhair_corr on). Kept as it is
	// before the aim: the barrel's line and the view's, in the hud camera's axes, world terms.
	auto ray = [&](const Fmatrix& hands, const Fmatrix& view, SFireRay& r, float& slide)
	{
		r.aimed				= false;
		if (M.m_hip_fire_set)
		{
			hands.transform_tiny		(r.hp, M.m_hip_fire_point);
			if (m_ray_zero <= 0.f && M.m_hip_fire_converge > EPS_L)
			{
				Fvector c;	view.transform_tiny(c, Fvector().set(0.f, 0.f, M.m_hip_fire_converge));
				r.hd.sub	(c, r.hp);
			}
			else
			{
				hands.transform_dir		(r.hd, M.m_hip_fire_dir);
				r.aimed		= m_ray_zero > 0.f;
			}
		}
		else	// not known yet: from the eye, as when aiming
		{
			r.hp.set		(view.c);
			r.hd.set		(view.k);
		}
		r.ap				= view.c;
		r.ad				= view.k;

		cam_i.transform_tiny	(r.hp);
		cam_i.transform_dir		(r.hd);
		cam_i.transform_tiny	(r.ap);
		cam_i.transform_dir		(r.ad);

		// a hud point (x, y, z) is drawn over the pixel the world draws (x*k, y*k, z) on; a line maps onto a line
		r.hp.x *= k;	r.hp.y *= k;	r.hd.x *= k;	r.hd.y *= k;	r.hd.normalize_safe();
		r.ap.x *= k;	r.ap.y *= k;	r.ad.x *= k;	r.ad.y *= k;	r.ad.normalize_safe();

		// the slide follows what is in front of the weapon now, eased (aim_slide)
		if (r.aimed)
		{
			const float want	= aim_slide(r, aim_depth(m_cam_trans, r));
			if (slide < 0.f)	slide = want;
			else
			{
				const float tau	= _max(g_hud_fire_slide_time, 0.f);
				slide			= tau > EPS_S ? slide + (want - slide) * (1.f - expf(-slide_dt / tau)) : want;
			}
		}
		else
			slide			= -1.f;
	};

	ray						(m_transform, m_proc_trans, m_ray[0], m_ray_slide[0]);
	Fmatrix xh;				xh.mul_43(m_xhair_corr, m_transform);
	Fmatrix xv;				xv.mul_43(m_xhair_corr, m_proc_trans);
	ray						(xh, xv, m_ray[1], m_ray_slide[1]);

	m_fire_item				= item;
	m_fire_frame			= Device.dwFrame;
}

// hip_fire_zero_dist: the laser's parallax zero (laserdot_zero_dist), for the shot. Everything in the hud
// camera's axes, world terms. The ray along the barrel (hp, hd) is turned onto a target point at the depth D
// of whatever lies under the middle of the view (ap, ad):
//     target = centre + (barrel - centre) * w,   w = 1 - (D - muzzle) / zero, held in 0..1
// centre: the middle of the view at that depth; barrel: the barrel's own line at that depth; muzzle: how far
// ahead of the eye the barrel's point is. From zero metres past the muzzle on, w = 0: the shot heads for the
// middle of the view whatever the distance, so the crosshair stays where it is when the mouse sweeps over
// things near and far. Closer, it slides back onto the barrel's line, and right at the muzzle it is on it --
// where the round really comes out -- instead of jumping to the middle.
// The slide is kept as w / D, the crosshair's angle off the middle per metre of the barrel's offset: eased
// once a frame (update_fire_ray), so a pillar crossing the view does not snap it, while the depth itself is
// taken again for every ray asked for (fire_ray_local), with the camera of that moment.
// The middle of the view is the line from the eye itself (the camera's origin, 0 in these axes) along the
// view's axis with the sway and recoil on it -- not from the hud frame's origin, which the pitch
// compensation and the sway's shift move off the eye: a line beside the eye would put the target off the
// middle by that offset over the distance, a little more for near things than for far ones.

// see-through as the crosshair's own pick (HUDTarget.cpp): what is seen through -- leaves, nets, glass --
// does not stop it, so the shot is aimed at the very surface the crosshair is drawn on
struct SAimPick
{
	float				power;
	float				range;
	CObject*			O;
};
static BOOL aim_pick_callback(collide::rq_result& result, LPVOID params)
{
	SAimPick* pp		= (SAimPick*)params;
	if (!result.O)
	{
		CDB::TRI* T		= Level().ObjectSpace.GetStaticTris() + result.element;
		SGameMtl* mtl	= GMLib.GetMaterialByIdx(T->material);
		pp->power		*= mtl->fVisTransparencyFactor;
		if (pp->power > 0.4f)	return TRUE;
	}
	pp->range			= result.range;
	pp->O				= result.O;
	return				FALSE;
}

float player_hud::aim_depth(const Fmatrix& cam, const SFireRay& r, CObject** O) const
{
	const float range		= 200.f;
	if (O)					*O = NULL;
	CActor* A				= Actor();
	if (!A)					return range;
	const Fvector& wo		= cam.c;
	Fvector wd;
	cam.transform_dir		(wd, r.ad);
	wd.normalize_safe		();
	if (!_valid(wo) || !_valid(wd))	return range;

	static collide::rq_results s_rqr;
	SAimPick pp;			pp.power = 1.f;	pp.range = range;	pp.O = NULL;
	collide::ray_defs RD	(wo, wd, range, CDB::OPT_CULL, collide::rqtBoth);
	s_rqr.r_clear			();
	Level().ObjectSpace.RayQuery(s_rqr, RD, aim_pick_callback, &pp, NULL, A);
	if (O)					*O = pp.O;
	return					pp.range;
}

// the barrel's point off the view's line: how far ahead of the eye (the muzzle's depth)
static float aim_ahead(const player_hud::SFireRay& r)
{
	return					r.hp.dotproduct(r.ad);
}

// nothing is aimed at behind the muzzle (with the barrel in a wall the shot starts at the wall: HudFireRay):
// held 2 cm past it, so the crosshair stands all but on the muzzle as the barrel meets a wall and the hit
// there takes over
static float aim_clamp_depth(const player_hud::SFireRay& r, float D)
{
	return					_max(_max(D, aim_ahead(r) + 0.02f), 0.1f);
}

float player_hud::aim_slide(const SFireRay& r, float D) const
{
	if (m_ray_zero <= EPS_L)	return 0.f;
	D						= aim_clamp_depth(r, D);
	return					_max(0.f, 1.f - (D - aim_ahead(r)) / m_ray_zero) / D;
}

void player_hud::aim_ray(const SFireRay& r, float slide, float D, Fvector& hd, Fvector* target_out) const
{
	D						= aim_clamp_depth(r, D);
	const float ahead		= aim_ahead(r);
	float w					= slide * D;
	clamp					(w, 0.f, 1.f);

	Fvector P;				P.mad(r.hp, r.ad, -ahead);
	Fvector centre;			centre.mul(r.ad, D);
	Fvector barrel;
	const float c			= r.hd.dotproduct(r.ad);
	if (c > 0.1f)			barrel.mad(r.hp, r.hd, (D - ahead) / c);
	else					barrel.add(centre, P);
	Fvector target;			target.sub(barrel, centre);
	target.mad				(centre, target, w);
	if (target_out)			*target_out = target;

	Fvector nd;				nd.sub(target, r.hp);
	if (nd.square_magnitude() < EPS_S)	return;
	nd.normalize			();
	if (_valid(nd))			hd = nd;
}

bool player_hud::fire_ray_local(const CHudItem* item, const Fmatrix& cam, Fvector& pos, Fvector& dir, bool crosshair,
								 float* target_dist, CObject** target_obj) const
{
	if (target_dist)		*target_dist = -1.f;
	if (target_obj)			*target_obj = NULL;
	if (!item || item != m_fire_item || Device.dwFrame > m_fire_frame + 2)	return false;
	const int i				= crosshair ? 1 : 0;
	const SFireRay& r		= m_ray[i];
	Fvector hp = r.hp, hd = r.hd, ap = r.ap, ad = r.ad;

	// aimed at what lies under the middle of the view right now
	bool have_target		= false;
	Fvector target;
	CObject* tobj			= NULL;
	if (r.aimed && m_ray_slide[i] >= 0.f)
	{
		const float D		= aim_depth(cam, r, &tobj);
		aim_ray				(r, m_ray_slide[i], D, hd, &target);
		// Close up the target is held just past the muzzle, on the barrel's line: the crosshair moves along
		// the line from the middle of the view to the muzzle and never off it onto what lies behind an edge.
		// (With the barrel in a wall HudFireRay starts the ray at the wall and aims it at the target from there.)
		have_target			= true;
	}

	// through an optical sight the shot goes straight down the middle of the view: the 2D reticle and the
	// 3D lens show that, not the weapon's sway
	if (m_ray_optic > 0.f)
	{
		ap.mul				(1.f - m_ray_optic);
		ad.lerp				(ad, Fvector().set(0.f, 0.f, 1.f), m_ray_optic);
		ad.normalize_safe	();
	}

	pos.lerp				(hp, ap, m_ray_aim);
	dir.lerp				(hd, ad, m_ray_aim);
	dir.normalize_safe		();
	if (!_valid(pos) || !_valid(dir) || dir.z <= 0.f)	return false;	// a weapon pointing back at the eye is no shot

	// from the hip, the ray runs through the target: how far along it, and what the eye sees there
	if (have_target && m_ray_aim <= EPS_L && m_ray_optic <= EPS_L)
	{
		if (target_dist)	*target_dist = pos.distance_to(target);
		if (target_obj)		*target_obj = tobj;
	}
	return					true;
}

void player_hud::fire_ray_resample()
{
	attachable_hud_item* hi	= m_attached_items[0];
	if (!hi)				{ Msg("~ no hud weapon"); return; }
	if (hi->m_measures.m_hip_fire_cfg)
	{
		Msg("~ [%s] hip_fire_point is set in the config, nothing to take", hi->m_sect_name.c_str());
		return;
	}
	hi->m_measures.m_hip_fire_set	= false;
	m_fire_rest_since				= -1.f;
	Msg("~ [%s] the hip ray will be taken off the barrel again (stand still, not aiming)", hi->m_sect_name.c_str());
}

void player_hud::fire_ray_dump()
{
	attachable_hud_item* hi	= m_attached_items[0];
	if (!hi)				{ Msg("~ no hud weapon"); return; }
	const hud_item_measures& M = hi->m_measures;
	Msg("~ [%s] hip ray: %s", hi->m_sect_name.c_str(),
		M.m_hip_fire_cfg ? "configured" : (M.m_hip_fire_set ? "taken off the barrel" : "not taken yet"));
	Msg("hip_fire_point			= %f, %f, %f", M.m_hip_fire_point.x, M.m_hip_fire_point.y, M.m_hip_fire_point.z);
	Msg("hip_fire_dir			= %f, %f, %f", M.m_hip_fire_dir.x, M.m_hip_fire_dir.y, M.m_hip_fire_dir.z);
	Msg("hip_fire_converge		= %f", M.m_hip_fire_converge);
	if (M.m_hip_fire_zero_dist >= 0.f)	Msg("hip_fire_zero_dist		= %f", M.m_hip_fire_zero_dist);
	else								Msg("; hip_fire_zero_dist	= %f (hud_fire_zero_dist)", g_hud_fire_zero_dist);
}

// ---- the hip ray baked off the first frame of the idle ------------------------------------------------

// The hip ray as the weapon holds it at the very first frame of its idle (anm_idle), in the hands' own
// space: the hands and the item are posed at that frame, read, and left so -- whoever calls this gives
// the attached items their motions back (bake_restore). Nothing of what the idle does after that frame
// (breathing) gets in, nor any procedural offset: those come on top through m_transform.
bool player_hud::bake_hip_ray(attachable_hud_item* hi, Fvector& pos, Fvector& dir)
{
	hud_item_measures& M	= hi->m_measures;
	if (!m_model || !hi->m_model || !M.m_prop_flags.test(hud_item_measures::e_fire_point))	return false;
	if (hi->m_attach_place_idx >= m_ancors.size())						return false;
	if (!pSettings->line_exist(hi->m_sect_name, "anm_idle"))			return false;

	// anm_idle = <hands motion>[, <item motion>], as player_hud_motion_container::load reads it
	LPCSTR anm				= pSettings->r_string(hi->m_sect_name, "anm_idle");
	string512 hands_name, item_name;
	_GetItem				(anm, 0, hands_name);
	if (_GetItemCount(anm) >= 2)	_GetItem(anm, 1, item_name);
	else							xr_strcpy(item_name, hands_name);

	const MotionID hm		= m_model->ID_Cycle_Safe(hands_name);
	if (!hm.valid())
	{
		Msg("! [%s] anm_idle: the hands have no motion [%s]", hi->m_sect_name.c_str(), hands_name);
		return false;
	}

	// the hands at the idle's frame 0, every partition, full weight
	const u16 hpc			= m_model->partitions().count();
	for (u16 pid = 0; pid < hpc; ++pid)
		if (CBlend* B = m_model->PlayCycle(pid, hm, FALSE))
		{
			B->timeCurrent	= 0.f;
			B->blendAmount	= 1.f;
			B->blendPower	= 1.f;
		}
	IKinematics* HK			= m_model->dcast_PKinematics();
	HK->CalculateBones_Invalidate();
	HK->CalculateBones		(TRUE);
	const Fmatrix anchor	= HK->LL_GetTransform(m_ancors[hi->m_attach_place_idx]);

	// the item at its own motion's frame 0 (its plain idle when it has no such motion), root held still
	// as attachable_hud_item::anim_play holds it
	if (IKinematicsAnimated* ka = hi->m_model->dcast_PKinematicsAnimated())
	{
		MotionID im			= ka->ID_Cycle_Safe(item_name);
		if (!im.valid())	im = ka->ID_Cycle_Safe("idle");
		if (im.valid())
		{
			CBoneInstance& root	= hi->m_model->LL_GetBoneInstance(hi->m_model->LL_GetBoneRoot());
			root.set_callback_overwrite(TRUE);
			root.mTransform.identity();
			const u16 ipc	= ka->partitions().count();
			for (u16 pid = 0; pid < ipc; ++pid)
				if (CBlend* B = ka->PlayCycle(pid, im, FALSE))
				{
					B->timeCurrent	= 0.f;
					B->blendAmount	= 1.f;
					B->blendPower	= 1.f;
				}
		}
	}
	hi->m_model->CalculateBones_Invalidate();
	hi->m_model->CalculateBones	(TRUE);

	// the item in the hands' space: calc_transform and attachable_hud_item::update without m_transform
	Fvector ypr				= M.m_item_attach[1];
	ypr.mul					(PI / 180.f);
	Fmatrix off;			off.setHPB(ypr.x, ypr.y, ypr.z);
	off.translate_over		(M.m_item_attach[0]);
	Fmatrix item;			item.mul_43(anchor, off);
	if (!fsimilar(M.m_item_scale, 1.f))
	{
		Fmatrix s;			s.identity();
		s.scale				(M.m_item_scale, M.m_item_scale, M.m_item_scale);
		item.mulB_43		(s);
	}

	// as setup_firedeps: the fire point on its bone, the direction along the item's forward axis
	Fvector p;
	hi->m_model->LL_GetTransform(M.m_fire_bone).transform_tiny(p, M.m_fire_point_offset);
	item.transform_tiny		(pos, p);
	dir.set					(0.f, 0.f, 1.f);
	item.transform_dir		(dir);
	dir.normalize_safe		();
	return					_valid(pos) && _valid(dir);
}

// The attached items take their motions back after a bake (the hands were posed for it).
void player_hud::bake_restore()
{
	for (u16 i = 0; i < 2; ++i)
	{
		attachable_hud_item* a	= m_attached_items[i];
		if (!a || !a->m_parent_hud_item)	continue;
		const shared_str cur	= a->m_parent_hud_item->CurrentMotion();
		if (cur.size())			a->m_parent_hud_item->PlayHUDMotion_noCB(cur, FALSE);
	}
	if (m_model)
	{
		m_model->dcast_PKinematics()->CalculateBones_Invalidate();
		m_model->dcast_PKinematics()->CalculateBones	(TRUE);
	}
}

static void bake_print(LPCSTR sect, const Fvector& p, const Fvector& d)
{
	Msg("[%s]", sect);
	Msg("hip_fire_point			= %f, %f, %f", p.x, p.y, p.z);
	Msg("hip_fire_dir			= %f, %f, %f", d.x, d.y, d.z);
}

// console hud_fire_ray_bake: the weapon in hand, applied at once and printed for its hud section
void player_hud::fire_ray_bake()
{
	attachable_hud_item* hi	= m_attached_items[0];
	if (!hi || !hi->m_parent_hud_item)	{ Msg("~ no hud weapon"); return; }
	if (hi->m_parent_hud_item->GetState() != CHUDState::eIdle)
	{
		Msg("~ [%s] the weapon is busy: bake it while it stands idle", hi->m_sect_name.c_str());
		return;
	}
	Fvector p, d;
	const bool ok			= bake_hip_ray(hi, p, d);
	bake_restore			();
	if (!ok)				{ Msg("! [%s] no hip ray to bake (fire_bone / anm_idle)", hi->m_sect_name.c_str()); return; }

	hud_item_measures& M	= hi->m_measures;
	M.m_hip_fire_point		= p;
	if (!M.m_hip_fire_dir_cfg)	M.m_hip_fire_dir = d;
	M.m_hip_fire_set		= true;
	Msg("~ [%s] hip ray baked off the first frame of anm_idle, in use now:", hi->m_sect_name.c_str());
	bake_print				(hi->m_sect_name.c_str(), p, d);
	if (M.m_hip_fire_dir_cfg)	Msg("~ (hip_fire_dir is set in the config and stays as it is)");
}

// console hud_fire_ray_bake_all: every hud section of a gun (a fire_bone, an anm_idle, a weapon section
// naming it), written to $logs$\hud_fire_rays.ltx. Sections not in the pool get their model loaded for
// the moment. The hands are the ones worn now: their motions are what the idle poses.
void player_hud::fire_ray_bake_all()
{
	if (!m_model)			{ Msg("~ no hands"); return; }
	for (u16 i = 0; i < 2; ++i)
		if (m_attached_items[i] && m_attached_items[i]->m_parent_hud_item
			&& m_attached_items[i]->m_parent_hud_item->GetState() != CHUDState::eIdle)
		{
			Msg("~ the item in hand is busy: bake while it stands idle (or with nothing in hand)");
			return;
		}

	// the hud sections, once each, in the order the weapons come
	xr_vector<shared_str>	huds;
	CInifile::Root& R		= pSettings->sections();
	for (CInifile::RootIt it = R.begin(); it != R.end(); ++it)
	{
		const shared_str& s	= (*it)->Name;
		if (!pSettings->line_exist(s, "hud") || !pSettings->line_exist(s, "fire_point"))	continue;
		const shared_str h	= pSettings->r_string(s, "hud");
		if (!pSettings->section_exist(h) || !pSettings->line_exist(h, "fire_bone")
			|| !pSettings->line_exist(h, "anm_idle") || !pSettings->line_exist(h, "item_visual"))	continue;
		if (std::find(huds.begin(), huds.end(), h) == huds.end())	huds.push_back(h);
	}

	IWriter* F				= FS.w_open("$logs$", "hud_fire_rays.ltx");
	if (!F)					{ Msg("! can't write $logs$\\hud_fire_rays.ltx"); return; }
	F->w_string				("; hip_fire_point / hip_fire_dir off the first frame of each anm_idle (hud_fire_ray_bake_all)");
	F->w_string				(make_string("; hands: %s", m_sect_name.c_str()).c_str());
	F->w_string				("");

	u32 done = 0, failed = 0;
	for (u32 i = 0; i < huds.size(); ++i)
	{
		const shared_str& h	= huds[i];
		attachable_hud_item* hi	= NULL;
		bool temp			= false;
		for (u32 k = 0; k < m_pool.size(); ++k)
			if (m_pool[k]->m_sect_name == h)	{ hi = m_pool[k]; break; }
		if (!hi)
		{
			hi				= xr_new<attachable_hud_item>(this);
			hi->load		(h);
			temp			= true;
		}

		Fvector p, d;
		if (bake_hip_ray(hi, p, d))
		{
			F->w_string		(make_string("[%s]", h.c_str()).c_str());
			F->w_string		(make_string("hip_fire_point			= %f, %f, %f", p.x, p.y, p.z).c_str());
			F->w_string		(make_string("hip_fire_dir			= %f, %f, %f", d.x, d.y, d.z).c_str());
			F->w_string		("");
			++done;
		}
		else
		{
			F->w_string		(make_string("; [%s]: nothing baked (see the log)", h.c_str()).c_str());
			++failed;
		}
		if (temp)			xr_delete(hi);
	}
	FS.w_close				(F);
	bake_restore			();
	Msg("~ hip rays baked for %d hud sections (%d without one) -> $logs$\\hud_fire_rays.ltx", done, failed);
}

attachable_hud_item* player_hud::create_hud_item(const shared_str& sect)
{
	xr_vector<attachable_hud_item*>::iterator it = m_pool.begin();
	xr_vector<attachable_hud_item*>::iterator it_e = m_pool.end();
	for(;it!=it_e;++it)
	{
		attachable_hud_item* itm = *it;
		if(itm->m_sect_name==sect)
			return itm;
	}
	attachable_hud_item* res	= xr_new<attachable_hud_item>(this);
	res->load					(sect);
	res->m_hand_motions.load	(m_model, sect);
	m_pool.push_back			(res);

	return	res;
}

bool player_hud::allow_activation(CHudItem* item)
{
	if(m_attached_items[1])
		return m_attached_items[1]->m_parent_hud_item->CheckCompatibility(item);
	// Third person: nothing is attached to the hud, so the left-hand item above is never there and ANY
	// weapon could be drawn next to the detector. Ask the detector itself, out of the actor's slot, the
	// same question -- it puts itself away when the answer is no, exactly as with the hud (its motions
	// run on their own timing there), and the weapon comes out after it.
	if (CActor* A = Actor())
		if (CCustomDetector* D = smart_cast<CCustomDetector*>(A->inventory().ItemFromSlot(DETECTOR_SLOT)))
			if (D->GetState() != CHUDState::eHidden && D != item)
				return D->CheckCompatibility(item);
	return true;
}

void player_hud::attach_item(CHudItem* item)
{
	attachable_hud_item* pi			= create_hud_item(item->HudSection());
	int item_idx					= pi->m_attach_place_idx;
	
	if(m_attached_items[item_idx] != pi || pi->m_parent_hud_item != item) {
		if(m_attached_items[item_idx])
			m_attached_items[item_idx]->m_parent_hud_item->on_b_hud_detach();

		m_attached_items[item_idx]						= pi;
		pi->m_parent_hud_item							= item;

		if(item_idx==0 && m_attached_items[1])
			m_attached_items[1]->m_parent_hud_item->CheckCompatibility(item);

		item->on_a_hud_attach();
	}
	pi->m_parent_hud_item							= item;
}

void player_hud::detach_item_idx(u16 idx)
{
	if( NULL==attached_item(idx) )					return;

	m_attached_items[idx]->m_parent_hud_item->on_b_hud_detach();

	m_attached_items[idx]->m_parent_hud_item		= NULL;
	m_attached_items[idx]							= NULL;

	if(idx==1 && attached_item(0))
	{
		u16 part_idR			= m_model->partitions().part_id("right_hand");
		u32 bc					= m_model->LL_PartBlendsCount(part_idR);
		for(u32 bidx=0; bidx<bc; ++bidx) {
			CBlend* BR = m_model->LL_PartBlend(part_idR, bidx);
			if (!BR) {
				continue;
			}

			MotionID motionId = BR->motionID;
			u16 pc = m_model->partitions().count();
			for (u16 pid = 0; pid < pc; ++pid) {
				if (pid != part_idR) {
					CBlend* B = m_model->PlayCycle(pid, motionId, TRUE); //this can destroy BR calling UpdateTracks !
					if (BR->blend != CBlend::eFREE_SLOT) {
						u16 bop = B->bone_or_part;
						*B = *BR;
						B->bone_or_part = bop;
					}
				}
			}
		}
	} else {
		if (idx == 0 && attached_item(1)) {
			OnMovementChanged(mcAnyMove);
		}
	}
}

void player_hud::detach_item(CHudItem* item)
{
	if( NULL==item->HudItemData() )		return;
	u16 item_idx						= item->HudItemData()->m_attach_place_idx;

	if( m_attached_items[item_idx]==item->HudItemData() )
	{
		detach_item_idx	(item_idx);
	}
}

void player_hud::calc_transform(u16 attach_slot_idx, const Fmatrix& offset, Fmatrix& result)
{
	Fmatrix ancor_m			= m_model->dcast_PKinematics()->LL_GetTransform(m_ancors[attach_slot_idx]);
	result.mul				(m_transform, ancor_m);
	result.mulB_43			(offset);
}

namespace
{
	struct SHandBoundCollect : public SEnumVerticesCallback
	{
		Fmatrix				to_bone;	// bind-pose model space -> bone space
		xr_vector<Fvector>	points;
		virtual void operator () (const Fvector& p)	{ Fvector q; to_bone.transform_tiny(q, p); points.push_back(q); }
	};
}

void player_hud::build_hand_bounds()
{
	IKinematics* K			= m_model->dcast_PKinematics();
	xr_vector<Fmatrix> binds;
	K->LL_GetBindTransform	(binds);

	m_hand_bounds.resize	(K->LL_BoneCount());
	for (u16 b = 0; b < K->LL_BoneCount(); ++b)
	{
		SHandBound& S		= m_hand_bounds[b];
		S.center.set		(0.f, 0.f, 0.f);
		S.radius			= 0.f;

		SHandBoundCollect C;
		C.to_bone.invert	(binds[b]);
		K->EnumBoneVertices	(C, b);
		if (C.points.empty())	continue;

		Fbox box;			box.invalidate();
		for (const Fvector& p : C.points)	box.modify(p);
		box.getcenter		(S.center);
		float r2			= 0.f;
		for (const Fvector& p : C.points)	r2 = _max(r2, p.distance_to_sqr(S.center));
		// a bit of slack: a vertex shared with the next bone leaves this one's rigid pose as the joint bends
		S.radius			= _sqrt(r2) + 0.02f;
	}
}

bool player_hud::pick_hands(const Fvector& from, const Fvector& dir, float& dist)
{
	if (!m_model)					return false;
	if (m_hand_bounds.empty())		build_hand_bounds();

	IKinematics* K	= m_model->dcast_PKinematics();
	bool hit		= false;
	for (u16 b = 0; b < (u16)m_hand_bounds.size(); ++b)
	{
		const SHandBound& S	= m_hand_bounds[b];
		if (S.radius <= 0.f || !K->LL_GetBoneVisible(b))	continue;

		Fmatrix M;			M.mul_43(m_transform, K->LL_GetTransform(b));
		Fvector c;			M.transform_tiny(c, S.center);
		Fvector v;			v.sub(c, from);
		float t				= v.dotproduct(dir);
		clamp				(t, 0.f, dist);
		Fvector q;			q.mad(from, dir, t);
		if (q.distance_to_sqr(c) > S.radius * S.radius)		continue;

		// PickBone stops at the first triangle within its range, which need not be the nearest: ask again
		// with that distance as the range until nothing is closer
		IKinematics::pick_result r;
		for (int i = 0; i < 8 && K->PickBone(m_transform, r, dist, from, dir, b); ++i)
		{
			dist	= r.dist;
			hit		= true;
		}
	}
	return hit;
}

void player_hud::OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd)
{
	if(cmd==0)
	{
		if(m_attached_items[0])
		{
			if(m_attached_items[0]->m_parent_hud_item->GetState()==CHUDState::eIdle)
				m_attached_items[0]->m_parent_hud_item->PlayAnimIdle();
		}
		if(m_attached_items[1])
		{
			if(m_attached_items[1]->m_parent_hud_item->GetState()==CHUDState::eIdle)
				m_attached_items[1]->m_parent_hud_item->PlayAnimIdle();
		}
	}else
	{
		if(m_attached_items[0])
			m_attached_items[0]->m_parent_hud_item->OnMovementChanged(cmd);

		if(m_attached_items[1])
			m_attached_items[1]->m_parent_hud_item->OnMovementChanged(cmd);
	}
}

// ======================================================================================
// GS hud_move hand-offset system (WeaponInertion.pas UpdateWeaponOffset port).
// Each frame the active hud item hands attach (m_measures.m_hands_attach, re-read by
// player_hud::update every frame) is dragged toward "base config attach + per-state offset":
// movement directions, jump/fall/landing/landing2, timed crouch/slow-crouch transitions,
// with a separate reduced hud_aim_move_* family while aiming. Exponential approach is
// integrated at a fixed 8ms step (120Hz) like GS. Lookout/suicide/jitter branches are not
// ported (CS has no lookouts; suicide/jitter are controller features).
// Keys live in the weapon HUD section; all offsets default to zero so weapons without
// them behave as before. NOTE like GS, in 16x9 mode ONLY the _16x9 key is read (no fallback).
#include "Weapon.h"

using namespace ACTOR_DEFS;

namespace
{
	struct SGwrHudMove
	{
		u32			acc;
		u32			to_crouch_t, from_crouch_t, to_slow_t, from_slow_t;
		u32			to_rlook_t, from_rlook_t, to_llook_t, from_llook_t;
		const void*	last_item;
	};
	SGwrHudMove s_hm = {};

	Fvector gwr_read_v3(LPCSTR sect, LPCSTR base, LPCSTR kind, bool w)
	{
		string256 k;
		xr_sprintf(k, "%s%s%s", base, kind, w ? "_16x9" : "");
		if (pSettings->line_exist(sect, k))	return pSettings->r_fvector3(sect, k);
		Fvector z;	z.set(0.f, 0.f, 0.f);	return z;
	}

	void gwr_add_offsets(LPCSTR sect, LPCSTR base, Fvector& pos, Fvector& rot, float koef, bool w)
	{
		Fvector t;
		t = gwr_read_v3(sect, base, "_pos", w);	t.mul(koef);	pos.add(t);
		t = gwr_read_v3(sect, base, "_rot", w);	t.mul(koef);	rot.add(t);
	}

	float gwr_posture_koef(LPCSTR sect, u32 mreal, LPCSTR pfx)	// pfx = "hud_move" / "hud_aim_move"
	{
		// CS movement semantics differ from GS/CoP: CS default WASD walk = !mcAccel, run = mcAccel.
		// GS's actSlow is a SEPARATE careful-walk mode (not normal walking), so mapping !mcAccel to it
		// halved every standing-walk offset (hud_move_slow_factor 0.5) -> "weaker in all directions".
		// Correct mapping: standing walk/run = GS normal (factor 1); the slow factor only applies to the
		// slow-crouch (creep = crouch + !accel). crouch-walk uses crouch_factor.
		bool cr = !!(mreal & mcCrouch);
		bool accel = !!(mreal & mcAccel);
		string128 k;
		if (cr && !accel)	{ xr_sprintf(k, "%s_slow_crouch_factor", pfx);	return READ_IF_EXISTS(pSettings, r_float, sect, k, 1.f); }
		if (cr)				{ xr_sprintf(k, "%s_crouch_factor", pfx);		return READ_IF_EXISTS(pSettings, r_float, sect, k, 1.f); }
		return 1.f;
	}

	// GS GetCurrentTargetOffset_aim: while aiming only the crouch-transition offsets apply (hud_aim_move_*)
	void gwr_target_aim(LPCSTR sect, u32 mreal, Fvector& pos, Fvector& rot, bool w)
	{
		float koef = gwr_posture_koef(sect, mreal, "hud_aim_move");
		if (s_hm.to_crouch_t)	gwr_add_offsets(sect, "hud_aim_move_to_crouch_offset", pos, rot, koef, w);
		if (s_hm.from_crouch_t)	gwr_add_offsets(sect, "hud_aim_move_from_crouch_offset", pos, rot, koef, w);
		if (s_hm.to_slow_t)		gwr_add_offsets(sect, "hud_aim_move_to_slow_crouch_offset", pos, rot, koef, w);
		if (s_hm.from_slow_t)	gwr_add_offsets(sect, "hud_aim_move_from_slow_crouch_offset", pos, rot, koef, w);
		if (s_hm.to_rlook_t)	gwr_add_offsets(sect, "hud_aim_move_to_rlookout_offset", pos, rot, koef, w);
		if (s_hm.from_rlook_t)	gwr_add_offsets(sect, "hud_aim_move_from_rlookout_offset", pos, rot, koef, w);
		if (s_hm.to_llook_t)	gwr_add_offsets(sect, "hud_aim_move_to_llookout_offset", pos, rot, koef, w);
		if (s_hm.from_llook_t)	gwr_add_offsets(sect, "hud_aim_move_from_llookout_offset", pos, rot, koef, w);
	}

	// GS GetCurrentTargetOffset: the full per-state family; any active state resets factor to 1
	void gwr_target(LPCSTR sect, u32 mreal, Fvector& pos, Fvector& rot, float& factor, bool w)
	{
		factor = READ_IF_EXISTS(pSettings, r_float, sect, "hud_move_stabilize_factor", 2.f);
		float koef = gwr_posture_koef(sect, mreal, "hud_move");

		if (s_hm.to_crouch_t)	{ gwr_add_offsets(sect, "hud_move_to_crouch_offset", pos, rot, koef, w);		factor = 1.f; }
		if (s_hm.from_crouch_t)	{ gwr_add_offsets(sect, "hud_move_from_crouch_offset", pos, rot, koef, w);		factor = 1.f; }
		if (s_hm.to_slow_t)		{ gwr_add_offsets(sect, "hud_move_to_slow_crouch_offset", pos, rot, koef, w);	factor = 1.f; }
		if (s_hm.from_slow_t)	{ gwr_add_offsets(sect, "hud_move_from_slow_crouch_offset", pos, rot, koef, w);	factor = 1.f; }
		if (s_hm.to_rlook_t)	{ gwr_add_offsets(sect, "hud_move_to_rlookout_offset", pos, rot, koef, w);		factor = 1.f; }
		if (s_hm.from_rlook_t)	{ gwr_add_offsets(sect, "hud_move_from_rlookout_offset", pos, rot, koef, w);	factor = 1.f; }
		if (s_hm.to_llook_t)	{ gwr_add_offsets(sect, "hud_move_to_llookout_offset", pos, rot, koef, w);		factor = 1.f; }
		if (s_hm.from_llook_t)	{ gwr_add_offsets(sect, "hud_move_from_llookout_offset", pos, rot, koef, w);	factor = 1.f; }

		// held lean offsets carry their own approach-speed factor (GS *_offset_speed_factor)
		bool RL = !!(mreal & mcRLookout), LL = !!(mreal & mcLLookout);
		if (RL && !LL)
		{
			gwr_add_offsets(sect, "hud_move_rlookout_offset", pos, rot, koef, w);
			factor = READ_IF_EXISTS(pSettings, r_float, sect, "hud_move_rlookout_offset_speed_factor", 1.f);
		}
		if (LL && !RL)
		{
			gwr_add_offsets(sect, "hud_move_llookout_offset", pos, rot, koef, w);
			factor = READ_IF_EXISTS(pSettings, r_float, sect, "hud_move_llookout_offset_speed_factor", 1.f);
		}

		bool L = !!(mreal & mcLStrafe), R = !!(mreal & mcRStrafe);
		bool F = !!(mreal & mcFwd), B = !!(mreal & mcBack);
		if (L && !R)	{ gwr_add_offsets(sect, "hud_move_left_offset", pos, rot, koef, w);		factor = 1.f; }
		if (R && !L)	{ gwr_add_offsets(sect, "hud_move_right_offset", pos, rot, koef, w);	factor = 1.f; }
		if (F && !B)	{ gwr_add_offsets(sect, "hud_move_forward_offset", pos, rot, koef, w);	factor = 1.f; }
		if (B && !F)	{ gwr_add_offsets(sect, "hud_move_back_offset", pos, rot, koef, w);		factor = 1.f; }

		bool J = !!(mreal & mcJump), FL = !!(mreal & mcFall), L1 = !!(mreal & mcLanding), L2 = !!(mreal & mcLanding2);
		if (J && !FL && !L1 && !L2)		{ gwr_add_offsets(sect, "hud_move_jump_offset", pos, rot, koef, w);		factor = 1.f; }
		if (FL && !J && !L1 && !L2)		{ gwr_add_offsets(sect, "hud_move_fall_offset", pos, rot, koef, w);		factor = 1.f; }
		if (L1 && !J && !FL && !L2)		{ gwr_add_offsets(sect, "hud_move_landing_offset", pos, rot, koef, w);	factor = 1.f; }
		if (L2 && !J && !FL && !L1)		{ gwr_add_offsets(sect, "hud_move_landing2_offset", pos, rot, koef, w);	factor = 1.f; }
	}
}

void gwr_UpdateHudMove(u32 mreal, u32 mwish, u32 dt)
{
	if (!g_player_hud || !dt)	return;
	// The hud tuner (Shift+Num1/Num2) edits hands_attach directly, and this function eases hands_attach
	// back to the CONFIG hands_position every frame -- so every tuned step crept straight back. Stand
	// aside while it is position/orientation tuning.
	extern u32 hud_adj_mode;
	if (hud_adj_mode == 1 || hud_adj_mode == 2)	return;
	attachable_hud_item* hi		= g_player_hud->attached_item(0);
	attachable_hud_item* det	= g_player_hud->attached_item(1);
	if (!hi)	{ hi = det; det = NULL; }
	if (!hi || !hi->m_parent_hud_item)	return;

	// reset the transition state when the item in hand changes
	if (s_hm.last_item != (const void*)hi)
	{
		s_hm.last_item	= hi;
		s_hm.acc		= 0;
		s_hm.to_crouch_t = s_hm.from_crouch_t = s_hm.to_slow_t = s_hm.from_slow_t = 0;
	}

	LPCSTR sect	= hi->m_sect_name.c_str();
	bool w		= UI()->is_widescreen();

	// crouch / slow-crouch transition triggers: WISHFUL vs REAL bit edges (GS mState_WISHFUL checks)
	bool cr_w = !!(mwish & mcCrouch), cr_r = !!(mreal & mcCrouch);
	bool sl_w = !(mwish & mcAccel),   sl_r = !(mreal & mcAccel);
	if (cr_w && !cr_r)
	{
		s_hm.to_crouch_t	= u32(READ_IF_EXISTS(pSettings, r_float, sect, "to_crouch_time", 0.f) * 1000.f);
		s_hm.from_crouch_t	= 0;
	}
	else if (!cr_w && cr_r)
	{
		s_hm.from_crouch_t	= u32(READ_IF_EXISTS(pSettings, r_float, sect, "from_crouch_time", 0.f) * 1000.f);
		s_hm.to_crouch_t	= 0;
	}
	if (cr_w && sl_w && !sl_r)
	{
		s_hm.to_slow_t		= u32(READ_IF_EXISTS(pSettings, r_float, sect, "to_slow_crouch_time", 0.f) * 1000.f);
		s_hm.from_slow_t	= 0;
	}
	else if (cr_w && !sl_w && sl_r)
	{
		s_hm.from_slow_t	= u32(READ_IF_EXISTS(pSettings, r_float, sect, "from_slow_crouch_time", 0.f) * 1000.f);
		s_hm.to_slow_t		= 0;
	}

	// lean transitions (GS skips them when both leans are somehow REAL at once)
	if (!((mreal & mcRLookout) && (mreal & mcLLookout)))
	{
		bool rl_w = !!(mwish & mcRLookout), rl_r = !!(mreal & mcRLookout);
		bool ll_w = !!(mwish & mcLLookout), ll_r = !!(mreal & mcLLookout);
		if (rl_w && !rl_r)		{ s_hm.to_rlook_t = u32(READ_IF_EXISTS(pSettings, r_float, sect, "to_rlookout_time", 0.f) * 1000.f);   s_hm.from_rlook_t = 0; }
		else if (!rl_w && rl_r)	{ s_hm.from_rlook_t = u32(READ_IF_EXISTS(pSettings, r_float, sect, "from_rlookout_time", 0.f) * 1000.f); s_hm.to_rlook_t = 0; }
		if (ll_w && !ll_r)		{ s_hm.to_llook_t = u32(READ_IF_EXISTS(pSettings, r_float, sect, "to_llookout_time", 0.f) * 1000.f);   s_hm.from_llook_t = 0; }
		else if (!ll_w && ll_r)	{ s_hm.from_llook_t = u32(READ_IF_EXISTS(pSettings, r_float, sect, "from_llookout_time", 0.f) * 1000.f); s_hm.to_llook_t = 0; }
	}

	// base attach = the CONFIG values (the live m_hands_attach is our animated state)
	LPCSTR pk = w ? "hands_position_16x9" : "hands_position";
	LPCSTR rk = w ? "hands_orientation_16x9" : "hands_orientation";
	if (!pSettings->line_exist(sect, pk) || !pSettings->line_exist(sect, rk))	return;
	Fvector base_pos = pSettings->r_fvector3(sect, pk);
	Fvector base_rot = pSettings->r_fvector3(sect, rk);

	Fvector tpos, trot;	tpos.set(0.f, 0.f, 0.f);	trot.set(0.f, 0.f, 0.f);
	float factor = 1.f;

	CHudItem* hitm	= hi->m_parent_hud_item;
	bool hiding		= (hitm->GetState() == CHUDState::eHiding) ||
					  (det && det->m_parent_hud_item && det->m_parent_hud_item->GetState() == CHUDState::eHiding);
	CWeapon* wpn	= smart_cast<CWeapon*>(hitm);
	// threshold, not >0: a zoom rotation factor stuck at a tiny residue after unzoom would otherwise
	// keep us in the aim branch forever -- where the walk/strafe offsets never apply
	bool aiming		= wpn && (wpn->IsZoomed() || wpn->GetZoomRotationFactor() > 0.01f);

	if (hiding)
		factor = READ_IF_EXISTS(pSettings, r_float, sect, "hud_move_weaponhide_factor", 1.f);
	else if (aiming)
	{
		gwr_target_aim(sect, mreal, tpos, trot, w);
		factor = READ_IF_EXISTS(pSettings, r_float, sect, "hud_move_unzoom_factor", 1.f);
	}
	else
		gwr_target(sect, mreal, tpos, trot, factor, w);

	// GS AddSuicideOffset (WeaponInertion.pas): a controller-suicide weapon with NO suicide animation
	// (RPG-7, RG-6, a launcher in GL mode) is aimed at the head by this offset alone. `no_other_hud_
	// moving_while_suicide` throws the walk/lean offsets away first, so only the suicide pose remains.
	CActor* c_act = smart_cast<CActor*>(Level().CurrentControlEntity());
	// scene running -> travel at the suicide pace (GS :635); seen by a controller -> actually aim at
	// the head (GS :623). Splitting the two is what makes "hide from it and the launcher comes back
	// down" work without a snap.
	const bool suicide_scene = c_act && c_act->SuicideHudOffsetActive() &&
							   !READ_IF_EXISTS(pSettings, r_bool, sect, "prohibit_suicide", FALSE);
	const bool suicide_hud   = suicide_scene && c_act->SuicideHudAimActive();
	if (suicide_hud)
	{
		if (READ_IF_EXISTS(pSettings, r_bool, sect, "no_other_hud_moving_while_suicide", FALSE))
			{ tpos.set(0.f, 0.f, 0.f);	trot.set(0.f, 0.f, 0.f); }
		LPCSTR spk = w ? "hud_move_suicide_offset_pos_16x9" : "hud_move_suicide_offset_pos";
		LPCSTR srk = w ? "hud_move_suicide_offset_rot_16x9" : "hud_move_suicide_offset_rot";
		// hands_attach_rot is kept in DEGREES here (attachable_hud_item::update multiplies by PI/180 at
		// use), so the offset goes in raw, exactly like every other hud_move offset -- converting it to
		// radians shrank GS's 130 degrees to 2 and left only the position part visible.
		if (pSettings->line_exist(sect, spk))	tpos.add(pSettings->r_fvector3(sect, spk));
		if (pSettings->line_exist(sect, srk))	trot.add(pSettings->r_fvector3(sect, srk));
	}

	tpos.add(base_pos);
	trot.add(base_rot);

	float sp_rot = READ_IF_EXISTS(pSettings, r_float, sect, "hud_move_speed_rot", 0.4f) * factor / 100.f;
	float sp_pos = READ_IF_EXISTS(pSettings, r_float, sect, "hud_move_speed_pos", 0.1f) * factor / 100.f;
	// GS uses its own speeds for the suicide move, and they are a CONSTANT step per tick (v_setlength),
	// not the usual proportional easing -- the weapon travels to the head at a steady pace.
	const float su_rot = READ_IF_EXISTS(pSettings, r_float, sect, "suicide_speed_rot", 0.0901f);
	const float su_pos = READ_IF_EXISTS(pSettings, r_float, sect, "suicide_speed_pos", 0.00205f);

	s_hm.acc += dt;
	if (s_hm.acc > 200)	s_hm.acc = 200;	// pause/load safety
	Fvector cur_pos = hi->hands_attach_pos();
	Fvector cur_rot = hi->hands_attach_rot();
	// The slow intoxication tremor (below) is a pure offset on top of the eased pose: take last frame's
	// off first, so the easing works on the real pose and neither eats the tremor nor lets it pile up.
	static struct
	{
		Fvector	pos, rot;				// applied last frame
		Fvector	from_pos, to_pos;		// the current glide: from one random point...
		Fvector	from_rot, to_rot;		// ...to the next
		u32		start;					// when that glide began (Device.dwTimeGlobal)
	} s_tremor = { {0,0,0}, {0,0,0}, {0,0,0}, {0,0,0}, {0,0,0}, {0,0,0}, 0 };
	cur_pos.sub(s_tremor.pos);
	cur_rot.sub(s_tremor.rot);
	s_tremor.pos.set(0.f, 0.f, 0.f);
	s_tremor.rot.set(0.f, 0.f, 0.f);
	while (s_hm.acc > 8)
	{
		Fvector d;
		if (suicide_scene)			// pace follows the SCENE, not the line of sight
		{
			d.sub(tpos, cur_pos);	if (d.magnitude() > su_pos) d.set_length(su_pos);	cur_pos.add(d);
			d.sub(trot, cur_rot);	if (d.magnitude() > su_rot) d.set_length(su_rot);	cur_rot.add(d);
		}
		else
		{
			d.sub(tpos, cur_pos);	if (d.magnitude() > 0.0001f) d.mul(sp_pos);	cur_pos.add(d);
			d.sub(trot, cur_rot);	if (d.magnitude() > 0.0001f) d.mul(sp_rot);	cur_rot.add(d);
		}
		s_hm.acc -= 8;
	}
	// GS hands jitter (SetHandsJitterTime): while the shock timer runs, the hands shake -- a
	// per-frame random offset on top of everything else. Amplitudes come from the weapon hud
	// (jitter_pos_amplitude / jitter_rot_amplitude), falling back to [gunslinger_base]'s
	// base_jitter_*. Used after a controller lets go and while a psi block holds it off.
	// The medicine intoxication shakes them too, much weaker (INTOX_HANDS_JITTER of the controller's amplitude
	// at full strength, riding its eased strength, Actor.cpp g_intox_fx_level) and SLOWER: not a new random kick
	// every frame but a glide from one random point to the next every INTOX_TREMOR_PERIOD, smoothstepped.
	// While the controller's shake runs, that one takes over.
	{
		static const float	INTOX_HANDS_JITTER	= 0.2f;
		static const u32	INTOX_TREMOR_PERIOD	= 100;	// ms per glide (was 200)
		extern float g_intox_fx_level;
		CActor* act = smart_cast<CActor*>(Level().CurrentControlEntity());
		const float k_intox = INTOX_HANDS_JITTER * g_intox_fx_level;
		if (act && !act->HandsJitterActive() && k_intox > 0.f)
		{
			const float ap = READ_IF_EXISTS(pSettings, r_float, sect, "jitter_pos_amplitude",
					READ_IF_EXISTS(pSettings, r_float, "gunslinger_base", "base_jitter_pos_amplitude", 0.001f)) * k_intox;
			const float ar = READ_IF_EXISTS(pSettings, r_float, sect, "jitter_rot_amplitude",
					READ_IF_EXISTS(pSettings, r_float, "gunslinger_base", "base_jitter_rot_amplitude", 0.1f)) * k_intox;
			const u32 now = Device.dwTimeGlobal;
			if (now - s_tremor.start >= INTOX_TREMOR_PERIOD || now < s_tremor.start)
			{
				// next glide: start where the last one ended (a unit point, scaled by the amplitude below)
				s_tremor.from_pos	= s_tremor.to_pos;
				s_tremor.from_rot	= s_tremor.to_rot;
				s_tremor.to_pos.set(::Random.randF(-1.f, 1.f), ::Random.randF(-1.f, 1.f), ::Random.randF(-1.f, 1.f));
				s_tremor.to_rot.set(::Random.randF(-1.f, 1.f), ::Random.randF(-1.f, 1.f), ::Random.randF(-1.f, 1.f));
				s_tremor.start		= now;
			}
			float t = float(now - s_tremor.start) / float(INTOX_TREMOR_PERIOD);
			clamp(t, 0.f, 1.f);
			t = t * t * (3.f - 2.f * t);	// smoothstep: no kink where two glides meet
			Fvector up, ur;
			up.lerp(s_tremor.from_pos, s_tremor.to_pos, t);
			ur.lerp(s_tremor.from_rot, s_tremor.to_rot, t);
			s_tremor.pos.set(up.x * ap, up.y * ap, up.z * ap);
			s_tremor.rot.set(ur.x * ar, ur.y * ar, ur.z * ar);	// degrees, like the offsets above
			cur_pos.add(s_tremor.pos);
			cur_rot.add(s_tremor.rot);
		}
		if (act && act->HandsJitterActive())
		{
			// GS GetHandJitterScale: full while the controller holds you, then fading over jitter_stop_time
			const float stop_ms = READ_IF_EXISTS(pSettings, r_float, sect, "jitter_stop_time", 3.f) * 1000.f;
			const float k  = act->HandsJitterScale(stop_ms);
			const float ap = READ_IF_EXISTS(pSettings, r_float, sect, "jitter_pos_amplitude",
					READ_IF_EXISTS(pSettings, r_float, "gunslinger_base", "base_jitter_pos_amplitude", 0.001f)) * k;
			const float ar = READ_IF_EXISTS(pSettings, r_float, sect, "jitter_rot_amplitude",
					READ_IF_EXISTS(pSettings, r_float, "gunslinger_base", "base_jitter_rot_amplitude", 0.1f)) * k;
			// same unit rule as the offsets above: this vector is degrees, add the amplitude raw
			cur_pos.x += ::Random.randF(-ap, ap);	cur_pos.y += ::Random.randF(-ap, ap);	cur_pos.z += ::Random.randF(-ap, ap);
			cur_rot.x += ::Random.randF(-ar, ar);
			cur_rot.y += ::Random.randF(-ar, ar);
			cur_rot.z += ::Random.randF(-ar, ar);
		}
	}

	hi->hands_attach_pos().set(cur_pos);
	hi->hands_attach_rot().set(cur_rot);

	// GS: the shot goes off when the hands have ARRIVED at the suicide pose -- what is left of the
	// distance has to fit inside twice the jitter amplitude, i.e. the hands are only shaking now.
	if (suicide_hud)
	{
		const float ap = READ_IF_EXISTS(pSettings, r_float, sect, "jitter_pos_amplitude",
				READ_IF_EXISTS(pSettings, r_float, "gunslinger_base", "base_jitter_pos_amplitude", 0.002f));
		const float ar = READ_IF_EXISTS(pSettings, r_float, sect, "jitter_rot_amplitude",
				READ_IF_EXISTS(pSettings, r_float, "gunslinger_base", "base_jitter_rot_amplitude", 0.09f));
		Fvector dp, dr;
		dp.sub(cur_pos, tpos);
		dr.sub(cur_rot, trot);
		if (dp.magnitude() < ap * 2.f && dr.magnitude() < ar * 2.f)
			c_act->SuicideHudOffsetArrived();
	}

	if (s_hm.to_crouch_t > dt)		s_hm.to_crouch_t -= dt;		else s_hm.to_crouch_t = 0;
	if (s_hm.from_crouch_t > dt)	s_hm.from_crouch_t -= dt;	else s_hm.from_crouch_t = 0;
	if (s_hm.to_slow_t > dt)		s_hm.to_slow_t -= dt;		else s_hm.to_slow_t = 0;
	if (s_hm.from_slow_t > dt)		s_hm.from_slow_t -= dt;		else s_hm.from_slow_t = 0;
	if (s_hm.to_rlook_t > dt)		s_hm.to_rlook_t -= dt;		else s_hm.to_rlook_t = 0;
	if (s_hm.from_rlook_t > dt)		s_hm.from_rlook_t -= dt;	else s_hm.from_rlook_t = 0;
	if (s_hm.to_llook_t > dt)		s_hm.to_llook_t -= dt;		else s_hm.to_llook_t = 0;
	if (s_hm.from_llook_t > dt)		s_hm.from_llook_t -= dt;	else s_hm.from_llook_t = 0;
}

// The left arm's root bones: the bones of the "left_hand" part (the one the detector animations play on)
// whose parent is not in that part. A callback on them carries the whole arm, the detector included --
// children are built from their parent's matrix after the callback (CKinematics::CLBone).
void player_hud::setup_left_hold()
{
	m_left_roots.clear		();
	m_left_hold_on			= false;
	if (!m_model)			return;
	IKinematics*	K		= m_model->dcast_PKinematics();
	const u16		pid		= m_model->partitions().part_id("left_hand");
	if (pid == u16(-1))		return;
	const xr_vector<u32>&	bones	= m_model->partitions().part(pid).bones;
	for (u32 i = 0; i < bones.size(); ++i)
	{
		const u16	id		= u16(bones[i]);
		const u16	parent	= K->LL_GetData(id).GetParentID();
		if (parent != BI_NONE && std::find(bones.begin(), bones.end(), u32(parent)) != bones.end())
			continue;
		m_left_roots.push_back	(id);
		K->LL_GetBoneInstance(id).set_callback(bctCustom, left_hold_callback, this);
	}
}

void player_hud::left_hold_callback(CBoneInstance* B)
{
	player_hud*	H	= static_cast<player_hud*>(B->callback_param());
	if (H && H->m_left_hold_on)
		B->mTransform.mulA_43	(H->m_left_hold);
}
