#include	"stdafx.h"
#pragma		hdrstop

#include	"xrRender_console.h"

u32			ps_Preset				=	2	;
xr_token							qpreset_token							[ ]={
	{ "Minimum",					0											},
	{ "Low",						1											},
	{ "Default",					2											},
	{ "High",						3											},
	{ "Extreme",					4											},
	{ 0,							0											}
};

u32			ps_r_sun_shafts				=	0;
xr_token							qsun_shafts_token							[ ]={
	{ "st_opt_off",					0												},
	{ "st_opt_low",					1												},
	{ "st_opt_medium",				2												},
	{ "st_opt_high",				3												},
	{ 0,							0												}
};

u32			ps_r_ssao				=	0;
xr_token							qssao_token									[ ]={
	{ "st_opt_off",					0												},
	{ "st_opt_low",					1												},
	{ "st_opt_medium",				2												},
	{ "st_opt_high",				3												},
	{ 0,							0												}
};

u32			ps_r_sun_quality		=	0;			//	=	0;
xr_token							qsun_quality_token							[ ]={
	{ "st_opt_low",					0												},
	{ "st_opt_medium",				1												},
	{ "st_opt_high",				2												},
#ifdef	USE_DX10
	{ "st_opt_ultra",				3												},
#endif	//	USE_DX10
	{ 0,							0												}
};

// Sizes are the token VALUES, so o.smapsize can take them straight. The names are plain numbers on
// purpose: they read the same in every language and need no string table entry.
u32			ps_r_smapsize			=	2048;
xr_token							qsmapsize_token								[ ]={
	{ "1536",						1536											},
	{ "2048",						2048											},
	{ "2560",						2560											},
	{ "3072",						3072											},
	{ "4096",						4096											},
	{ 0,							0												}
};

float		ps_r_sun_cascade_scale	=	1.0f;

u32			ps_r3_msaa				=	0;			//	=	0;
xr_token							qmsaa_token							[ ]={
	{ "st_opt_off",					0												},
	{ "2x",							1												},
	{ "4x",							2												},
	{ "8x",							3												},
	{ 0,							0												}
};


u32			ps_r3_msaa_atest		=	0;			//	=	0;
xr_token							qmsaa__atest_token					[ ]={
	{ "st_opt_off",					0												},
	{ "st_opt_atest_msaa_dx10_0",	1												},
	// Not offered, and this is deliberate. Upstream commented it out in 426483b2 without saying
	// why; the why is that the native per-sample test reads MIPPED alpha, so anything the mip had
	// blurred failed the reference at every sample at once and vanished outright -- lamp grates
	// went see-through. deffer_base_aref_flat/bump.ps, lod.ps and deffer_particle.ps now OR that
	// mask with the ATOC coverage, which does cure the vanishing (foliage comes out denser than
	// on the ATOC mode, not thinner). What it does NOT cure is a dark fringe around the canopy:
	// the obvious suspect was the colour always being taken from tap 0 while any tap may grant
	// the coverage, but sourcing the colour from the tap that granted it changed nothing on
	// screen, so the darkening comes from somewhere else and is still unexplained. ATOC stays
	// the only mode on offer. Uncomment to get this one back -- the value is unreachable any
	// other way, CCC_Token only accepts names present in this table.
//	{ "st_opt_atest_msaa_dx10_1",	2												},
	{ 0,							0												}
};

u32			ps_r3_minmax_sm			=	0;			//	=	0;
xr_token							qminmax_sm_token					[ ]={
	{ "off",						0												},
	{ "on",							1												},
	{ "auto",						2												},
	{ "autodetect",					3												},
	{ 0,							0												}
};

u32 ps_r2_aa_type = 0;
xr_token aa_type_token[] = {
	{ "off", 0 },
	{ "fxaa", 1 },
	{ "smaa", 2 },
	{ 0, 0 }
};

// Common
extern int			psSkeletonUpdate;
extern float		r__dtex_range;

//int		ps_r__Supersample			= 1		;
int			ps_r__LightSleepFrames		= 10	;

float		ps_r__Detail_l_ambient		= 0.9f	;
float		ps_r__Detail_l_aniso		= 0.25f	;
float		ps_r__Detail_density		= 0.3f	;
int			ps_r2_sun_details_radius	= 40	;	// metres; grass casts sun shadows only this close (r2_sun_details)
int			ps_r__Detail_radius			= 48	;	// metres; the engine's own long-standing distance -- raise it in the options if you want more
float		ps_r__Detail_rainbow_hemi	= 0.75f	;

float		ps_r__Tree_SBC				= 1.5f	;	// scale bias correct

float		ps_r__WallmarkTTL			= 300.f	;
float		ps_r__WallmarkSHIFT			= 0.0001f;
float		ps_r__WallmarkSHIFT_V		= 0.0001f;

float		ps_r__GLOD_ssa_start		= 256.f	;
float		ps_r__GLOD_ssa_end			=  64.f	;
float		ps_r__LOD					=  1.f	;
//. float		ps_r__LOD_Power				=  1.5f	;
float		ps_r__ssaDISCARD			=  3.5f	;					//RO
float		ps_r__ssaDONTSORT			=  32.f	;					//RO
float		ps_r__ssaHZBvsTEX			=  96.f	;					//RO

int			ps_r__tf_Anisotropic		= 4		;
int			ps_r__frame_lum_log			= 0		;	// log the frame luminance read back (r3, every 5 s): collimator_mark_auto_illum tuning

// Upload a texture only when something actually draws with it. ON by default: hidden addon bones,
// weapons sitting in NPC inventories and LOD-only parts otherwise cost their full surface, which is
// what pushed the 32-bit process past the largest block D3D could still hand out on Army Warehouses.
// 0 = stock (everything a loaded model references is uploaded immediately, drawn or not).
int			ps_r__texture_lazy			= 1		;

// R1
float		ps_r1_ssaLOD_A				= 64.f	;
float		ps_r1_ssaLOD_B				= 48.f	;
float ps_r__tf_Mipbias = 0.0f;
Flags32		ps_r1_flags					= { R1FLAG_DLIGHTS | R1FLAG_TERRAIN_MASK };		// r1-only
float		ps_r1_lmodel_lerp			= 0.1f	;
float		ps_r1_dlights_clip			= 30.f	;
float		ps_r1_pps_u					= 0.f	;
float		ps_r1_pps_v					= 0.f	;

// R1-specific
int			ps_r1_GlowsPerFrame			= 16	;					// r1-only
float		ps_r1_fog_luminance			= 1.1f	;					// r1-only
int ps_r1_use_terrain_mask = 0;

// R2
float		ps_r2_ssaLOD_A				= 48.f	;
float		ps_r2_ssaLOD_B				= 32.f	;
// R3: the range of the cubemap the hud's glass mirrors (CRender::render_lens_cube), metres; 0 = no cubemap
float		ps_r3_lens_cube_far			= 50.f	;
#ifdef USE_DX10
float ps_r3_ggx_env = 1.f;
float ps_r3_ggx_env_gain = 1.f;
#endif

// R2-specific
Flags32		ps_r2_ls_flags				= { R2FLAG_SUN 
	| R2FLAG_SUN_FOCUS
	| R2FLAG_SUN_TSM
	//| R2FLAG_SUN_IGNORE_PORTALS
	| R2FLAG_EXP_DONT_TEST_UNSHADOWED 
	| R2FLAG_USE_NVSTENCIL | R2FLAG_EXP_SPLIT_SCENE 
	| R2FLAG_EXP_MT_CALC | R3FLAG_DYN_WET_SURF
	| R3FLAG_VOLUMETRIC_SMOKE
	//| R3FLAG_MSAA 
	//| R3FLAG_MSAA_OPT
	| R3FLAG_GBUFFER_OPT
	};	// r2-only

Flags32		ps_r2_ls_flags_ext			= {
		/*R2FLAGEXT_SSAO_OPT_DATA |*/ R2FLAGEXT_SSAO_HALF_DATA
	};

// RFLAG_ACTOR_SHADOW is ON by default (was opt-in; turned on 2026-08-09 to match the played setup):
// the first-person actor is invisible in the normal
// pass, so the SMAP pass renders it explicitly (r__dsgraph_render.cpp) to get a self shadow. Toggle:
// the "actor shadow" checkbox in the advanced video options, or `r__actor_shadow` in the console.
Flags32 ps_r__common_flags = { R2FLAG_USE_BUMP | RFLAG_ACTOR_SHADOW | RFLAG_LENS_CUBE | RFLAG_GGX };

// HUD contact shadows. Lengths are metres of TRUE geometry, not of the HUD-FOV picture: the models
// really are a few dm across, so 0.35 already reaches across the whole weapon.
float		ps_r2_hud_shadow			= 0.7f;
float		ps_r2_hud_shadow_len		= 0.35f;
float		ps_r2_hud_shadow_thickness	= 0.08f;
float		ps_r2_hud_shadow_maxz		= 2.0f;
// how fast counted hits saturate into full shadow -- AXR calls the same knob ray hardness
float		ps_r2_hud_shadow_hardness	= 4.0f;
// Same term for point/spot lights, run once per light right after it accumulates. Separate strength
// because the multiply hits everything already in the accumulator, not only that light -- see
// phase_hud_shadow(). 0 = sun only, which is what this started as.
float		ps_r2_hud_shadow_lights		= 1.0f;
int			ps_r2_hud_shadow_debug		= 0;	// log every per-light hud shadow pass that actually runs

float		ps_r2_df_parallax_h			= 0.02f;
float		ps_r2_df_parallax_range		= 75.f;
float		ps_r2_tonemap_middlegray	= 0.25f;			// r2-only
float		ps_r2_tonemap_adaptation	= 5.f;				// r2-only
float		ps_r2_tonemap_low_lum		= 0.001f;			// r2-only
float		ps_r2_tonemap_amount		= 0.5f;				// r2-only
float		ps_r2_ls_bloom_kernel_g		= 3.3f;				// r2-only
float		ps_r2_ls_bloom_kernel_b		= .7f;				// r2-only
float		ps_r2_ls_bloom_speed		= 10.f;				// r2-only
float		ps_r2_ls_bloom_kernel_scale	= 1.0f;				// r2-only	// gauss
float		ps_r2_ls_dsm_kernel			= .7f;				// r2-only
float		ps_r2_ls_psm_kernel			= .7f;				// r2-only
float		ps_r2_ls_ssm_kernel			= .7f;				// r2-only
float		ps_r2_ls_bloom_threshold	= .3f;				// r2-only
Fvector		ps_r2_aa_barier				= { .8f, .1f, 0};	// r2-only
Fvector		ps_r2_aa_weight				= { .25f,.25f,0};	// r2-only
float		ps_r2_aa_kernel				= .5f;				// r2-only
float		ps_r2_mblur					= .5f;				// .5f
int			ps_r2_GI_depth				= 1;				// 1..5
int			ps_r2_GI_photons			= 16;				// 8..64
float		ps_r2_GI_clip				= EPS_L;			// EPS
float		ps_r2_GI_refl				= .9f;				// .9f
float		ps_r2_ls_depth_scale		= 1.00001f;			// 1.00001f
float		ps_r2_ls_depth_bias			= -0.0001f;			// -0.0001f
float		ps_r2_ls_squality			= 1.0f;				// 1.00f
float		ps_r2_sun_tsm_projection	= 0.6f;				// 0.6f
float		ps_r2_sun_tsm_bias			= -0.3f;			// -0.3f
float		ps_r2_sun_near				= 16.f;				// 12.0f

extern float OLES_SUN_LIMIT_27_01_07;	//	actually sun_far

float		ps_r2_sun_near_border		= 1.0f;			// 1.0f
float		ps_r2_sun_depth_far_scale	= 1.0f;			// 1.0f
float		ps_r2_sun_depth_far_bias	= 0.0f;			// 0.0f
float		ps_r2_sun_depth_near_scale	= 1.0f;			// 1.0f
float		ps_r2_sun_depth_near_bias	= 0.0f;			// 0.0f
float		ps_r2_sun_lumscale			= 1.0f;				// 1.0f
float		ps_r2_sun_lumscale_hemi		= 1.0f;				// 1.0f
float		ps_r2_sun_lumscale_amb		= 1.0f;
float		ps_r2_gmaterial				= 0.f;				// 
float		ps_r2_zfill					= 0.1f;				// .1f

float		ps_r2_dhemi_sky_scale		= 0.08f;				// 1.5f
float		ps_r2_dhemi_light_scale     = 0.2f	;
float		ps_r2_dhemi_light_flow      = 0.1f	;
int			ps_r2_dhemi_count			= 5;				// 5
int			ps_r2_wait_sleep			= 0;

float		ps_r2_lt_smooth				= 1.f;				// 1.f
float		ps_r2_slight_fade			= 1.f;				// 1.f

//	x - min (0), y - focus (1.4), z - max (100)
Fvector3	ps_r2_dof					= Fvector3().set(-1.4f, 0.0f, 250.f);
float		ps_r2_dof_sky				= 30;				//	distance to sky
float		ps_r2_dof_kernel_size		= 7.0f;						//	7.0f

float		ps_r3_dyn_wet_surf_near		= 10.f;				// 10.0f
float		ps_r3_dyn_wet_surf_far		= 30.f;				// 30.0f
int			ps_r3_dyn_wet_surf_sm_res	= 256;				// 256
float		ps_r3_dyn_wet_surf_bias		= 0.03f;			// depth bias of the rain map, IN METRES:
															// how far under a roof a surface may sit
															// and still count as rained on
float		ps_r3_dyn_wet_surf_hud		= 0.7f;				// how much of the wetness lands on the
															// first-person models (0 = the old dry gun)
float		ps_r3_dyn_wet_surf_hud_tile	= 6.0f;				// ...and how tight the drop pattern tiles
															// on them (they are ~1/3 m across)
float		ps_r__rain_lights			= 1.0f;				// how strongly the dynamic lights light up
															// the rain drops and splashes (0 = off)
float		ps_r__rain_ambient			= 0.5f;				// how far the rain follows the weather's
															// ambient+hemi+sun (0 = rain_color as is)
float		ps_r__rain_distort			= 0.75f;			// refraction through the rain streaks, R3
															// (0 = off)


//- Mad Max
float		ps_r2_gloss_factor			= 3.0f;
//- Mad Max
#ifndef _EDITOR
#include	"../../xrEngine/xr_ioconsole.h"
#include	"../../xrEngine/xr_ioc_cmd.h"

// One choice out of four for the menu, over the two variables that actually store it: ps_r2_aa_type
// (the screen filters) and ps_r3_msaa (the sample count). Reading syncs from them, writing sets
// both, so r2_type_aa and r3_msaa keep working from the console and from an existing user.ltx.
// The token names double as string ids -- that is how the combo shows translated text (renderer_r2
// does the same).
// aam_unset: no r_aa_mode line has been seen yet, so the mode is whatever the two legacy variables
// already say. That keeps an existing user.ltx (r3_msaa 4x and nothing else) working as before.
enum { aam_off = 0, aam_fxaa = 1, aam_smaa = 2, aam_msaa = 3, aam_unset = 4 };
u32 ps_r_aa_mode = aam_unset;

u32	aa_mode_effective()
{
	if (aam_unset != ps_r_aa_mode)	return ps_r_aa_mode;
	if (ps_r3_msaa)					return aam_msaa;
	if (1 == ps_r2_aa_type)			return aam_fxaa;
	if (2 == ps_r2_aa_type)			return aam_smaa;
	return aam_off;
}

// The renderers ask this, not ps_r3_msaa: that one now only carries the QUALITY, and keeps carrying
// it while another mode is selected, so the samples list never loses its selected item.
BOOL aa_msaa_enabled()
{
	return (aam_msaa == aa_mode_effective()) && (0 != ps_r3_msaa);
}
xr_token							aa_mode_token						[ ]={
	{ "ui_mm_aa_off",				aam_off											},
	{ "ui_mm_aa_fxaa",				aam_fxaa										},
	{ "ui_mm_aa_smaa",				aam_smaa										},
	{ "ui_mm_aa_msaa",				aam_msaa										},
	{ 0,							0												}
};

class CCC_AAMode : public CCC_Token
{
	typedef CCC_Token inherited;
	void	resolve()	{ ps_r_aa_mode = aa_mode_effective(); }
public:
					CCC_AAMode(LPCSTR N) : inherited(N, &ps_r_aa_mode, aa_mode_token) {}

	virtual void	Execute(LPCSTR args)
	{
		inherited::Execute(args);
		// Only the screen filter is switched here. ps_r3_msaa is left alone on purpose -- it is the
		// quality, not an on/off, and clearing it would pull the samples list off its selected item.
		switch (ps_r_aa_mode)
		{
		case aam_fxaa:	ps_r2_aa_type = 1;	break;
		case aam_smaa:	ps_r2_aa_type = 2;	break;
			// a quality has to exist for MSAA to mean anything: 4x if the list was never touched
		case aam_msaa:	ps_r2_aa_type = 0; if (!ps_r3_msaa) ps_r3_msaa = 2;	break;
		default:		ps_r2_aa_type = 0;	break;
		}
	}
	virtual void	Status(TStatus& S)	{ resolve(); inherited::Status(S); }
	virtual void	Save(IWriter* F)	{ resolve(); inherited::Save(F); }
};

// Which SSAO algorithm, as ONE choice for the menu over the two mask bits that store it. r3.cpp
// already resolves the pair with HDAO winning, so the bits are exclusive there; this stops them
// from being set independently in the first place. ssaom_unset behaves like aam_unset above: until
// an r_ssao_mode line is seen, the mode is read back out of the flags an existing user.ltx carries.
// R2 has no HDAO at all (no o.ssao_hdao field), which the menu handles by dropping that entry.
enum { ssaom_classic = 0, ssaom_hbao = 1, ssaom_hdao = 2, ssaom_unset = 3 };
u32 ps_r_ssao_mode = ssaom_unset;

u32	ssao_mode_effective()
{
	if (ssaom_unset != ps_r_ssao_mode)					return ps_r_ssao_mode;
	if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HDAO))	return ssaom_hdao;
	if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSAO_HBAO))	return ssaom_hbao;
	return ssaom_classic;
}

xr_token							ssao_mode_token						[ ]={
	{ "ui_mm_ssao_classic",			ssaom_classic									},
	{ "ui_mm_ssao_hbao",			ssaom_hbao										},
	{ "ui_mm_ssao_hdao",			ssaom_hdao										},
	{ 0,							0												}
};

class CCC_SSAOMode : public CCC_Token
{
	typedef CCC_Token inherited;
	void	resolve()	{ ps_r_ssao_mode = ssao_mode_effective(); }
public:
					CCC_SSAOMode(LPCSTR N) : inherited(N, &ps_r_ssao_mode, ssao_mode_token) {}

	virtual void	Execute(LPCSTR args)
	{
		inherited::Execute(args);
		ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HBAO, ssaom_hbao == ps_r_ssao_mode);
		ps_r2_ls_flags_ext.set(R2FLAGEXT_SSAO_HDAO, ssaom_hdao == ps_r_ssao_mode);
	}
	virtual void	Status(TStatus& S)	{ resolve(); inherited::Status(S); }
	virtual void	Save(IWriter* F)	{ resolve(); inherited::Save(F); }
};

#ifdef	USE_DX10
#include "../xrRenderDX10/StateManager/dx10SamplerStateCache.h"
#endif	//	USE_DX10

//-----------------------------------------------------------------------
class CCC_tf_Aniso		: public CCC_Integer
{
public:
	void	apply	()	{
		if (0==HW.pDevice)	return	;
		int	val = *value;	clamp(val,1,16);
#ifdef	USE_DX10
		SSManager.SetMaxAnisotropy(val);
#else	//	USE_DX10
		for (u32 i=0; i<HW.Caps.raster.dwStages; i++)
			CHK_DX(HW.pDevice->SetSamplerState( i, D3DSAMP_MAXANISOTROPY, val	));
#endif	//	USE_DX10
	}
	CCC_tf_Aniso(LPCSTR N, int*	v) : CCC_Integer(N, v, 1, 16)		{ };
	virtual void Execute	(LPCSTR args)
	{
		CCC_Integer::Execute	(args);
		apply					();
	}
	virtual void	Status	(TStatus& S)
	{	
		CCC_Integer::Status		(S);
		apply					();
	}
};

class CCC_tf_MipBias : public CCC_Float {
public:
	CCC_tf_MipBias(LPCSTR N, float* v) : CCC_Float(N, v, -3.0f, 3.0f) {};
	void apply() {
		if (0 == HW.pDevice) {
			return;
		}
		float val = *value;
		clamp(val, -3.0f, 3.0f);
#ifdef USE_DX10
		SSManager.SetMipLodBias(val);
#else //USE_DX10
		for (u32 i = 0; i < HW.Caps.raster.dwStages; i++) {
			CHK_DX(HW.pDevice->SetSamplerState(i, D3DSAMP_MIPMAPLODBIAS, val));
		}
#endif
	}

	virtual void Execute(LPCSTR args) {
		CCC_Float::Execute(args);
		apply();
	}

	virtual void Status(TStatus& S) {
		CCC_Float::Status(S);
		apply();
	}
};

class CCC_R2GM		: public CCC_Float
{
public:
	CCC_R2GM(LPCSTR N, float*	v) : CCC_Float(N, v, 0.f, 4.f) { *v = 0; };
	virtual void	Execute	(LPCSTR args)
	{
		if (0==xr_strcmp(args,"on"))	{
			ps_r2_ls_flags.set	(R2FLAG_GLOBALMATERIAL,TRUE);
		} else if (0==xr_strcmp(args,"off"))	{
			ps_r2_ls_flags.set	(R2FLAG_GLOBALMATERIAL,FALSE);
		} else {
			CCC_Float::Execute	(args);
			if (ps_r2_ls_flags.test(R2FLAG_GLOBALMATERIAL))	{
				static LPCSTR	name[4]	=	{ "oren", "blin", "phong", "metal" };
				float	mid		= *value	;
				int		m0		= iFloor(mid)	% 4;
				int		m1		= (m0+1)		% 4;
				float	frc		= mid - float(iFloor(mid));
				Msg		("* material set to [%s]-[%s], with lerp of [%f]",name[m0],name[m1],frc);
			}
		}
	}
};
class CCC_Screenshot : public IConsole_Command
{
public:
	CCC_Screenshot(LPCSTR N) : IConsole_Command(N)  { };
	virtual void Execute(LPCSTR args) {
		if (g_dedicated_server)
			return;

		string_path	name;	name[0]=0;
		sscanf		(args,"%s",	name);
		LPCSTR		image	= xr_strlen(name)?name:0;
		::Render->Screenshot(IRender_interface::SM_NORMAL,image);
	}
};

class CCC_RestoreQuadIBData : public IConsole_Command
{
public:
	CCC_RestoreQuadIBData(LPCSTR N) : IConsole_Command(N)  { };
	virtual void Execute(LPCSTR args) {
		RCache.RestoreQuadIBData();
	}
};

class CCC_ModelPoolStat : public IConsole_Command
{
public:
	CCC_ModelPoolStat(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = TRUE; };
	virtual void Execute(LPCSTR args) {
		RImplementation.Models->dump();
	}
};
//-----------------------------------------------------------------------
// Model pool trimming. The pool never gives anything back on its own: ClearPool only runs on
// level change, so every NPC outfit and every weapon you have met stays resident (with its
// textures) for as long as you are on the map. On Army Warehouses that is what pushes the
// 32-bit process past the largest contiguous block D3D can still hand out.
extern int	g_models_trim_period;
extern BOOL	g_models_trim_request;

class CCC_ModelsTrim : public IConsole_Command
{
public:
	CCC_ModelsTrim(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = TRUE; };
	virtual void Execute(LPCSTR args)
	{
		// Deferred to CRender::OnFrame: freeing visuals mid-frame is not allowed.
		g_models_trim_request = TRUE;
	}
	virtual void	Info	(TInfo& I)
	{ xr_strcpy(I,"free the model pool now (unused models and their textures)"); }
};
//-----------------------------------------------------------------------
class	CCC_Preset		: public CCC_Token
{
public:
	CCC_Preset(LPCSTR N, u32* V, xr_token* T) : CCC_Token(N,V,T)	{}	;

	virtual void	Execute	(LPCSTR args)	{
		CCC_Token::Execute	(args);
		string_path		_cfg;
		string_path		cmd;
		
		switch	(*value)	{
			case 0:		xr_strcpy(_cfg, "rspec_minimum.ltx");	break;
			case 1:		xr_strcpy(_cfg, "rspec_low.ltx");		break;
			case 2:		xr_strcpy(_cfg, "rspec_default.ltx");	break;
			case 3:		xr_strcpy(_cfg, "rspec_high.ltx");		break;
			case 4:		xr_strcpy(_cfg, "rspec_extreme.ltx");	break;
		}
		FS.update_path			(_cfg,"$game_config$",_cfg);
		strconcat				(sizeof(cmd),cmd,"cfg_load", " ", _cfg);
		Console->Execute		(cmd);
	}
};

#if RENDER!=R_R1
#include "r__pixel_calculator.h"
class CCC_BuildSSA : public IConsole_Command
{
public:
	CCC_BuildSSA(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = TRUE; };
	virtual void Execute(LPCSTR args) 
	{
#ifndef	USE_DX10
		//	TODO: DX10: Implement pixel calculator
		r_pixel_calculator	c;
		c.run				();
#endif	//	USE_DX10
	}
};
#endif

class CCC_DofFar : public CCC_Float
{
public:
	CCC_DofFar(LPCSTR N, float* V, float _min=0.0f, float _max=10000.0f) 
		: CCC_Float( N, V, _min, _max){}

	virtual void Execute(LPCSTR args) 
	{
		float v = float(atof(args));

		if (v<ps_r2_dof.y+0.1f)
		{
			char	pBuf[256];
			_snprintf_s(pBuf, sizeof(pBuf) / sizeof(pBuf[0]), "float value greater or equal to r2_dof_focus+0.1");
			Msg("~ Invalid syntax in call to '%s'",cName);
			Msg("~ Valid arguments: %s", pBuf);
			Console->Execute("r2_dof_focus");
		}
		else
		{
			CCC_Float::Execute(args);
			if(g_pGamePersistent)
				g_pGamePersistent->SetBaseDof(ps_r2_dof);
		}
	}

	//	CCC_Dof should save all data as well as load from config
	virtual void	Save	(IWriter *F)	{;}
};

class CCC_DofNear : public CCC_Float
{
public:
	CCC_DofNear(LPCSTR N, float* V, float _min=0.0f, float _max=10000.0f) 
		: CCC_Float( N, V, _min, _max){}

	virtual void Execute(LPCSTR args) 
	{
		float v = float(atof(args));

		if (v>ps_r2_dof.y-0.1f)
		{
			char	pBuf[256];
			_snprintf_s(pBuf, sizeof(pBuf) / sizeof(pBuf[0]), "float value less or equal to r2_dof_focus-0.1");
			Msg("~ Invalid syntax in call to '%s'",cName);
			Msg("~ Valid arguments: %s", pBuf);
			Console->Execute("r2_dof_focus");
		}
		else
		{
			CCC_Float::Execute(args);
			if(g_pGamePersistent)
				g_pGamePersistent->SetBaseDof(ps_r2_dof);
		}
	}

	//	CCC_Dof should save all data as well as load from config
	virtual void	Save	(IWriter *F)	{;}
};

class CCC_DofFocus : public CCC_Float
{
public:
	CCC_DofFocus(LPCSTR N, float* V, float _min=0.0f, float _max=10000.0f) 
		: CCC_Float( N, V, _min, _max){}

	virtual void Execute(LPCSTR args) 
	{
		float v = float(atof(args));

		if (v>ps_r2_dof.z-0.1f)
		{
			char	pBuf[256];
			_snprintf_s(pBuf, sizeof(pBuf) / sizeof(pBuf[0]), "float value less or equal to r2_dof_far-0.1");
			Msg("~ Invalid syntax in call to '%s'",cName);
			Msg("~ Valid arguments: %s", pBuf);
			Console->Execute("r2_dof_far");
		}
		else if (v<ps_r2_dof.x+0.1f)
		{
			char	pBuf[256];
			_snprintf_s(pBuf, sizeof(pBuf) / sizeof(pBuf[0]), "float value greater or equal to r2_dof_far-0.1");
			Msg("~ Invalid syntax in call to '%s'",cName);
			Msg("~ Valid arguments: %s", pBuf);
			Console->Execute("r2_dof_near");
		}
		else{
			CCC_Float::Execute(args);
			if(g_pGamePersistent)
				g_pGamePersistent->SetBaseDof(ps_r2_dof);
			}
	}

	//	CCC_Dof should save all data as well as load from config
	virtual void	Save	(IWriter *F)	{;}
};

class CCC_Dof : public CCC_Vector3
{
public:
	CCC_Dof(LPCSTR N, Fvector* V, const Fvector _min, const Fvector _max) : 
	  CCC_Vector3(N, V, _min, _max) {;}

	virtual void	Execute	(LPCSTR args)
	{
		Fvector v;
		if (3!=sscanf(args,"%f,%f,%f",&v.x,&v.y,&v.z))	
			InvalidSyntax(); 
		else if ( (v.x > v.y-0.1f) || (v.z < v.y+0.1f))
		{
			InvalidSyntax();
			Msg("x <= y - 0.1");
			Msg("y <= z - 0.1");
		}
		else
		{
			CCC_Vector3::Execute(args);
			if(g_pGamePersistent)
				g_pGamePersistent->SetBaseDof(ps_r2_dof);
		}
	}
	virtual void	Status	(TStatus& S)
	{	
		sprintf	(S,"%f,%f,%f",value->x,value->y,value->z);
	}
	virtual void	Info	(TInfo& I)
	{	
		sprintf(I,"vector3 in range [%f,%f,%f]-[%f,%f,%f]",min.x,min.y,min.z,max.x,max.y,max.z);
	}

};

class CCC_DumpResources : public IConsole_Command
{
public:
	CCC_DumpResources(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
	virtual void Execute(LPCSTR args) {
		RImplementation.Models->dump();
	}
};

//	Allow real-time fog config reload
#if	RENDER == R_R3
#ifdef	DEBUG

#include "../xrRenderDX10/3DFluid/dx103DFluidManager.h"

class CCC_Fog_Reload : public IConsole_Command
{
public:
	CCC_Fog_Reload(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
	virtual void Execute(LPCSTR args) 
	{
		FluidManager.UpdateProfiles();
	}
};
#endif	//	DEBUG
#endif	//	RENDER == R_R3

//-----------------------------------------------------------------------
// A 3D PiP lens frame is not presented at all (Gunslinger's own behaviour). 0 falls back to showing
// the previous frame in its place, which is what this port did before -- use it if a driver flickers.
int		ps_lens_skip_present	= 1;

void		xrRender_initconsole	()
{
	CMD4(CCC_Integer,	"r__frame_lum_log",		&ps_r__frame_lum_log,	0,		1		);
	CMD4(CCC_Integer,	"lens_skip_present",	&ps_lens_skip_present,	0,	1);

	CMD3(CCC_Preset,	"_preset",				&ps_Preset,	qpreset_token	);

	CMD4(CCC_Integer,	"rs_skeleton_update",	&psSkeletonUpdate,	2,		128	);
#ifdef	DEBUG
	CMD1(CCC_DumpResources,		"dump_resources");
#endif	//	 DEBUG

	CMD4(CCC_Float,		"r__dtex_range",		&r__dtex_range,		5,		175	);

// Common
	CMD1(CCC_Screenshot,"screenshot"			);

	//	Igor: just to test bug with rain/particles corruption
	CMD1(CCC_RestoreQuadIBData,	"r_restore_quad_ib_data");
#ifdef DEBUG
#if RENDER!=R_R1
	CMD1(CCC_BuildSSA,	"build_ssa"				);
#endif
	CMD4(CCC_Integer,	"r__lsleep_frames",		&ps_r__LightSleepFrames,	4,		30		);
	CMD4(CCC_Float,		"r__ssa_glod_start",	&ps_r__GLOD_ssa_start,		128,	512		);
	CMD4(CCC_Float,		"r__ssa_glod_end",		&ps_r__GLOD_ssa_end,		16,		96		);
	CMD4(CCC_Float,		"r3_lens_cube_far",		&ps_r3_lens_cube_far,		0,		300		);
	CMD4(CCC_Float,		"r__wallmark_shift_pp",	&ps_r__WallmarkSHIFT,		0.0f,	1.f		);
	CMD4(CCC_Float,		"r__wallmark_shift_v",	&ps_r__WallmarkSHIFT_V,		0.0f,	1.f		);
	CMD1(CCC_ModelPoolStat,"stat_models"		);
#endif // DEBUG
	CMD4(CCC_Float,		"r__wallmark_ttl",		&ps_r__WallmarkTTL,			1.0f,	5.f*60.f);

	// Seconds between automatic model pool trims; 0 = never (stock behaviour).
	CMD4(CCC_Integer,	"r__models_trim",		&g_models_trim_period,		0,		600		);
	CMD1(CCC_ModelsTrim,"models_trim"			);

	// Needs a level reload to take effect: it only changes what happens to textures created
	// from now on. Existing surfaces are never dropped by it.
	CMD4(CCC_Integer,	"r__texture_lazy",		&ps_r__texture_lazy,		0,		1		);

	CMD4(CCC_Integer,	"r__supersample",		&ps_r__Supersample,			1,		8		);

	Fvector	tw_min,tw_max;
	
	CMD4(CCC_Float,		"r__geometry_lod",		&ps_r__LOD,					0.1f,	1.2f		);
//.	CMD4(CCC_Float,		"r__geometry_lod_pow",	&ps_r__LOD_Power,			0,		2		);

//.	CMD4(CCC_Float,		"r__detail_density",	&ps_r__Detail_density,		.05f,	0.99f	);
	CMD4(CCC_Float,		"r__detail_density",	&ps_r__Detail_density,		.2f,	0.6f	);
	// Grass draw distance. The upper bound is the cache the engine allocates (dm_size in
	// DetailManager.h): 2*dm_size-0.5 metres. Gunslinger exposes the same knob and ships
	// 49/81/121/181/241 across its presets; ours reaches its default of 121.
	CMD4(CCC_Integer,	"r__detail_radius",	&ps_r__Detail_radius,		20,		181		);

#ifdef DEBUG
	CMD4(CCC_Float,		"r__detail_l_ambient",	&ps_r__Detail_l_ambient,	.5f,	.95f	);
	CMD4(CCC_Float,		"r__detail_l_aniso",	&ps_r__Detail_l_aniso,		.1f,	.5f		);
#endif // DEBUG

	CMD2(CCC_tf_Aniso, "r__tf_aniso", &ps_r__tf_Anisotropic); // {1..16}
	CMD2(CCC_tf_MipBias, "r__tf_mipbias", &ps_r__tf_Mipbias); // {-3 +3}

	// R1
	CMD4(CCC_Float,		"r1_ssa_lod_a",			&ps_r1_ssaLOD_A,			16,		96		);
	CMD4(CCC_Float,		"r1_ssa_lod_b",			&ps_r1_ssaLOD_B,			16,		64		);
	CMD4(CCC_Float,		"r1_lmodel_lerp",		&ps_r1_lmodel_lerp,			0,		0.333f	);
	CMD3(CCC_Mask,		"r1_dlights",			&ps_r1_flags,				R1FLAG_DLIGHTS	);
	CMD4(CCC_Float,		"r1_dlights_clip",		&ps_r1_dlights_clip,		10.f,	150.f	);
	CMD4(CCC_Float,		"r1_pps_u",				&ps_r1_pps_u,				-1.f,	+1.f	);
	CMD4(CCC_Float,		"r1_pps_v",				&ps_r1_pps_v,				-1.f,	+1.f	);
	CMD4(CCC_Float,		"r1_dlights_clip",		&ps_r1_dlights_clip,		10.f,	150.f	);

	// R1-specific
	CMD4(CCC_Integer,	"r1_glows_per_frame",	&ps_r1_GlowsPerFrame,		2,		32		);
	CMD3(CCC_Mask,		"r1_no_detail_textures",&ps_r2_ls_flags,			R1FLAG_NO_DETAIL_TEXTURES);

	CMD4(CCC_Float,		"r1_fog_luminance",		&ps_r1_fog_luminance,		0.2f,	5.f	);
	CMD3(CCC_Mask, "r1_use_terrain_mask", &ps_r1_flags, R1FLAG_TERRAIN_MASK);
	
	// R2
	CMD4(CCC_Float,		"r2_ssa_lod_a",			&ps_r2_ssaLOD_A,			16,		96		);
	CMD4(CCC_Float,		"r2_ssa_lod_b",			&ps_r2_ssaLOD_B,			32,		64		);

	// R2-specific
	CMD2(CCC_R2GM,		"r2em",					&ps_r2_gmaterial							);
	CMD3(CCC_Mask,		"r2_tonemap",			&ps_r2_ls_flags,			R2FLAG_TONEMAP	);
	CMD4(CCC_Float,		"r2_hud_shadow",		&ps_r2_hud_shadow,			0.0f,	1.0f	);
	CMD4(CCC_Float,		"r2_hud_shadow_len",	&ps_r2_hud_shadow_len,		0.02f,	2.0f	);
	CMD4(CCC_Float,		"r2_hud_shadow_thickness",&ps_r2_hud_shadow_thickness,0.01f,	1.0f	);
	CMD4(CCC_Float,		"r2_hud_shadow_maxz",	&ps_r2_hud_shadow_maxz,		0.2f,	10.0f	);
	CMD4(CCC_Float,		"r2_hud_shadow_hardness",&ps_r2_hud_shadow_hardness,	1.0f,	12.0f	);
	CMD4(CCC_Float,		"r2_hud_shadow_lights",	&ps_r2_hud_shadow_lights,	0.0f,	1.0f	);
	CMD4(CCC_Integer,	"r2_hud_shadow_debug",	&ps_r2_hud_shadow_debug,	0,	1	);

	CMD4(CCC_Float,		"r2_tonemap_middlegray",&ps_r2_tonemap_middlegray,	0.0f,	2.0f	);
	CMD4(CCC_Float,		"r2_tonemap_adaptation",&ps_r2_tonemap_adaptation,	0.01f,	10.0f	);
	CMD4(CCC_Float,		"r2_tonemap_lowlum",	&ps_r2_tonemap_low_lum,		0.0001f,1.0f	);
	CMD4(CCC_Float,		"r2_tonemap_amount",	&ps_r2_tonemap_amount,		0.0000f,1.0f	);
	CMD4(CCC_Float,		"r2_ls_bloom_kernel_scale",&ps_r2_ls_bloom_kernel_scale,	0.5f,	2.f);
	CMD4(CCC_Float,		"r2_ls_bloom_kernel_g",	&ps_r2_ls_bloom_kernel_g,	1.f,	7.f		);
	CMD4(CCC_Float,		"r2_ls_bloom_kernel_b",	&ps_r2_ls_bloom_kernel_b,	0.01f,	1.f		);
	CMD4(CCC_Float,		"r2_ls_bloom_threshold",&ps_r2_ls_bloom_threshold,	0.f,	1.f		);
	CMD4(CCC_Float,		"r2_ls_bloom_speed",	&ps_r2_ls_bloom_speed,		0.f,	100.f	);
	CMD3(CCC_Mask,		"r2_ls_bloom_fast",		&ps_r2_ls_flags,			R2FLAG_FASTBLOOM);
	CMD4(CCC_Float,		"r2_ls_dsm_kernel",		&ps_r2_ls_dsm_kernel,		.1f,	3.f		);
	CMD4(CCC_Float,		"r2_ls_psm_kernel",		&ps_r2_ls_psm_kernel,		.1f,	3.f		);
	CMD4(CCC_Float,		"r2_ls_ssm_kernel",		&ps_r2_ls_ssm_kernel,		.1f,	3.f		);
	CMD4(CCC_Float,		"r2_ls_squality",		&ps_r2_ls_squality,			.5f,	1.f		);

	CMD3(CCC_Mask,		"r2_zfill",				&ps_r2_ls_flags,			R2FLAG_ZFILL	);
	CMD4(CCC_Float,		"r2_zfill_depth",		&ps_r2_zfill,				.001f,	.5f		);
	CMD3(CCC_Mask,		"r2_allow_r1_lights",	&ps_r2_ls_flags,			R2FLAG_R1LIGHTS	);

	//- Mad Max
	CMD4(CCC_Float,		"r2_gloss_factor",		&ps_r2_gloss_factor,		.0f,	10.f	);
	//- Mad Max

#ifdef DEBUG
	CMD3(CCC_Mask,		"r2_use_nvdbt",			&ps_r2_ls_flags,			R2FLAG_USE_NVDBT);
	CMD3(CCC_Mask,		"r2_mt",				&ps_r2_ls_flags,			R2FLAG_EXP_MT_CALC);
#endif // DEBUG

	CMD3(CCC_Mask,		"r2_sun",				&ps_r2_ls_flags,			R2FLAG_SUN		);
	CMD3(CCC_Mask,		"r2_sun_details",		&ps_r2_ls_flags,			R2FLAG_SUN_DETAILS);
	CMD4(CCC_Integer,	"r2_sun_details_radius",&ps_r2_sun_details_radius,	8,		181		);
	CMD3(CCC_Mask,		"r2_sun_focus",			&ps_r2_ls_flags,			R2FLAG_SUN_FOCUS);
//	CMD3(CCC_Mask,		"r2_exp_splitscene",	&ps_r2_ls_flags,			R2FLAG_EXP_SPLIT_SCENE);
//	CMD3(CCC_Mask,		"r2_exp_donttest_uns",	&ps_r2_ls_flags,			R2FLAG_EXP_DONT_TEST_UNSHADOWED);
	CMD3(CCC_Mask,		"r2_exp_donttest_shad",	&ps_r2_ls_flags,			R2FLAG_EXP_DONT_TEST_SHADOWED);
	
	CMD3(CCC_Mask,		"r2_sun_tsm",			&ps_r2_ls_flags,			R2FLAG_SUN_TSM	);
	CMD4(CCC_Float,		"r2_sun_tsm_proj",		&ps_r2_sun_tsm_projection,	.001f,	0.8f	);
	CMD4(CCC_Float,		"r2_sun_tsm_bias",		&ps_r2_sun_tsm_bias,		-0.5,	+0.5	);
	CMD4(CCC_Float,		"r2_sun_near",			&ps_r2_sun_near,			1.f,	50.f	);
#if RENDER!=R_R1
	CMD4(CCC_Float,		"r2_sun_far",			&OLES_SUN_LIMIT_27_01_07,	51.f,	180.f	);
#endif
	CMD4(CCC_Float,		"r2_sun_near_border",	&ps_r2_sun_near_border,		.5f,	1.0f	);
	CMD4(CCC_Float,		"r2_sun_depth_far_scale",&ps_r2_sun_depth_far_scale,0.5,	1.5		);
	CMD4(CCC_Float,		"r2_sun_depth_far_bias",&ps_r2_sun_depth_far_bias,	-0.5,	+0.5	);
	CMD4(CCC_Float,		"r2_sun_depth_near_scale",&ps_r2_sun_depth_near_scale,0.5,	1.5		);
	CMD4(CCC_Float,		"r2_sun_depth_near_bias",&ps_r2_sun_depth_near_bias,-0.5,	+0.5	);
	CMD4(CCC_Float,		"r2_sun_lumscale",		&ps_r2_sun_lumscale,		-1.0,	+3.0	);
	CMD4(CCC_Float,		"r2_sun_lumscale_hemi",	&ps_r2_sun_lumscale_hemi,	0.0,	+3.0	);
	CMD4(CCC_Float,		"r2_sun_lumscale_amb",	&ps_r2_sun_lumscale_amb,	0.0,	+3.0	);

	CMD3(CCC_Mask,		"r2_aa",				&ps_r2_ls_flags,			R2FLAG_AA);
	CMD4(CCC_Float,		"r2_aa_kernel",			&ps_r2_aa_kernel,			0.3f,	0.7f	);
	CMD4(CCC_Float,		"r2_mblur",				&ps_r2_mblur,				0.0f,	1.0f	);

	CMD3(CCC_Mask,		"r2_gi",				&ps_r2_ls_flags,			R2FLAG_GI);
	CMD4(CCC_Float,		"r2_gi_clip",			&ps_r2_GI_clip,				EPS,	0.1f	);
	CMD4(CCC_Integer,	"r2_gi_depth",			&ps_r2_GI_depth,			1,		5		);
	CMD4(CCC_Integer,	"r2_gi_photons",		&ps_r2_GI_photons,			8,		256		);
	CMD4(CCC_Float,		"r2_gi_refl",			&ps_r2_GI_refl,				EPS_L,	0.99f	);

	CMD4(CCC_Integer,	"r2_wait_sleep",		&ps_r2_wait_sleep,			0,		1		);

#ifndef MASTER_GOLD
	CMD4(CCC_Integer,	"r2_dhemi_count",		&ps_r2_dhemi_count,			4,		25		);
	CMD4(CCC_Float,		"r2_dhemi_sky_scale",	&ps_r2_dhemi_sky_scale,		0.0f,	100.f	);
	CMD4(CCC_Float,		"r2_dhemi_light_scale",	&ps_r2_dhemi_light_scale,	0,		100.f	);
	CMD4(CCC_Float,		"r2_dhemi_light_flow",	&ps_r2_dhemi_light_flow,	0,		1.f	);
	CMD4(CCC_Float,		"r2_dhemi_smooth",		&ps_r2_lt_smooth,			0.f,	10.f	);
	CMD3(CCC_Mask, "r2_shadow_cascede_zcul", &ps_r2_ls_flags_ext, R2FLAGEXT_SUN_ZCULLING);
#endif // DEBUG

	CMD4(CCC_Float,		"r2_ls_depth_scale",	&ps_r2_ls_depth_scale,		0.5,	1.5		);
	CMD4(CCC_Float,		"r2_ls_depth_bias",		&ps_r2_ls_depth_bias,		-0.5,	+0.5	);

	CMD4(CCC_Float,		"r2_parallax_h",		&ps_r2_df_parallax_h,		.0f,	.5f		);
//	CMD4(CCC_Float,		"r2_parallax_range",	&ps_r2_df_parallax_range,	5.0f,	175.0f	);

	CMD4(CCC_Float,		"r2_slight_fade",		&ps_r2_slight_fade,			.2f,	1.f		);

	tw_min.set			(0,0,0);	tw_max.set	(1,1,1);
	CMD4(CCC_Vector3,	"r2_aa_break",			&ps_r2_aa_barier,			tw_min, tw_max	);

	tw_min.set			(0,0,0);	tw_max.set	(1,1,1);
	CMD4(CCC_Vector3,	"r2_aa_weight",			&ps_r2_aa_weight,			tw_min, tw_max	);

	//	Igor: Depth of field
	tw_min.set			(-10000,-10000,0);	tw_max.set	(10000,10000,10000);
	CMD4( CCC_Dof,		"r2_dof",		&ps_r2_dof, tw_min, tw_max);
	CMD4( CCC_DofNear,	"r2_dof_near",	&ps_r2_dof.x, tw_min.x, tw_max.x);
	CMD4( CCC_DofFocus,	"r2_dof_focus", &ps_r2_dof.y, tw_min.y, tw_max.y);
	CMD4( CCC_DofFar,	"r2_dof_far",	&ps_r2_dof.z, tw_min.z, tw_max.z);

	CMD4(CCC_Float,		"r2_dof_kernel",&ps_r2_dof_kernel_size,				.0f,	10.f);
	CMD4(CCC_Float,		"r2_dof_sky",	&ps_r2_dof_sky,						-10000.f,	10000.f);
	CMD3(CCC_Mask,		"r2_dof_enable",&ps_r2_ls_flags,	R2FLAG_DOF);
	
//	float		ps_r2_dof_near			= 0.f;					// 0.f
//	float		ps_r2_dof_focus			= 1.4f;					// 1.4f
	
	CMD3(CCC_Mask,		"r2_volumetric_lights",			&ps_r2_ls_flags,			R2FLAG_VOLUMETRIC_LIGHTS);
//	CMD3(CCC_Mask,		"r2_sun_shafts",				&ps_r2_ls_flags,			R2FLAG_SUN_SHAFTS);
	CMD3(CCC_Token,		"r2_sun_shafts",				&ps_r_sun_shafts,			qsun_shafts_token);
	CMD3(CCC_Token,		"r2_ssao",						&ps_r_ssao,					qssao_token);
	CMD3(CCC_Mask,		"r2_ssao_blur",                 &ps_r2_ls_flags_ext,		R2FLAGEXT_SSAO_BLUR);//Need restart
	CMD3(CCC_Mask,		"r2_ssao_opt_data",				&ps_r2_ls_flags_ext,		R2FLAGEXT_SSAO_OPT_DATA);//Need restart
	CMD3(CCC_Mask,		"r2_ssao_half_data",			&ps_r2_ls_flags_ext,		R2FLAGEXT_SSAO_HALF_DATA);//Need restart
	CMD3(CCC_Mask,		"r2_ssao_hbao",					&ps_r2_ls_flags_ext,		R2FLAGEXT_SSAO_HBAO);//Need restart
	CMD3(CCC_Mask,		"r2_ssao_hdao",					&ps_r2_ls_flags_ext,		R2FLAGEXT_SSAO_HDAO);//Need restart
	// what the options list shows: classic / HBAO / HDAO, over the two masks above
	CMD1(CCC_SSAOMode,	"r_ssao_mode"														);
	CMD3(CCC_Mask,		"r2_steep_parallax",			&ps_r2_ls_flags,			R2FLAG_STEEP_PARALLAX);
	CMD3(CCC_Mask,		"r2_detail_bump",				&ps_r2_ls_flags,			R2FLAG_DETAIL_BUMP);
	CMD3(CCC_Mask, "r2_use_bump", &ps_r__common_flags, R2FLAG_USE_BUMP);
	CMD3(CCC_Mask, "r__actor_shadow", &ps_r__common_flags, RFLAG_ACTOR_SHADOW);
	// the "SSS" checkbox in the advanced video options. Master switch for phase_hud_shadow -- the
	// r2_hud_shadow* floats stay as the tuning knobs behind it.
	CMD3(CCC_Mask, "r__hud_shadow", &ps_r__common_flags, RFLAG_HUD_SHADOW);
	CMD3(CCC_Mask, "r3_ggx", &ps_r__common_flags, RFLAG_GGX);
#ifdef USE_DX10
	CMD4(CCC_Float, "r3_ggx_env", &ps_r3_ggx_env, 0.f, 1.f);
	CMD4(CCC_Float, "r3_ggx_env_gain", &ps_r3_ggx_env_gain, 0.f, 8.f);
#endif
	// the "lens reflections" checkbox in the advanced video options: the R3 cube the hud's glass mirrors
	// (CRender::render_lens_cube); off, the glass mirrors the weather's sky alone. r3_lens_cube_far is its range.
	CMD3(CCC_Mask, "r3_lens_cube", &ps_r__common_flags, RFLAG_LENS_CUBE);
	CMD3(CCC_Token,		"r2_sun_quality",				&ps_r_sun_quality,			qsun_quality_token);
	CMD3(CCC_Token,		"r2_smapsize",					&ps_r_smapsize,				qsmapsize_token);
	CMD4(CCC_Float,		"r2_sun_cascade_scale",			&ps_r_sun_cascade_scale,	0.25f,	4.0f);

	//	Igor: need restart
	CMD3(CCC_Mask,		"r2_soft_water",				&ps_r2_ls_flags,			R2FLAG_SOFT_WATER);
	CMD3(CCC_Mask,		"r2_soft_particles",			&ps_r2_ls_flags,			R2FLAG_SOFT_PARTICLES);

	//CMD3(CCC_Mask,		"r3_msaa",						&ps_r2_ls_flags,			R3FLAG_MSAA);
	CMD3(CCC_Token,		"r3_msaa",						&ps_r3_msaa,				qmsaa_token);
	// what the options list shows: off / fxaa / smaa / msaa, over the two above
	CMD1(CCC_AAMode,	"r_aa_mode"														);
	//CMD3(CCC_Mask,		"r3_msaa_hybrid",				&ps_r2_ls_flags,			R3FLAG_MSAA_HYBRID);
	//CMD3(CCC_Mask,		"r3_msaa_opt",					&ps_r2_ls_flags,			R3FLAG_MSAA_OPT);
	CMD3(CCC_Mask,		"r3_gbuffer_opt",				&ps_r2_ls_flags,			R3FLAG_GBUFFER_OPT);
	CMD3(CCC_Mask,		"r3_use_dx10_1",				&ps_r2_ls_flags,			(u32)R3FLAG_USE_DX10_1);
	//CMD3(CCC_Mask,		"r3_msaa_alphatest",			&ps_r2_ls_flags,			(u32)R3FLAG_MSAA_ALPHATEST);
	CMD3(CCC_Token,		"r3_msaa_alphatest",			&ps_r3_msaa_atest,			qmsaa__atest_token);
	CMD3(CCC_Token,		"r3_minmax_sm",					&ps_r3_minmax_sm,			qminmax_sm_token);

	CMD3(CCC_Token, "r2_type_aa", &ps_r2_aa_type, aa_type_token);


	//	Allow real-time fog config reload
#if	RENDER == R_R3
#ifdef	DEBUG
	CMD1(CCC_Fog_Reload,"r3_fog_reload");
#endif	//	DEBUG
#endif	//	RENDER == R_R3

	CMD3(CCC_Mask,		"r3_dynamic_wet_surfaces",		&ps_r2_ls_flags,			R3FLAG_DYN_WET_SURF);
	CMD4(CCC_Float,		"r3_dynamic_wet_surfaces_near",	&ps_r3_dyn_wet_surf_near,	10,	70		);
	CMD4(CCC_Float,		"r3_dynamic_wet_surfaces_far",	&ps_r3_dyn_wet_surf_far,	30,	100		);
	CMD4(CCC_Integer,	"r3_dynamic_wet_surfaces_sm_res",&ps_r3_dyn_wet_surf_sm_res,64,	2048	);
	CMD4(CCC_Float,		"r3_dynamic_wet_surfaces_bias",	&ps_r3_dyn_wet_surf_bias,	0.001f,	1.f	);
	CMD4(CCC_Float,		"r3_dynamic_wet_surfaces_hud",	&ps_r3_dyn_wet_surf_hud,	0.f,	1.f	);
	CMD4(CCC_Float,		"r3_dynamic_wet_surfaces_hud_tile",&ps_r3_dyn_wet_surf_hud_tile,1.f,	32.f);
	CMD4(CCC_Float,		"r__rain_lights",				&ps_r__rain_lights,			0.f,	4.f	);
	CMD4(CCC_Float,		"r__rain_ambient",				&ps_r__rain_ambient,		0.f,	1.f	);
	CMD4(CCC_Float,		"r__rain_distort",				&ps_r__rain_distort,		0.f,	4.f	);

	CMD3(CCC_Mask,		"r3_volumetric_smoke",			&ps_r2_ls_flags,			R3FLAG_VOLUMETRIC_SMOKE);

//	CMD3(CCC_Mask,		"r2_sun_ignore_portals",		&ps_r2_ls_flags,			R2FLAG_SUN_IGNORE_PORTALS);
}

void xrRender_apply_tf() {
	Console->Execute("r__tf_aniso");
	Console->Execute("r__tf_mipbias");
}

#endif
