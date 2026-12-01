#include "stdafx.h"
#include "Weapon.h"
#include "ParticlesObject.h"
#include "HUDManager.h"
#include "ui_base.h"			// UI()->push_design_aspect: the 2D scope keeps its shape on a wide display
#include "entity_alive.h"
#include "inventory_item_impl.h"
#include "inventory.h"
#include "xrserver_objects_alife_items.h"
#include "actor.h"
#include "actoreffector.h"
#include "CameraEffector.h"
#include "PostprocessAnimator.h"
#include "WeaponBinocularsVision.h"
#include "WeaponBinoculars.h"			// a base draws firearms already lowered, binoculars are not one
#include "level.h"
#include "xr_level_controller.h"
#include "game_cl_base.h"
#include "../Include/xrRender/Kinematics.h"
#include "ai_object_location.h"
#include "mathutils.h"
#include "object_broker.h"
#include "player_hud.h"
#include "gamepersistent.h"
#include "effectorFall.h"
#include "debug_renderer.h"
#include "static_cast_checked.hpp"
#include "clsid_game.h"
#include "ui/UIWindow.h"
#include "ui/UIStatic.h"
#include "CharacterPhysicsSupport.h"	// actor speed for the scope-shadow wander
#include "IXRayGameConstants.h"
#include "../xrEngine/gamemtllib.h"

#define WEAPON_REMOVE_TIME		60000
#define ROTATION_TIME			0.25f

BOOL	b_toggle_weapon_aim		= FALSE;

// debug console override for zoom_hide_crosshair across ALL weapons: -1 = per-weapon config (default),
// 0 = force show crosshair while aiming, 1 = force hide. Runtime-only, NOT saved to user.ltx.
int		g_dbg_zoom_hide_crosshair	= -1;

// GS `npc_lasers` console flag (gunsl_config.pas:1173) now lives as psActorFlags/AF_NPC_LASERS -- on = a
// weapon in an NPC's hands keeps its laser BEAM lit (the dot is actor-only anyway), off = the laser is
// switched off the moment somebody else picks the weapon up. GS default: on in rspec_default/high/extreme,
// off in rspec_low/minimum -- so ON here. The mounted FLASHLIGHT has no such option in GS: it is always
// killed for NPCs (see CWeapon::UpdateCL).

CWeapon::CWeapon()
{
	m_collim_power			= 1.f;
	m_collim_emis_on		= true;
	m_collim_emis_hold		= 0.f;
	m_collim_flk_base		= 1.f;
	m_collim_flk_kind		= 0;
	m_collim_flk_t			= 0.f;
	m_collim_flk_len		= 0.f;
	m_collim_flk_amp		= 0.f;
	m_collim_flk_next		= 1.f;
	m_collim_flk_noise		= 0.f;
	m_collim_flk_noise_t	= 0.f;
	SetState				(eHidden);
	SetNextState			(eHidden);
	m_sub_state				= eSubstateReloadBegin;
	m_bTriStateReload		= false;
	m_reload_smoke_until	= 0;
	m_reload_smoke			= NULL;
	m_reload_smoke_bone		= u16(-1);
	m_reload_smoke_motion	= 0;
	m_reload_smoke_pos.set	(0.f, 0.f, 0.f);
	m_vMuzzleFxOffset.set	(0.f, 0.f, 0.f);
	m_vMuzzleFxOffsetHud.set(0.f, 0.f, 0.f);
	m_bZoomKeyHeld			= false;
	m_bZoomToggleWanted		= false;
	m_scope_illum_value		= 0.f;
	m_scope_illum_jitter	= 0.f;
	m_scope_reticle_glow	= 0.f;
	m_scope_nv_2d_lens_tint	= false;
	m_scope_nv_2d_max_gain	= 2.5f;
	m_bScopeNVChain			= false;
	m_scope_nv_2d_chain_gain= 2.0f;
	m_scope_illum_step		= 0;
	m_scope_illum_steps		= 0;
	m_scope_illum_min		= 0.f;
	m_scope_illum_max		= 0.f;
	m_lens_step				= 0;
	m_lens_steps			= 0;
	m_lens_min				= 0.f;
	m_lens_max				= 0.f;
	m_fLensSpeed			= 0.f;
	m_fLensPos				= 0.f;
	m_fLensGyroPeriod		= 0.f;
	m_dwLensGyroSndTm		= 0;
	m_fScopeNVMinFactor		= 0.f;
	m_bScopeNVActive		= false;
	m_pScopeVision			= NULL;
	m_bAlterZoom			= false;
	m_bAlterZoomLast		= false;
	m_fAlterZoomFactor		= 0.f;
	for (int i = 0; i < 16; ++i)	m_lens_step_by_scope[i] = -1;
	SetDefaults				();

	m_Offset.identity		();
	m_StrapOffset.identity	();

	m_bLaserInstalled		= false;
	m_gwr_world_bones_sig	= u32(-1);
	for (u32 sc = 0; sc < 2; ++sc)
	{
		m_shell_track[sc].active	= false;
		m_shell_track[sc].stage		= 0;
		m_shell_track[sc].bone		= u16(-1);
		m_shell_track[sc].frame		= 0;
		m_shell_track[sc].deadline	= 0;
		m_shell_track[sc].reshow_time = 0;
		m_shell_track[sc].motion	= 0;
		m_shell_track[sc].shot_time	= 0;
		m_shell_track[sc].world_due	= 0;
		m_shell_track[sc].speed_scale	= 1.f;
		m_shell_track[sc].by_hand		= false;
		m_shell_track[sc].ammo_bone		= false;
		m_shell_track[sc].drop			= false;
		m_shell_track[sc].gl			= false;
		m_shell_track[sc].far_max		= 0.f;
		m_shell_track[sc].vA.set		(0.f, 0.f, 0.f);
		m_shell_track[sc].sA			= 0.f;
		m_shell_track[sc].mA.identity	();
		m_shell_track[sc].wA.set		(0.f, 0.f, 0.f);
		m_shell_track[sc].launch_time	= 0;
		m_shell_track[sc].hold_mark		= 0;
		m_shell_track[sc].hold_until	= 0;
		m_shell_track[sc].p0.set	(0.f, 0.f, 0.f);
		m_shell_track[sc].pA.set	(0.f, 0.f, 0.f);
		m_shell_track[sc].owner_vel.set(0.f, 0.f, 0.f);
	}
	m_bLaserEnabled			= false;
	m_bBayonetInstalled		= false;
	m_bBayonetBlockedBySilencer	= true;
	m_bBayonetBlockedByGL	= true;
	m_pLaserDot				= NULL;
	m_dwLaserToggleAt		= 0;
	m_bLaserPendingState	= false;
	m_dwGLSwitchStartTm		= 0;
	m_dwGLSwitchEndTm		= 0;
	m_fLaserDisablingLevel	= 8.f;
	m_bLaserDotOffInGL		= false;
	m_dwLaserSwitchTimeToGL	= 500;
	m_dwLaserSwitchTimeFromGL	= 700;
	m_bLaserEmisOn			= true;
	m_fLaserEmisHold		= 0.f;
	m_dwLaserEmisFrame		= u32(-1);
	m_iLaserParticleIdx		= -1;
	m_vLaserOffset.set		(0.f,0.f,0.f);
	m_vLaserWorldOffset.set	(0.f,0.f,0.f);

	m_bFlashInstalled		= false;
	m_bFlashEnabled			= false;
	m_fFlashFade			= 0.f;
	m_dwFlashToggleAt		= 0;
	m_bFlashPendingState	= false;
	m_vFlashOffset.set		(0.f,0.f,0.f);
	m_vFlashWorldOffset.set	(0.f,0.f,0.f);
	m_vFlashOmniWorldOffset.set(0.f,0.f,0.f);
	m_bFlashHudModeNow		= true;
	m_bFlashGlow			= false;

	iAmmoCurrent			= -1;
	m_dwAmmoCurrentCalcFrame= 0;

	iAmmoElapsed			= -1;
	iMagazineSize			= -1;
	m_ammoType				= 0;
	m_ammoName				= NULL;

	eHandDependence			= hdNone;

	m_zoom_params.m_fCurrentZoomFactor			= g_fov;
	m_zoom_params.m_fZoomRotationFactor			= 0.f;
	m_bScopeFadeActive							= false;
	m_bScopeNVMaskSet							= false;
	m_dwScope2DReadyAt							= 0;
	m_scope_prev_cam_dir.set					(0.f, 0.f, 0.f);
	m_scope_shadow_shift.set					(0.f, 0.f);
	m_hud_adj_scope_seeded					= false;
	m_hud_adj_saved_pos.set					(0.f, 0.f, 0.f);
	m_hud_adj_saved_rot.set					(0.f, 0.f, 0.f);
	m_dwScopeKickAt								= 0;
	m_scope_kick_dir.set						(0.f, 0.f);
	m_scope_kick_zoom							= 0.f;
	m_scope_ui_base_for							= NULL;
	m_bScope2DZoomSet							= false;
	m_bScope2DDofSet							= false;

	m_pAmmo					= NULL;


	m_pFlameParticles2		= NULL;
	m_sFlameParticles2		= NULL;


	m_fCurrentCartirdgeDisp = 1.f;

	m_strap_bone0			= 0;
	m_strap_bone1			= 0;
	m_StrapOffset.identity	();
	m_strapped_mode			= false;
	m_can_be_strapped		= false;
	m_ef_main_weapon_type	= u32(-1);
	m_ef_weapon_type		= u32(-1);
	m_UIScope				= NULL;
	m_set_next_ammoType_on_reload = u32(-1);
	m_crosshair_inertion	= 0.f;

	bReloadKeyPressed = false;
	bAmmotypeKeyPressed = false;
}

CWeapon::~CWeapon		()
{
	xr_delete	(m_UIScope);
	xr_delete	(m_pScopeVision);
}

void CWeapon::Hit					(SHit* pHDS)
{
	inherited::Hit(pHDS);
}



void CWeapon::UpdateXForm	()
{
	if (Device.dwFrame == dwXF_Frame)
		return;

	dwXF_Frame				= Device.dwFrame;

	if (!H_Parent())
		return;

	// Get access to entity and its visual
	CEntityAlive*			E = smart_cast<CEntityAlive*>(H_Parent());
	
	if (!E) {
		if (!IsGameTypeSingle())
			UpdatePosition	(H_Parent()->XFORM());

		return;
	}

	// The ACTOR's active weapon is never the strapped one -- render_strapped() below is a separate
	// path. Nothing clears the flag for him the way CObjectHandler::weapon_bones does every frame for
	// a stalker, so without this a rifle taken OFF the back would keep m_StrapOffset once it reached
	// the hands and hang behind the actor's shoulder while he shot with it.
	if (E == (CEntityAlive*)Actor())
		strapped_mode		(false);

	const CInventoryOwner	*parent = smart_cast<const CInventoryOwner*>(E);
	if (parent && parent->use_simplified_visual())
		return;

	if (parent->attached(this))
		return;

	IKinematics*			V = smart_cast<IKinematics*>	(E->Visual());
	VERIFY					(V);

	// `actor_hand_bone`: seat the world model on ONE named bone instead of spanning the pair
	// g_WeaponBones returns. The pair is right for a gun held in both hands; the item-use phantoms
	// are single objects in one fist, and the vodka in particular belongs in the LEFT one.
	if (m_actor_hand_bone.size() && E == (CEntityAlive*)Actor())
	{
		const u16 hb = V->LL_BoneID(m_actor_hand_bone);
		if (BI_NONE != hb)
		{
			V->CalculateBones	();
			Fmatrix mRes		= V->LL_GetTransform(hb);
			mRes.mulA_43		(E->XFORM());
			UpdatePosition		(mRes);
			// `actor_hand_scale`: X-Ray has no scale anywhere in the item offset -- position and
			// orientation are all Load reads -- so it goes straight onto the basis vectors of the
			// final transform. Scaling i/j/k and leaving `c` alone resizes the model about its own
			// origin without moving where the hand put it.
			if (!fsimilar(m_actor_hand_scale, 1.f))
			{
				Fmatrix& X		= XFORM();
				X.i.mul			(m_actor_hand_scale);
				X.j.mul			(m_actor_hand_scale);
				X.k.mul			(m_actor_hand_scale);
			}
			return;
		}
	}

	// Get matrices
	int						boneL = -1, boneR = -1, boneR2 = -1;

	// this ugly case is possible in case of a CustomMonster, not a Stalker, nor an Actor
	E->g_WeaponBones		(boneL,boneR,boneR2);

	if (boneR == -1)		return;

	if ((HandDependence() == hd1Hand) || (GetState() == eReload) || (!E->g_Alive()))
		boneL				= boneR2;

	V->CalculateBones		();
	Fmatrix& mL				= V->LL_GetTransform(u16(boneL));
	Fmatrix& mR				= V->LL_GetTransform(u16(boneR));
	// Calculate
	Fmatrix					mRes;
	Fvector					R,D,N;
	D.sub					(mL.c,mR.c);	

	if(fis_zero(D.magnitude())) {
		mRes.set			(E->XFORM());
		mRes.c.set			(mR.c);
	}
	else {		
		D.normalize			();
		R.crossproduct		(mR.j,D);

		N.crossproduct		(D,R);			
		N.normalize			();

		mRes.set			(R,N,D,mR.c);
		mRes.mulA_43		(E->XFORM());
	}

	UpdatePosition			(mRes);
}

void CWeapon::UpdateFireDependencies_internal()
{
	if (Device.dwFrame!=dwFP_Frame) 
	{
		dwFP_Frame			= Device.dwFrame;

		UpdateXForm			();

		// Muzzle effects (flame, smoke, light) start at the fire point moved by the muzzle fx offset -- out
		// at the end of an attached silencer, back at a sawn-off muzzle. The offset is simply added to the
		// fire_point, in the same space; the bullet keeps leaving from the fire point itself.
		if ( GetHUDmode() )
		{
			attachable_hud_item* hi				= HudItemData();
			hi->setup_firedeps					(m_current_firedeps);
			VERIFY(_valid(m_current_firedeps.m_FireParticlesXForm));

			m_current_firedeps.vLastFXP			= m_current_firedeps.vLastFP;
			if ( hi->m_measures.m_prop_flags.test(hud_item_measures::e_fire_point) )
			{
				Fvector fxp;	fxp.add			(hi->m_measures.m_fire_point_offset, m_vMuzzleFxOffsetHud);
				hi->m_model->LL_GetTransform	(hi->m_measures.m_fire_bone).transform_tiny(m_current_firedeps.vLastFXP, fxp);
				hi->m_item_transform.transform_tiny(m_current_firedeps.vLastFXP);
			}
		} else
		{
			// 3rd person or no parent
			Fmatrix& parent			= XFORM();
			Fvector& fp				= vLoadedFirePoint;
			Fvector& fp2			= vLoadedFirePoint2;
			Fvector& sp				= vLoadedShellPoint;

			parent.transform_tiny	(m_current_firedeps.vLastFP,fp);
			parent.transform_tiny	(m_current_firedeps.vLastFP2,fp2);
			parent.transform_tiny	(m_current_firedeps.vLastSP,sp);

			m_current_firedeps.vLastFD.set	(0.f,0.f,1.f);
			parent.transform_dir	(m_current_firedeps.vLastFD);

			m_current_firedeps.m_FireParticlesXForm.set(parent);
			VERIFY(_valid(m_current_firedeps.m_FireParticlesXForm));

			Fvector fxp;			fxp.add(fp, m_vMuzzleFxOffset);
			parent.transform_tiny	(m_current_firedeps.vLastFXP, fxp);
		}
	}
}

void CWeapon::ForceUpdateFireParticles()
{
	if ( !GetHUDmode() )
	{//update particlesXFORM real bullet direction

		if (!H_Parent())		return;

		Fvector					p, d; 
		smart_cast<CEntity*>(H_Parent())->g_fireParams	(this, p,d);

		Fmatrix						_pxf;
		_pxf.k						= d;
		_pxf.i.crossproduct			(Fvector().set(0.0f,1.0f,0.0f),	_pxf.k);
		_pxf.j.crossproduct			(_pxf.k,		_pxf.i);
		_pxf.c						= XFORM().c;
		
		m_current_firedeps.m_FireParticlesXForm.set	(_pxf);
	}
}

namespace
{
	// Where a hud recoil key is looked up: the weapon section, its hud section, the profile either of
	// them names (hud_recoil_profile = <section>), [hud_recoil], then the code default.
	struct SHudRecoilSrc { LPCSTR wpn, hud, profile; };

	bool hud_recoil_find(const SHudRecoilSrc& s, LPCSTR key, LPCSTR& sect)
	{
		if (pSettings->line_exist(s.wpn, key))								{ sect = s.wpn;			return true; }
		if (s.hud && pSettings->line_exist(s.hud, key))						{ sect = s.hud;			return true; }
		if (s.profile && pSettings->line_exist(s.profile, key))				{ sect = s.profile;		return true; }
		if (pSettings->section_exist("hud_recoil") && pSettings->line_exist("hud_recoil", key))
																			{ sect = "hud_recoil";	return true; }
		return false;
	}

	bool hud_recoil_has(const SHudRecoilSrc& s, LPCSTR pfx, LPCSTR name)
	{
		string128 k;	xr_sprintf(k, "%s%s", pfx, name);
		LPCSTR sect;
		return hud_recoil_find(s, k, sect);
	}

	float hud_recoil_f(const SHudRecoilSrc& s, LPCSTR pfx, LPCSTR name, float def)
	{
		string128 k;	xr_sprintf(k, "%s%s", pfx, name);
		LPCSTR sect;
		return hud_recoil_find(s, k, sect) ? pSettings->r_float(sect, k) : def;
	}

	// degrees in the ltx, radians here
	float hud_recoil_deg(const SHudRecoilSrc& s, LPCSTR pfx, LPCSTR name, float def)
	{
		return deg2rad(hud_recoil_f(s, pfx, name, rad2deg(def)));
	}

	// The rise spring is critically damped by default; 0.75 / rise_time Hz brings it to ~95% of a kick
	// in about cam_rise_time, so the weapon climbs in step with the camera's own eased rise.
	float hud_recoil_rise_freq(float rise_time)
	{
		return (rise_time > EPS_L) ? clampr(0.75f / rise_time, 2.f, 30.f) : 30.f;
	}

	void hud_recoil_load(HudRecoilData& d, const SHudRecoilSrc& s, LPCSTR pfx, const HudRecoilData& def)
	{
		d.Inherit		= hud_recoil_f	(s, pfx, "inherit",			def.Inherit);
		d.InheritHorz	= hud_recoil_f	(s, pfx, "inherit_horz",
										 hud_recoil_has(s, pfx, "inherit") ? d.Inherit : def.InheritHorz);
		d.Radius		= _abs(hud_recoil_deg(s, pfx, "radius",		def.Radius));
		d.ZoneDown		= clampr(hud_recoil_f(s, pfx, "zone_down",	def.ZoneDown), 0.f, 1.f);
		d.Roll			= _abs(hud_recoil_deg(s, pfx, "roll",		def.Roll));
		d.RollTime		= _max(hud_recoil_f(s, pfx, "roll_time",	def.RollTime), 0.f);
		d.SettleRoll	= _abs(hud_recoil_deg(s, pfx, "settle_roll",	def.SettleRoll));
		d.SettleRollTime= _max(hud_recoil_f(s, pfx, "settle_roll_time",	def.SettleRollTime), 0.f);
		d.SettleRollMin	= clampr(hud_recoil_f(s, pfx, "settle_roll_min",	def.SettleRollMin), 0.f, 1.f);
		d.RiseFreq		= hud_recoil_f	(s, pfx, "rise_freq",		def.RiseFreq);
		d.RiseDamp		= hud_recoil_f	(s, pfx, "rise_damping",	def.RiseDamp);
		d.RelaxDelay	= _max(hud_recoil_f(s, pfx, "relax_delay",	def.RelaxDelay), 0.f);
		d.RelaxSpeed	= _abs(hud_recoil_deg(s, pfx, "relax_speed",def.RelaxSpeed));
		d.RelaxFreq		= hud_recoil_f	(s, pfx, "relax_freq",		def.RelaxFreq);
		d.RelaxDamp		= hud_recoil_f	(s, pfx, "relax_damping",	def.RelaxDamp);
		d.Mouse			= clampr(hud_recoil_f(s, pfx, "mouse",		def.Mouse), 0.f, 1.f);
		// sideways as a part of the vertical, so it follows whatever mouse is set to
		d.MouseHorz		= d.Mouse * _max(hud_recoil_f(s, pfx, "mouse_horz_k",
										 def.Mouse > 0.f ? def.MouseHorz / def.Mouse : 0.5f), 0.f);
		clamp			(d.MouseHorz, 0.f, 1.f);
		d.CameraSplit	= clampr(hud_recoil_f(s, pfx, "camera_split",	def.CameraSplit), 0.f, 1.f);
		d.PushBack		= _max(hud_recoil_f(s, pfx, "push_back",	def.PushBack), 0.f);
		d.PushMax		= _max(hud_recoil_f(s, pfx, "push_max",		def.PushMax), 0.f);
		string128 k;	xr_sprintf(k, "%spivot", pfx);
		LPCSTR sect;
		d.HasPivot		= hud_recoil_find(s, k, sect);
		d.Pivot			= d.HasPivot ? pSettings->r_fvector3(sect, k) : def.Pivot;
		d.HasPivot		= d.HasPivot || def.HasPivot;
	}
}

// hud_recoil_* (hip) and hud_recoil_aim_* (aiming); see HudRecoilData.h. Aim falls back to hip with
// half the zone and half the roll; the rise springs follow cam_rise_time / zoom_cam_rise_time unless set.
void CWeapon::LoadHudRecoil(LPCSTR section)
{
	LPCSTR hud		= hud_sect.size() ? hud_sect.c_str() : NULL;
	LPCSTR prof		= READ_IF_EXISTS(pSettings, r_string, section, "hud_recoil_profile",
					  hud ? READ_IF_EXISTS(pSettings, r_string, hud, "hud_recoil_profile", (LPCSTR)NULL) : (LPCSTR)NULL);
	if (prof && !pSettings->section_exist(prof))
	{
		Msg("! [%s] hud_recoil_profile = %s: no such section", section, prof);
		prof = NULL;
	}
	const SHudRecoilSrc src = { section, hud, prof };

	HudRecoilData def;
	def.RiseFreq	= hud_recoil_rise_freq(cam_recoil.RiseTime);
	hud_recoil_load	(m_hud_recoil, src, "hud_recoil_", def);

	def				= m_hud_recoil;
	def.Radius		*= 0.5f;
	def.Roll		*= 0.5f;
	def.SettleRoll	*= 0.5f;
	if (!hud_recoil_has(src, "hud_recoil_", "rise_freq"))
		def.RiseFreq	= hud_recoil_rise_freq(zoom_cam_recoil.RiseTime);
	hud_recoil_load	(m_hud_recoil_aim, src, "hud_recoil_aim_", def);

	m_hud_recoil_blend	= m_hud_recoil;
}

const HudRecoilData* CWeapon::CurrentHudRecoilData()
{
	const float f = GetInertionAimFactor();
	if (f <= 0.f)	m_hud_recoil_blend = m_hud_recoil;
	else			m_hud_recoil_blend.lerp(m_hud_recoil, m_hud_recoil_aim, f);
	// Through an optical sight the weapon takes no lead of its own -- neither from the kicks nor from the
	// mouse, nor the roll: the 2D reticle and the 3D lens both show the middle of the view, and so does the
	// shot (player_hud::update_fire_ray). The camera then takes the whole kick (camera_split has nothing to
	// split). Faded over the aim-in, so nothing snaps.
	const float o = HudOpticAimFactor();
	if (o > 0.f)
	{
		const float k = 1.f - o;
		m_hud_recoil_blend.Inherit		*= k;
		m_hud_recoil_blend.InheritHorz	*= k;
		m_hud_recoil_blend.Roll			*= k;
		m_hud_recoil_blend.SettleRoll	*= k;
		m_hud_recoil_blend.Mouse		*= k;
		m_hud_recoil_blend.MouseHorz	*= k;
	}
	return &m_hud_recoil_blend;
}

// An optical sight: an attached (or built-in) scope that is not a collimator, the launcher's ladder not in
// use, and not the backup sight next to it (alter zoom) -- by how far the aim-in has come.
float CWeapon::HudOpticAimFactor() const
{
	if (!IsScopeAttached() || IsGrenadeMode() || IsCollimatorScope())	return 0.f;
	float f = GetInertionAimFactor() * (1.f - AlterZoomBlend());
	clamp(f, 0.f, 1.f);
	return f;
}

void CWeapon::Load		(LPCSTR section)
{
	inherited::Load					(section);
	CShootingObject::Load			(section);

	if(pSettings->line_exist(section, "flame_particles_2"))
		m_sFlameParticles2 = pSettings->r_string(section, "flame_particles_2");

	// Does an attached silencer / GL take the bayonet blade away (and disable its stab)? Default TRUE
	// for both -- that is how the ak74 behaves, where the blade and the GP-25 fight for the barrel.
	// The AN-94 mounts its knife clear of the launcher, so Gunslinger keeps it on: bayonet_blocked_by_gl = false.
	m_bBayonetBlockedBySilencer	= !!READ_IF_EXISTS(pSettings, r_bool, section, "bayonet_blocked_by_silencer", TRUE);
	m_bBayonetBlockedByGL		= !!READ_IF_EXISTS(pSettings, r_bool, section, "bayonet_blocked_by_gl", TRUE);
	// Which bone IS the blade, i.e. what gets taken off the model when the above blocks it. `knife`
	// on the AK family (ak74/ak101/abakan), but GS names it per model -- the l85's is `bayonet`.
	m_sBayonetBone				= READ_IF_EXISTS(pSettings, r_string, section, "bayonet_bone", "knife");

	// Gunslinger scope-brightness feedback: a click played when the reticle/NV illumination step
	// changes (CWeapon::ChangeScopeIllum). Optional per weapon -- guarded so weapons without the
	// keys stay silent (LoadSound asserts on a missing line).
	if (pSettings->line_exist(section, "snd_scope_brightness_plus"))
		m_sounds.LoadSound(section, "snd_scope_brightness_plus", "sndScopeBrightPlus");
	if (pSettings->line_exist(section, "snd_scope_brightness_minus"))
		m_sounds.LoadSound(section, "snd_scope_brightness_minus", "sndScopeBrightMinus");
	// GS snd_scope_zoom_gyro: the motor that drives a variable-power optic, ticked every
	// lens_gyro_sound_period while the magnification travels (see UpdateLensTravel).
	if (pSettings->line_exist(section, "snd_scope_zoom_gyro"))
		m_sounds.LoadSound(section, "snd_scope_zoom_gyro", "sndScopeZoomGyro");

	// load ammo classes
	m_ammoTypes.clear	(); 
	LPCSTR				S = pSettings->r_string(section,"ammo_class");
	if (S && S[0]) 
	{
		string128		_ammoItem;
		int				count		= _GetItemCount	(S);
		for (int it=0; it<count; ++it)	
		{
			_GetItem				(S,it,_ammoItem);
			m_ammoTypes.push_back	(_ammoItem);
		}
		m_ammoName = pSettings->r_string(*m_ammoTypes[0],"inv_name_short");
	}
	else
		m_ammoName = 0;

	iAmmoElapsed		= pSettings->r_s32		(section,"ammo_elapsed"		);
	iMagazineSize		= pSettings->r_s32		(section,"ammo_mag_size"	);
	
	////////////////////////////////////////////////////
	// дисперсия стрельбы

	//подбрасывание камеры во время отдачи
	u8 rm = READ_IF_EXISTS( pSettings, r_u8, section, "cam_return", 1 );
	cam_recoil.ReturnMode = (rm == 1);
	
	rm = READ_IF_EXISTS( pSettings, r_u8, section, "cam_return_stop", 0 );
	cam_recoil.StopReturn = (rm == 1);

	float temp_f = 0.0f;
	temp_f					= pSettings->r_float( section,"cam_relax_speed" );
	cam_recoil.RelaxSpeed	= _abs( deg2rad( temp_f ) );
	VERIFY( !fis_zero(cam_recoil.RelaxSpeed) );
	if ( fis_zero(cam_recoil.RelaxSpeed) )
	{
		cam_recoil.RelaxSpeed = EPS_L;
	}

	cam_recoil.RelaxSpeed_AI = cam_recoil.RelaxSpeed;
	if ( pSettings->line_exist( section, "cam_relax_speed_ai" ) )
	{
		temp_f						= pSettings->r_float( section, "cam_relax_speed_ai" );
		cam_recoil.RelaxSpeed_AI	= _abs( deg2rad( temp_f ) );
		VERIFY( !fis_zero(cam_recoil.RelaxSpeed_AI) );
		if ( fis_zero(cam_recoil.RelaxSpeed_AI) )
		{
			cam_recoil.RelaxSpeed_AI = EPS_L;
		}
	}
	temp_f						= pSettings->r_float( section, "cam_max_angle" );
	cam_recoil.MaxAngleVert		= _abs( deg2rad( temp_f ) );
	VERIFY( !fis_zero(cam_recoil.MaxAngleVert) );
	if ( fis_zero(cam_recoil.MaxAngleVert) )
	{
		cam_recoil.MaxAngleVert = EPS;
	}
	// ...and a separate ceiling for when an NPC holds it. The Gunslinger figures raise cam_max_angle
	// from the stock 5..15 deg to 50..70, which works because the PLAYER pulls the muzzle back down;
	// an NPC never compensates, and his aim direction is displaced by this very angle
	// (ai_stalker_fire.cpp -> weapon_shot_effector_direction), so with a 50 deg ceiling everything
	// after the first round of a burst goes over the target. The engine already keeps a separate AI
	// copy of these params (object_handler.cpp swaps in RelaxSpeed_AI); this is the same idea for
	// the ceiling. Default keeps the stock-era bound, `cam_max_angle_ai` overrides per weapon.
	cam_recoil.MaxAngleVert_AI	= _min( cam_recoil.MaxAngleVert, _abs(deg2rad(5.f)) );
	if ( pSettings->line_exist( section, "cam_max_angle_ai" ) )
	{
		temp_f						= pSettings->r_float( section, "cam_max_angle_ai" );
		cam_recoil.MaxAngleVert_AI	= _abs( deg2rad( temp_f ) );
		if ( fis_zero(cam_recoil.MaxAngleVert_AI) )
			cam_recoil.MaxAngleVert_AI = EPS;
	}

	temp_f						= pSettings->r_float( section, "cam_max_angle_horz" );
	cam_recoil.MaxAngleHorz		= _abs( deg2rad( temp_f ) );
	VERIFY( !fis_zero(cam_recoil.MaxAngleHorz) );
	if ( fis_zero(cam_recoil.MaxAngleHorz) )
	{
		cam_recoil.MaxAngleHorz = EPS;
	}
	
	temp_f						= pSettings->r_float( section, "cam_step_angle_horz" );
	cam_recoil.StepAngleHorz	= deg2rad( temp_f );
	
	cam_recoil.DispersionFrac	= _abs( READ_IF_EXISTS( pSettings, r_float, section, "cam_dispersion_frac", 0.7f ) );

	// Duration of the eased rise to a shot's kick angle. Was briefly derived from the weapon's own
	// rate of fire (60/rpm), but that fell apart on semi-auto weapons with an artificially low rpm
	// (their long inter-shot gap doesn't mean the recoil itself should rise slowly) -- back to one
	// fixed default for every weapon.
	cam_recoil.RiseTime		= _abs( READ_IF_EXISTS( pSettings, r_float, section, "cam_rise_time",    0.075f ) );
	// How much of THAT shot's own kick the relax phase gives back afterwards (0.5 = camera settles
	// back down only halfway to where it was before the shot). Optional -- absent configs fall back
	// to the CameraRecoil ctor default.
	cam_recoil.RelaxAmount	= clampr( READ_IF_EXISTS( pSettings, r_float, section, "cam_relax_amount", 0.5f ), 0.0f, 1.0f );

	// Peak roll-shake angle. No default here on purpose: absent from the ltx means "keep falling
	// back to Dispersion*0.75" (the negative sentinel), which is what GetRoll() does at runtime.
	cam_recoil.RollAmount = pSettings->line_exist( section, "cam_roll_amount" )
		? _abs( deg2rad( pSettings->r_float( section, "cam_roll_amount" ) ) )
		: -1.0f;

	// What a kick past cam_max_angle turns into, as parts of the part cut off (see CameraRecoil).
	cam_recoil.LimitNod		= _abs( READ_IF_EXISTS( pSettings, r_float, section, "cam_limit_nod",   0.2f  ) );
	cam_recoil.LimitCreep	= _abs( READ_IF_EXISTS( pSettings, r_float, section, "cam_limit_creep", 0.05f ) );
	cam_recoil.LimitSpray	= _abs( READ_IF_EXISTS( pSettings, r_float, section, "cam_limit_spray", 0.1f  ) );

	//подбрасывание камеры во время отдачи в режиме zoom ==> ironsight or scope
	//zoom_cam_recoil.Clone( cam_recoil ); ==== нельзя !!!!!!!!!!
	zoom_cam_recoil.RelaxSpeed		= cam_recoil.RelaxSpeed;
	zoom_cam_recoil.RelaxSpeed_AI	= cam_recoil.RelaxSpeed_AI;
	zoom_cam_recoil.DispersionFrac	= cam_recoil.DispersionFrac;
	zoom_cam_recoil.MaxAngleVert	= cam_recoil.MaxAngleVert;
	zoom_cam_recoil.MaxAngleHorz	= cam_recoil.MaxAngleHorz;
	zoom_cam_recoil.StepAngleHorz	= cam_recoil.StepAngleHorz;
	zoom_cam_recoil.RiseTime		= cam_recoil.RiseTime;
	zoom_cam_recoil.RelaxAmount		= cam_recoil.RelaxAmount;
	zoom_cam_recoil.RollAmount		= cam_recoil.RollAmount;
	zoom_cam_recoil.LimitNod		= cam_recoil.LimitNod;
	zoom_cam_recoil.LimitCreep		= cam_recoil.LimitCreep;
	zoom_cam_recoil.LimitSpray		= cam_recoil.LimitSpray;

	zoom_cam_recoil.ReturnMode		= cam_recoil.ReturnMode;
	zoom_cam_recoil.StopReturn		= cam_recoil.StopReturn;

	
	if ( pSettings->line_exist( section, "zoom_cam_relax_speed" ) )
	{
		zoom_cam_recoil.RelaxSpeed		= _abs( deg2rad( pSettings->r_float( section, "zoom_cam_relax_speed" ) ) );
		VERIFY( !fis_zero(zoom_cam_recoil.RelaxSpeed) );
		if ( fis_zero(zoom_cam_recoil.RelaxSpeed) )
		{
			zoom_cam_recoil.RelaxSpeed = EPS_L;
		}
	}
	if ( pSettings->line_exist( section, "zoom_cam_relax_speed_ai" ) )
	{
		zoom_cam_recoil.RelaxSpeed_AI	= _abs( deg2rad( pSettings->r_float( section,"zoom_cam_relax_speed_ai" ) ) ); 
		VERIFY( !fis_zero(zoom_cam_recoil.RelaxSpeed_AI) );
		if ( fis_zero(zoom_cam_recoil.RelaxSpeed_AI) )
		{
			zoom_cam_recoil.RelaxSpeed_AI = EPS_L;
		}
	}
	if ( pSettings->line_exist( section, "zoom_cam_max_angle" ) )
	{
		zoom_cam_recoil.MaxAngleVert	= _abs( deg2rad( pSettings->r_float( section, "zoom_cam_max_angle" ) ) );
		VERIFY( !fis_zero(zoom_cam_recoil.MaxAngleVert) );
		if ( fis_zero(zoom_cam_recoil.MaxAngleVert) )
		{
			zoom_cam_recoil.MaxAngleVert = EPS;
		}
	}
	if ( pSettings->line_exist( section, "zoom_cam_max_angle_horz" ) )
	{
		zoom_cam_recoil.MaxAngleHorz	= _abs( deg2rad( pSettings->r_float( section, "zoom_cam_max_angle_horz" ) ) ); 
		VERIFY( !fis_zero(zoom_cam_recoil.MaxAngleHorz) );
		if ( fis_zero(zoom_cam_recoil.MaxAngleHorz) )
		{
			zoom_cam_recoil.MaxAngleHorz = EPS;
		}
	}
	if ( pSettings->line_exist( section, "zoom_cam_step_angle_horz" ) )	{
		zoom_cam_recoil.StepAngleHorz	= deg2rad( pSettings->r_float( section, "zoom_cam_step_angle_horz" ) ); 
	}
	if ( pSettings->line_exist( section, "zoom_cam_dispersion_frac" ) )	{
		zoom_cam_recoil.DispersionFrac	= _abs( pSettings->r_float( section, "zoom_cam_dispersion_frac" ) );
	}
	if ( pSettings->line_exist( section, "zoom_cam_rise_time" ) )	{
		zoom_cam_recoil.RiseTime		= _abs( pSettings->r_float( section, "zoom_cam_rise_time" ) );
	}
	if ( pSettings->line_exist( section, "zoom_cam_relax_amount" ) )	{
		zoom_cam_recoil.RelaxAmount		= clampr( pSettings->r_float( section, "zoom_cam_relax_amount" ), 0.0f, 1.0f );
	}
	if ( pSettings->line_exist( section, "zoom_cam_roll_amount" ) )	{
		zoom_cam_recoil.RollAmount		= _abs( deg2rad( pSettings->r_float( section, "zoom_cam_roll_amount" ) ) );
	}
	if ( pSettings->line_exist( section, "zoom_cam_limit_nod" ) )	{
		zoom_cam_recoil.LimitNod		= _abs( pSettings->r_float( section, "zoom_cam_limit_nod" ) );
	}
	if ( pSettings->line_exist( section, "zoom_cam_limit_creep" ) )	{
		zoom_cam_recoil.LimitCreep		= _abs( pSettings->r_float( section, "zoom_cam_limit_creep" ) );
	}
	if ( pSettings->line_exist( section, "zoom_cam_limit_spray" ) )	{
		zoom_cam_recoil.LimitSpray		= _abs( pSettings->r_float( section, "zoom_cam_limit_spray" ) );
	}

	LoadHudRecoil( section );

	m_pdm.m_fPDM_disp_base			= pSettings->r_float( section, "PDM_disp_base"			);
	m_pdm.m_fPDM_disp_vel_factor	= pSettings->r_float( section, "PDM_disp_vel_factor"	);
	m_pdm.m_fPDM_disp_accel_factor	= pSettings->r_float( section, "PDM_disp_accel_factor"	);
	m_pdm.m_fPDM_disp_crouch		= pSettings->r_float( section, "PDM_disp_crouch"		);
	m_pdm.m_fPDM_disp_crouch_no_acc	= pSettings->r_float( section, "PDM_disp_crouch_no_acc" );
	m_crosshair_inertion			= READ_IF_EXISTS(pSettings, r_float, section, "crosshair_inertion",	5.91f);
	m_first_bullet_controller.load	(section);

	fireDispersionConditionFactor = pSettings->r_float(section,"fire_dispersion_condition_factor");
	// GS detector_disp_factor: how much wider the cone gets while a detector is out in the other hand.
	// Absent key = 1 = untouched, so only the sections that opt in are affected (GS ships it on pistols).
	m_fDetectorDispFactor		= READ_IF_EXISTS(pSettings,r_float,section,"detector_disp_factor",1.f);
	misfireProbability			  = pSettings->r_float(section,"misfire_probability");
	misfireConditionK			  = READ_IF_EXISTS(pSettings, r_float, section, "misfire_condition_k",	1.0f);
	// Gunslinger condition-range misfire model (opt-in via misfire_start_condition)
	misfireStartCondition		  = READ_IF_EXISTS(pSettings, r_float, section, "misfire_start_condition", 0.0f);
	misfireEndCondition			  = READ_IF_EXISTS(pSettings, r_float, section, "misfire_end_condition",   0.0f);
	misfireStartProb			  = READ_IF_EXISTS(pSettings, r_float, section, "misfire_start_prob",      0.0f);
	misfireEndProb				  = READ_IF_EXISTS(pSettings, r_float, section, "misfire_end_prob",        0.0f);
	// GS misfire_after_problems_level -- opt-in per weapon here (GS gives every weapon 10 by default)
	m_fMisfireProblemsLevel		  = READ_IF_EXISTS(pSettings, r_float, section, "misfire_after_problems_level", 0.0f);
	conditionDecreasePerShot	  = pSettings->r_float(section,"condition_shot_dec");
	conditionDecreasePerShotQueue = READ_IF_EXISTS(pSettings, r_float, section, "condition_queue_shot_dec", conditionDecreasePerShot);
		
	vLoadedFirePoint	= pSettings->r_fvector3		(section,"fire_point"		);
	
	if(pSettings->line_exist(section,"fire_point2")) 
		vLoadedFirePoint2= pSettings->r_fvector3	(section,"fire_point2");
	else 
		vLoadedFirePoint2= vLoadedFirePoint;

	// hands
	eHandDependence		= EHandDependence(pSettings->r_s32(section,"hand_dependence"));
	m_actor_hand_bone	= READ_IF_EXISTS(pSettings, r_string, section, "actor_hand_bone", "");
	m_actor_hand_scale	= READ_IF_EXISTS(pSettings, r_float,  section, "actor_hand_scale", 1.f);
	m_bIsSingleHanded	= true;
	if (pSettings->line_exist(section, "single_handed"))
		m_bIsSingleHanded	= !!pSettings->r_bool(section, "single_handed");
	// 
	m_fMinRadius		= pSettings->r_float		(section,"min_radius");
	m_fMaxRadius		= pSettings->r_float		(section,"max_radius");


	// информация о возможных апгрейдах и их визуализации в инвентаре
	m_eScopeStatus			 = (ALife::EWeaponAddonStatus)pSettings->r_s32(section,"scope_status");
	m_eSilencerStatus		 = (ALife::EWeaponAddonStatus)pSettings->r_s32(section,"silencer_status");
	m_eGrenadeLauncherStatus = (ALife::EWeaponAddonStatus)pSettings->r_s32(section,"grenade_launcher_status");

	m_zoom_params.m_bZoomEnabled		= !!pSettings->r_bool(section,"zoom_enabled");
	m_zoom_params.m_fZoomRotateTime		= pSettings->r_float(section,"zoom_rotate_time");

	if ( m_eScopeStatus == ALife::eAddonAttachable )
	{
		m_sScopeName = pSettings->r_string(section, "scope_name");

		if (GameConstants::GetUseHQ_Icons())
		{
			m_iScopeX = pSettings->r_s32(section, "scope_x") * 2;
			m_iScopeY = pSettings->r_s32(section, "scope_y") * 2;
		}
		else
		{
			m_iScopeX = pSettings->r_s32(section, "scope_x");
			m_iScopeY = pSettings->r_s32(section, "scope_y");
		}
	}

	// GS multi-scope: `scopes_sect` = comma-separated list of per-weapon scope sections (each carrying its own
	// scope_name/bones/offsets/zoom/lens). When present the weapon accepts ANY of these scope items.
	// Load unconditionally (not gated on scope_status): the ak74's scope slot is enabled by a mechanic UPGRADE
	// that flips scope_status to attachable at runtime, but scopes_sect lives on the base weapon section.
	m_scopes.clear();
	if (pSettings->line_exist(section, "scopes_sect"))
	{
		LPCSTR list = pSettings->r_string(section, "scopes_sect");
		string256 one;
		for (int i = 0, n = _GetItemCount(list); i < n; ++i)
		{
			_GetItem(list, i, one);
			if (one[0])	m_scopes.push_back(one);
		}
	}

	if ( m_eSilencerStatus == ALife::eAddonAttachable )
	{
		m_sSilencerName = pSettings->r_string(section,"silencer_name");

		if (GameConstants::GetUseHQ_Icons())
		{
			m_iSilencerX = pSettings->r_s32(section, "silencer_x") * 2;
			m_iSilencerY = pSettings->r_s32(section, "silencer_y") * 2;
		}
		else
		{
			m_iSilencerX = pSettings->r_s32(section, "silencer_x");
			m_iSilencerY = pSettings->r_s32(section, "silencer_y");
		}
	}

	if ( m_eGrenadeLauncherStatus == ALife::eAddonAttachable )
	{
		m_sGrenadeLauncherName = pSettings->r_string(section,"grenade_launcher_name");

		if (GameConstants::GetUseHQ_Icons())
		{
			m_iGrenadeLauncherX = pSettings->r_s32(section, "grenade_launcher_x") * 2;
			m_iGrenadeLauncherY = pSettings->r_s32(section, "grenade_launcher_y") * 2;
		}
		else
		{
			m_iGrenadeLauncherX = pSettings->r_s32(section, "grenade_launcher_x");
			m_iGrenadeLauncherY = pSettings->r_s32(section, "grenade_launcher_y");
		}
	}

	InitAddons();
	if(pSettings->line_exist(section,"weapon_remove_time"))
		m_dwWeaponRemoveTime = pSettings->r_u32(section,"weapon_remove_time");
	else
		m_dwWeaponRemoveTime = WEAPON_REMOVE_TIME;

	if(pSettings->line_exist(section,"auto_spawn_ammo"))
		m_bAutoSpawnAmmo = pSettings->r_bool(section,"auto_spawn_ammo");
	else
		m_bAutoSpawnAmmo = TRUE;



	m_zoom_params.m_bHideCrosshairInZoom		= true;

	if(pSettings->line_exist(hud_sect, "zoom_hide_crosshair"))
		m_zoom_params.m_bHideCrosshairInZoom = !!pSettings->r_bool(hud_sect, "zoom_hide_crosshair");	

	Fvector			def_dof;
	def_dof.set		(-1,-1,-1);
	m_zoom_params.m_ZoomDof		= READ_IF_EXISTS(pSettings, r_fvector3, section, "zoom_dof", Fvector().set(-1,-1,-1));
	m_zoom_params.m_bZoomDofEnabled	= !def_dof.similar(m_zoom_params.m_ZoomDof);

	// GS ReadZoomDOFVector (ActorDOF.pas:320) keeps the aim DOF in the HUD section as three separate
	// keys over the [gunslinger_base] defaults, not as one vector in the weapon section. Every weapon
	// ported from GS already carries them -- they were simply never read here. They win over
	// `zoom_dof` where present, and their presence alone is enough to turn the aim DOF on.
	const CGamePersistent::SDofDefaults& DD = CGamePersistent::DofDefaults();
	if (pSettings->line_exist(hud_sect,"zoom_dof_near")  ||
		pSettings->line_exist(hud_sect,"zoom_dof_focus") ||
		pSettings->line_exist(hud_sect,"zoom_dof_far"))
	{
		if (!m_zoom_params.m_bZoomDofEnabled)	m_zoom_params.m_ZoomDof = DD.zoom;
		m_zoom_params.m_ZoomDof.x = READ_IF_EXISTS(pSettings,r_float,hud_sect,"zoom_dof_near", m_zoom_params.m_ZoomDof.x);
		m_zoom_params.m_ZoomDof.y = READ_IF_EXISTS(pSettings,r_float,hud_sect,"zoom_dof_focus",m_zoom_params.m_ZoomDof.y);
		m_zoom_params.m_ZoomDof.z = READ_IF_EXISTS(pSettings,r_float,hud_sect,"zoom_dof_far",  m_zoom_params.m_ZoomDof.z);
		m_zoom_params.m_bZoomDofEnabled = true;
	}
	// GS `disable_zoom_dof` (RefreshZoomDOF) -- an explicit opt-out for a weapon that must not blur.
	if (READ_IF_EXISTS(pSettings, r_bool, section, "disable_zoom_dof", FALSE))
		m_zoom_params.m_bZoomDofEnabled = false;
	// ...and the two speeds that make aiming in snappy and coming out slow (3 / 1 by default).
	m_zoom_params.m_fZoomInDofSpeed  = READ_IF_EXISTS(pSettings,r_float,hud_sect,"zoom_in_dof_speed", DD.speed_in);
	m_zoom_params.m_fZoomOutDofSpeed = READ_IF_EXISTS(pSettings,r_float,hud_sect,"zoom_out_dof_speed",DD.speed_out);

	// GS ReadLensDOFVector: the DOF used when aiming through a 3D PiP scope. GS's shipped values put
	// the focus at ~1m with the far plane at 2m, so the world around the scope body blurs while the
	// magnified image inside the lens (drawn at HUD depth) stays sharp.
	m_zoom_params.m_LensDof		= DD.zoom;
	m_zoom_params.m_LensDof.x	= READ_IF_EXISTS(pSettings,r_float,hud_sect,"lens_dof_near", m_zoom_params.m_LensDof.x);
	m_zoom_params.m_LensDof.y	= READ_IF_EXISTS(pSettings,r_float,hud_sect,"lens_dof_focus",m_zoom_params.m_LensDof.y);
	m_zoom_params.m_LensDof.z	= READ_IF_EXISTS(pSettings,r_float,hud_sect,"lens_dof_far",  m_zoom_params.m_LensDof.z);


	m_bHasTracers			= READ_IF_EXISTS(pSettings, r_bool, section, "tracers", true);
	m_u8TracerColorID		= READ_IF_EXISTS(pSettings, r_u8, section, "tracers_color_ID", u8(-1));

	string256						temp;
	for (int i=egdNovice; i<egdCount; ++i) 
	{
		strconcat					(sizeof(temp),temp,"hit_probability_",get_token_name(difficulty_type_token,i));
		m_hit_probability[i]		= READ_IF_EXISTS(pSettings,r_float,section,temp,1.f);
	}

	// Added by Axel, to enable optional condition use on any item
	m_flags.set(FUsingCondition, READ_IF_EXISTS(pSettings, r_bool, section, "use_condition", true));

	LoadLaserParams();
	LoadFlashlightParams();
}

// Read the laser designator params from the weapon's laser_params_section (if any). Installing it is
// normally the upgrade's job (laser_installed on the upgrade section, WeaponUpgrade.cpp) -- but a weapon
// can carry the designator PERMANENTLY, with no node to install: GS does that by giving the weapon
// section the [red_laser] parent (the P90). So `laser_installed` is honoured on the weapon section too;
// without this the module is on the model, the bone is visible, and the toggle key does nothing.
void CWeapon::LoadLaserParams()
{
	m_bLaserInstalled	= !!READ_IF_EXISTS(pSettings, r_bool, cNameSect().c_str(), "laser_installed", FALSE);
	m_sLaserBone		= NULL;
	m_LaserParticles.clear	();
	m_sLaserStopBones	= NULL;
	m_LaserSwitchDist.clear	();
	m_iLaserParticleIdx	= -1;
	m_vLaserOffset.set	(0.f,0.f,0.f);
	m_fLaserCosHudTreshold	= _cos(deg2rad(10.f));
	m_fLaserHudRecalcKoef	= 1.0f;
	m_bLaserCorrection		= TRUE;
	m_LaserBeam.Load		(NULL);
	m_vLaserBeamOffset.set	(0.f,0.f,0.f);
	LPCSTR wsect = cNameSect().c_str();
	m_fLaserDisablingLevel		= READ_IF_EXISTS(pSettings, r_float, "gwr_blowout", "laser_disabling_level", 8.f);
	m_bLaserDotOffInGL			= !!READ_IF_EXISTS(pSettings, r_bool, wsect, "disable_laserdot_when_gl_enabled", FALSE);
	m_dwLaserSwitchTimeToGL		= READ_IF_EXISTS(pSettings, r_u32, wsect, "laser_switch_time_to_gl", 500);
	m_dwLaserSwitchTimeFromGL	= READ_IF_EXISTS(pSettings, r_u32, wsect, "laser_switch_time_from_gl", 700);
	if (!pSettings->line_exist(wsect, "laser_params_section"))	return;
	LPCSTR lp = pSettings->r_string(wsect, "laser_params_section");
	if (!lp || !lp[0] || !pSettings->section_exist(lp))			return;
	// volumetric beam: its look lives in a shared section (red/green...), only the emitter spot is per weapon.
	// The dot's own origin (laserdot_attach_offset_*) is pulled far back along the bone for the trace, so
	// the beam does not use it -- it starts at the bone itself unless laser_beam_attach_offset moves it.
	m_LaserBeam.Load		(READ_IF_EXISTS(pSettings, r_string, lp, "laser_beam_section", NULL));
	m_vLaserBeamOffset		= READ_IF_EXISTS(pSettings, r_fvector3, lp, "laser_beam_attach_offset", Fvector().set(0.f,0.f,0.f));

	if (pSettings->line_exist(lp, "laserdot_attach_bone"))	m_sLaserBone = pSettings->r_string(lp, "laserdot_attach_bone");
	// GS laser_ray_bones: the visible beam bones (e.g. "line, line2"). Shown with the dot, hidden when the
	// dot is suppressed (GS ProcessLaserdot SetWeaponMultipleBonesStatus(ray_bones, ...)). Statically shown by
	// the laser upgrade's show_bones; UpdateLaserDot takes over their visibility while the laser is enabled.
	if (pSettings->line_exist(lp, "laser_ray_bones"))		m_sLaserRayBones = pSettings->r_string(lp, "laser_ray_bones");
	if (pSettings->line_exist(lp, "laser_stop_bones"))		m_sLaserStopBones = pSettings->r_string(lp, "laser_stop_bones");
	// distance-switched dot: laserdot_particle_0 (default) + _1,_2,... each swapped in at laserdot_dist_<i>
	for (int i = 0; ; ++i)
	{
		string64 k;		xr_sprintf(k, "laserdot_particle_%d", i);
		if (!pSettings->line_exist(lp, k))	break;
		m_LaserParticles.push_back(pSettings->r_string(lp, k));
		if (i > 0)
		{
			string64 dk;	xr_sprintf(dk, "laserdot_dist_%d", i);
			m_LaserSwitchDist.push_back(READ_IF_EXISTS(pSettings, r_float, lp, dk, 0.f));
		}
	}
	m_vLaserOffset.x = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_attach_offset_x", 0.f);
	m_vLaserOffset.y = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_attach_offset_y", 0.f);
	m_vLaserOffset.z = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_attach_offset_z", 0.f);
	// world-model origin (GS WeaponAdditionalBuffer.pas:1291): used when there's no HUD item to hang the
	// dot off, so it's cast from the weapon's own transform instead of the hud bone.
	m_vLaserWorldOffset.x = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_world_attach_offset_x", 0.f);
	m_vLaserWorldOffset.y = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_world_attach_offset_y", 0.f);
	m_vLaserWorldOffset.z = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_world_attach_offset_z", 0.f);
	// camera-pull remap curve (GS laserdot correction): the dot is drawn at a compressed distance in front
	// of the camera so it never z-clips into surfaces and keeps a consistent screen size.
	m_LaserScaleDist.clear();	m_LaserScaleMul.clear();
	int nd = READ_IF_EXISTS(pSettings, r_s32, lp, "laserdot_dists_count", 0);
	for (int i = 1; i <= nd; ++i)
	{
		string64 tk, sk;	xr_sprintf(tk, "laserdot_dist_treshold_%d", i);	xr_sprintf(sk, "laserdot_dist_scale_%d", i);
		m_LaserScaleDist.push_back(READ_IF_EXISTS(pSettings, r_float, lp, tk, 0.f));
		m_LaserScaleMul.push_back (READ_IF_EXISTS(pSettings, r_float, lp, sk, 1.f));
	}
	// GS mode switch (there it's the laserdot_correction console cmd, on in every GS rspec preset)
	m_bLaserCorrection = READ_IF_EXISTS(pSettings, r_bool, lp, "laserdot_correction", TRUE);
	// world->hud POSITION reprojection strength for the real-depth (correction=off) dot, so it converges onto the
	// `line` bone on screen instead of sitting off it (IX-Ray renders the HUD weapon with a narrower psHUD_FOV
	// projection than the world). 0 = raw world position (old behavior), 1 = full GS cos-ratio. Tune per weapon.
	m_fLaserHudPointKoef = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_hud_point_koef", 1.0f);
	// boresight distance: aim the hip ray so the dot lands on screen center at this range (0 = off, use bone dir).
	m_fLaserZeroDist = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_zero_dist", 0.f);
	// how far up the ray the real-depth dot sits (GS 0.85 = 15% in front of the surface; 1.0 = on the object).
	m_fLaserSurfacePull = READ_IF_EXISTS(pSettings, r_float, lp, "laserdot_surface_pull", 0.85f);
	// GS reads laserdot_hud_treshold (degrees, default 10) from the weapon's HUD section: when the laser
	// direction deviates from the camera by more than this, the 1st-person dot is HIDDEN (GS stops the
	// particle instead of switching it to a HUD render -- WeaponAdditionalBuffer.pas PlayLaserdotParticle).
	if (hud_sect.size())
	{
		m_fLaserCosHudTreshold = _cos(deg2rad(READ_IF_EXISTS(pSettings, r_float, hud_sect, "laserdot_hud_treshold", 10.f)));
		m_fLaserHudRecalcKoef  = READ_IF_EXISTS(pSettings, r_float, hud_sect, "hud_recalc_koef", 1.0f);
	}
}

void CWeapon::StopLaserDot()
{
	if (m_pLaserDot)	CParticlesObject::Destroy(m_pLaserDot);
	m_LaserBeam.LightOff();		// the procedural dot's surface light goes with the dot
}

// The collimator's reticle failing (UpdateCollimatorGlitch), two ways.
//
// An emission (GS WeaponUpdate.pas ~952, there the P90's alone): the reticle's electronics flicker out with a
// probability that ramps with the electronics-problems level -- level / collimator_problems_level (from the
// optic's section, the addon's or the weapon's; else [gwr_blowout] collimator_disabling_level, default 6; 0 =
// immune), solid off from that level on, back as the level falls after the surge. GS hid the reticle bones
// anew every frame; here each lit/out spell is held 30..90 ms, so it flickers the same at any frame rate.
// Every collimator: the shader reticle and the model one alike go through CollimatorPower.
//
// Wear (collimator_wear, CollimatorWear): the reticle dims with the weapon's condition, and below its flicker
// threshold it behaves like a failing lamp -- a level it holds for a while, now and then a dip (a sharp drop
// that stutters back up), a flare (a quick jump up, sagging back), and after either a new level a little off
// the old. The worse the condition, the more often and the deeper (CollimatorWearFlicker).
bool CWeapon::CollimatorWear(Fvector& w) const
{
	shared_str sect = CollimatorParamSection("collimator_wear");
	if (!sect.size())	return false;
	w = pSettings->r_fvector3(*sect, "collimator_wear");
	clamp(w.x, 0.f, 1.f);
	clamp(w.y, 0.f, 1.f);
	clamp(w.z, 0.f, 1.f);
	return true;
}

float CWeapon::CollimatorWearFlicker(float dt, float s)
{
	// the jumps' size: as given just under the threshold, half as large again at condition 0
	const float A = 1.f + 0.5f * s;

	// the level it holds drifts back toward the lamp's own over ~10 s
	m_collim_flk_base	+= (1.f - m_collim_flk_base) * _min(1.f, dt * 0.1f);

	float mod = 1.f;
	if (m_collim_flk_kind)
	{
		m_collim_flk_t	+= dt;
		const float u	= m_collim_flk_t / m_collim_flk_len;
		if (u >= 1.f)
		{
			// over -- and as often as not it settles at another level
			if (::Random.randF() < 0.5f)
				m_collim_flk_base = m_collim_flk_base + ::Random.randF(-0.12f, 0.06f) * (0.5f + s) * A;
			clamp(m_collim_flk_base, 0.55f, 1.1f);
			m_collim_flk_kind = 0;
		}
		else if (1 == m_collim_flk_kind)
		{
			// a dip: down at once, stuttering back up
			m_collim_flk_noise_t -= dt;
			if (m_collim_flk_noise_t <= 0.f)
			{
				m_collim_flk_noise		= ::Random.randF(-0.1f, 0.1f) * (0.5f + s) * A;
				m_collim_flk_noise_t	= ::Random.randF(0.02f, 0.05f);
			}
			mod = 1.f - m_collim_flk_amp * _sqrt(1.f - u) + m_collim_flk_noise * (1.f - u);
		}
		else
		{
			// a flare: up quickly, sagging back
			mod = 1.f + m_collim_flk_amp * ((u < 0.15f) ? (u / 0.15f) : _sqr(1.f - (u - 0.15f) / 0.85f));
		}
	}
	else
	{
		m_collim_flk_next -= dt;
		if (m_collim_flk_next <= 0.f)
		{
			// the next jump: 0.3 a second just under the threshold, 2 a second at condition 0
			const float rate	= 0.3f + 1.7f * s;
			m_collim_flk_next	= -logf(_max(::Random.randF(), 0.01f)) / rate;	// exponential: no rhythm to it
			const float r		= ::Random.randF();
			if (r < 0.55f)
			{
				m_collim_flk_kind	= 1;
				m_collim_flk_len	= ::Random.randF(0.15f, 0.5f);
				m_collim_flk_amp	= _min(0.9f, ::Random.randF(0.25f, 0.5f) * (0.6f + 0.4f * s) * A);
				m_collim_flk_noise	= 0.f;
				m_collim_flk_noise_t= 0.f;
			}
			else if (r < 0.8f)
			{
				m_collim_flk_kind	= 2;
				m_collim_flk_len	= ::Random.randF(0.2f, 0.6f);
				m_collim_flk_amp	= ::Random.randF(0.15f, 0.35f) * A;
			}
			else
			{
				// only a new level
				m_collim_flk_base	+= ::Random.randF(-0.12f, 0.08f) * (0.5f + s) * A;
				clamp(m_collim_flk_base, 0.55f, 1.1f);
			}
			m_collim_flk_t		= 0.f;
		}
	}
	return _max(0.f, m_collim_flk_base * mod);
}

void CWeapon::UpdateCollimatorGlitch()
{
	const float dt = Device.fTimeDelta;

	// the emission
	extern float g_electronics_problems;
	float lvl = READ_IF_EXISTS(pSettings, r_float, "gwr_blowout", "collimator_disabling_level", 6.f);
	shared_str sl = CollimatorParamSection("collimator_problems_level");
	if (sl.size())	lvl = pSettings->r_float(*sl, "collimator_problems_level");
	if (lvl > 0.f && g_electronics_problems > 0.f)
	{
		m_collim_emis_hold -= dt;
		if (m_collim_emis_hold <= 0.f)
		{
			const float prob	= (g_electronics_problems >= lvl) ? 1.f : (g_electronics_problems / lvl);
			m_collim_emis_on	= ::Random.randF() >= prob;
			m_collim_emis_hold	= ::Random.randF(0.03f, 0.09f);
		}
	}
	else
	{
		m_collim_emis_on	= true;
		m_collim_emis_hold	= 0.f;
	}

	// the wear
	float wear = 1.f;
	Fvector w;
	if (CollimatorWear(w))
	{
		const float c	= GetCondition();
		const float k	= (w.x > EPS) ? _min(1.f, c / w.x) : 1.f;
		wear			= w.y + (1.f - w.y) * k;
		if (c < w.z)	wear *= CollimatorWearFlicker(dt, 1.f - c / _max(w.z, EPS));
		else			{ m_collim_flk_kind = 0; m_collim_flk_base = 1.f; }
	}
	m_collim_power = m_collim_emis_on ? wear : 0.f;

	// GS hide_collimator_sights_in_alter_zoom: the alter pose looks over/through the BACKUP sights, so the
	// red-dot housing's reticle (collimator_sights_bones, the optic's section or the weapon's -- a built-in
	// collimator like the P90's) is taken off the model for as long as that pose is held.
	shared_str scope = IsScopeAttached() ? GetCurrentScopeSection() : shared_str();
	LPCSTR bones = (scope.size() && pSettings->line_exist(*scope, "collimator_sights_bones"))
					? pSettings->r_string(*scope, "collimator_sights_bones")
					: (pSettings->line_exist(cNameSect(), "collimator_sights_bones")
						? pSettings->r_string(cNameSect(), "collimator_sights_bones") : nullptr);
	if (!bones || !bones[0])	return;

	attachable_hud_item* hi = GetHUDmode() ? HudItemData() : nullptr;
	if (!hi || !hi->m_model)	return;

	const BOOL show = !(AlterZoomBlend() > 0.5f
		&& READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "hide_collimator_sights_in_alter_zoom", FALSE));
	gwr_SetWorldBonesCSV(hi->m_model, bones, show);
}

// The emission's electronics problems glitch the laser the way they glitch the collimator
// (UpdateCollimatorGlitch): from the first sign of the surge it drops out at random, every 30..90 ms it
// re-rolls with a chance of being off = level / laser_disabling_level, and at or past that level it is
// off for good until the surge ebbs. Rolled ONCE a frame -- the dot, both beams and both models ask
// within the same frame and have to go out together, not each on its own dice.
bool CWeapon::LaserSurgeOff() const
{
	extern float g_electronics_problems;	// ActorInput.cpp -- ramped by the surge
	if (m_dwLaserEmisFrame != Device.dwFrame)
	{
		m_dwLaserEmisFrame	= Device.dwFrame;
		const float lvl		= m_fLaserDisablingLevel;
		if (lvl > 0.f && g_electronics_problems > 0.f)
		{
			m_fLaserEmisHold	-= Device.fTimeDelta;
			if (m_fLaserEmisHold <= 0.f)
			{
				const float prob	= (g_electronics_problems >= lvl) ? 1.f : (g_electronics_problems / lvl);
				m_bLaserEmisOn		= ::Random.randF() >= prob;
				m_fLaserEmisHold	= ::Random.randF(0.03f, 0.09f);
			}
		}
		else
		{
			m_bLaserEmisOn		= true;
			m_fLaserEmisHold	= 0.f;
		}
	}
	return !m_bLaserEmisOn;
}

void CWeapon::ScheduleLaserToggle(bool e, u32 delay_ms)
{
	if (!delay_ms)	{ m_bLaserEnabled = e; m_dwLaserToggleAt = 0; return; }
	m_bLaserPendingState	= e;
	m_dwLaserToggleAt		= Device.dwTimeGlobal + delay_ms;
}

// GS TraceAsView (RayPick.pas): the laser ray uses CHudTarget's pick_trace_callback semantics -- static
// geometry whose material is vision-transparent (glass, foliage, nets: fVisTransparencyFactor keeps the
// accumulated power above 0.4) does NOT stop the ray, so the dot lands on what's visible BEHIND the alpha
// surface. Dynamic objects always stop it.
struct SLaserPickParam
{
	collide::rq_result	RQ;
	float				power;
};
ICF static BOOL laser_trace_callback(collide::rq_result& result, LPVOID params)
{
	SLaserPickParam* pp = (SLaserPickParam*)params;
	if (result.O)
	{
		pp->RQ = result;
		return FALSE;
	}
	CDB::TRI* T		= Level().ObjectSpace.GetStaticTris() + result.element;
	SGameMtl* mtl	= GMLib.GetMaterialByIdx(T->material);
	pp->power		*= mtl->fVisTransparencyFactor;
	if (pp->power > 0.4f)
		return TRUE;
	pp->RQ = result;
	return FALSE;
}

float CWeapon::TraceLaserAsView(const Fvector& pos, const Fvector& dir, float range, CObject* ignore)
{
	// NO OPT_CULL here (unlike CHudTarget and every other pick in the engine): with backface
	// culling the ray ignores any triangle whose winding faces away, so on level geometry built
	// single-sided the dot SHOOTS THROUGH the wall and lands on whatever is behind it -- visible
	// from the other side, where the same triangles face you, it works. A laser reflects off the
	// first surface it meets regardless of winding. Safe for the "see through glass/foliage"
	// behaviour below: _RayQuery r_sort()s the hits, so the callback still walks them nearest
	// first and stops at the first one that is not vision-transparent.
	collide::ray_defs RD(pos, dir, range, 0, collide::rqtBoth);
	if (fis_zero(RD.dir.square_magnitude()))	return range;
	SLaserPickParam pp;
	pp.RQ.set(NULL, range, -1);
	pp.power = 1.0f;
	static collide::rq_results RQR;
	RQR.r_clear();
	Level().ObjectSpace.RayQuery(RQR, RD, laser_trace_callback, &pp, NULL, ignore);
	return pp.RQ.range;
}

extern ENGINE_API float psHUD_FOV;	// hud fov as a fraction of the world fov

// GS ActorUtils.pas:3046 CorrectPointFromWorldToHud -- commented out in GS because CoP renders the HUD weapon at
// ~world FOV, so a world particle at a bone's true world position already lines up with the on-screen weapon.
// IX-Ray renders the HUD weapon with the NARROWER psHUD_FOV*fFOV projection (rmNear), so a world-rendered dot at
// the `line` bone's world position lands OFF the visible emitter -- and never converges onto it as you near a wall
// (the flashlight is immune: it's diffuse world lighting, not a sharp sprite). This remaps a world point P so that,
// rendered in the WORLD projection, it appears where the HUD projection would show P: keep the along-view-axis
// distance (depth/occlusion unchanged), scale only the camera-perpendicular (screen-plane) offset by the FOV cos
// ratio. koef scales the effect (0 = raw world pos, 1 = full ratio) for per-weapon live tuning.
static void LaserCorrectPointWorldToHud(Fvector& p, float koef)
{
	if (koef <= EPS_L)	return;
	const Fvector& cpos = Device.vCameraPosition;
	const Fvector& cdir = Device.vCameraDirection;			// normalized view axis
	Fvector v;		v.sub(p, cpos);							// camera -> point
	float along = v.dotproduct(cdir);						// signed depth along the view axis
	if (along <= EPS_L)	return;								// behind camera: leave it
	Fvector par;	par.mul(cdir, along);					// parallel (depth) component -- preserved
	Fvector perp;	perp.sub(v, par);						// perpendicular (screen-plane) component
	// HUD is drawn with fov = psHUD_FOV*fFOV (narrower). cos(hud)/cos(world) > 1 pushes the point further off the
	// view axis so the world sprite appears where the magnified HUD weapon draws the bone.
	float ratio = _cos(deg2rad(0.5f*psHUD_FOV*Device.fFOV_HUD)) / _cos(deg2rad(0.5f*Device.fFOV));
	float s = 1.f + (ratio - 1.f) * koef;
	perp.mul(s);
	p.add(cpos, par);	p.add(perp);
}

// Ray-cast from the laser bone (HUD model) and place the dot particle at the hit point (GS ProcessLaserdot,
// 1st-person branch): actor's active weapon, aim-blend to the crosshair when zoomed, hud-fov dir correction
// at hip, alpha-transparent trace, camera-pull correction (laserdot_correction) or real-depth mode.
void CWeapon::UpdateLaserDot()
{
	// pending toggle from the anm_laser_on/off gesture (the beam flips at lock_time_start like GS)
	if (m_dwLaserToggleAt && Device.dwTimeGlobal >= m_dwLaserToggleAt)
	{
		m_bLaserEnabled		= m_bLaserPendingState;
		m_dwLaserToggleAt	= 0;
	}
	if (!m_bLaserInstalled || !m_bLaserEnabled || m_LaserParticles.empty() || !m_sLaserBone.size())	{ StopLaserDot(); return; }
	// Control taken away -- a scripted cutscene (level.disable_input) or the intro's osoznanie talk.
	// These lights hang off the HUD item transform, which is rebuilt from the camera every frame, so a
	// fly-through drags the beam along and sweeps the level from wherever the camera went. Nobody is
	// holding a weapon at that point. This is the same decision the self-shadow and the first-person
	// legs already make, and it is made in ONE place -- CActor::UpdateCL -- so read the result rather
	// than testing the game state a third time; the 500 ms tail comes with it. m_bFlashEnabled is left
	// alone, so the light comes back by itself when the scene ends.
	if (g_pGamePersistent && g_pGamePersistent->m_bSuppressActorShadow)	{ StopLaserDot(); return; }
	// GS ProcessLaserdot (WeaponUpdate.pas ~127): during an emission the laser DOT is suppressed while the
	// actor's electronics-problems level is high -- the laser stays ENABLED (m_bLaserEnabled untouched), only
	// the projected dot is hidden, so it returns by itself after the surge. Solid off at the peak (prob=1
	// while the surge is still ramping/active), flickers on the way down. GS gates this on a per-weapon
	// `laser_problems_level` (default 0 = never); here `[gwr_blowout] laser_disabling_level` does it globally.
	{
		// GS ProcessLaserdot: during an emission the laser DOT is suppressed while the electronics-problems
		// level is high (the laser stays enabled; the dot returns after). The BEAM bones (line, line2) are
		// hidden in lockstep by CWeaponMagazined::gwr_UpdateBones, which runs every frame and is the bone
		// authority -- doing it here loses, because that re-applies the upgrade's show_bones each frame.
		// (StopLaserDot also puts out the procedural dot's light; the volumetric beam and dot are simply not
		// published this frame, so the renderer has nothing to draw)
		if (LaserSurgeOff())	{ StopLaserDot(); return; }
	}
	// GS disable_laserdot_when_gl_enabled (WeaponUpdate.pas): with the GL raised, stop the projected dot (the
	// far dot is what made the beam read as reaching the target -> without it the laser looks like a short stub,
	// "линия короче"). GS times the dot to the raise/lower anim, not instantly: it stays through the FIRST
	// laser_switch_time_to_gl ms of the switch-to-GL anim, then hides; on the way back it reappears only in the
	// LAST laser_switch_time_from_gl ms. m_dwGLSwitch* is the switch window (PlayAnimModeSwitch).
	// R1/R2 only: there the mesh beam is separate and stays lit through this. The volumetric beam and its dot
	// are published further down, so returning here would put the whole laser out; they stop on the raised
	// sight by themselves instead (laser_stop_bones).
	if (m_bLaserDotOffInGL && !m_LaserBeam.enabled)
	{
		const bool switching = (m_dwGLSwitchEndTm && Device.dwTimeGlobal < m_dwGLSwitchEndTm);
		if (switching)
		{
			if (IsGrenadeMode())	// raising the GL: keep the dot for to_gl ms, then drop it
			{
				if (Device.dwTimeGlobal - m_dwGLSwitchStartTm > m_dwLaserSwitchTimeToGL)	{ StopLaserDot(); return; }
			}
			else					// lowering the GL: dot stays off until the last from_gl ms of the anim
			{
				if (m_dwGLSwitchEndTm - Device.dwTimeGlobal > m_dwLaserSwitchTimeFromGL)	{ StopLaserDot(); return; }
			}
		}
		else if (IsGrenadeMode())	{ StopLaserDot(); return; }	// fully in GL: dot off
	}
	// ---- WORLD branch (GS WeaponUpdate.pas:200) ----
	// No hud item to hang the dot off: cast the ray from the weapon's OWN transform +
	// laserdot_world_attach_offset_* instead of the hud bone, and place the dot at the real hit -- none of
	// the 1st-person work (zoom blend, hud-fov widening, camera-pull) applies here.
	// Exactly as GS gates it: ONLY the actor's own ACTIVE weapon. A dropped weapon or one in an NPC's hands
	// gets no dot at all (GS's trailing `else` is StopLaserdotParticle), even with the laser installed and on.
	attachable_hud_item* hi = GetHUDmode() ? HudItemData() : nullptr;
	if (!hi || !hi->m_model)
	{
		CObject* owner = H_Parent();
		bool actor_active = false;
		if (owner && owner == Level().CurrentEntity())
			if (CInventoryOwner* io = smart_cast<CInventoryOwner*>(owner))
				actor_active = (io->inventory().ActiveItem() == (CInventoryItem*)this);
		if (!actor_active)														{ StopLaserDot(); return; }

		const Fmatrix& X = XFORM();
		Fvector wpos;	X.transform_tiny(wpos, m_vLaserWorldOffset);
		Fvector wdir;	wdir.set(X.k);	wdir.normalize_safe();
		if (!_valid(wpos) || !_valid(wdir))										{ StopLaserDot(); return; }
		float wdist = TraceLaserAsView(wpos, wdir, 200.0f, smart_cast<CObject*>(this)) * 0.99f;
		Fvector wdot;	wdot.mad(wpos, wdir, wdist);
		if (m_LaserBeam.enabled)
		{
			// the beam leaves where the world model's own mesh beam does (falls back to the dot's origin)
			Fvector bfrom = wpos;
			Fvector baxis = wdir;
			IKinematics* WK = smart_cast<IKinematics*>(Visual());
			if (WK && m_LaserBeam.world.Update(WK, m_sLaserRayBones.size() ? m_sLaserRayBones.c_str() : m_sLaserBone.c_str(), m_sLaserBone.c_str()))
			{
				Fmatrix rf;	rf.mul_43(X, WK->LL_GetTransform(m_LaserBeam.world.ref_bone));
				rf.transform_tiny(bfrom, m_LaserBeam.world.pos);
				rf.transform_dir(baxis, m_LaserBeam.world.dir);
				baxis.normalize_safe();
			}
			float stop = LASER_BEAM_GUN_RANGE;
			if (LaserBeam_PickBones(WK, X, m_sLaserStopBones.c_str(), bfrom, baxis, stop))
			{
				Fvector hit;	hit.mad(bfrom, baxis, stop);
				m_LaserBeam.Publish(bfrom, baxis, hit, true, true, hit);
				if (m_pLaserDot)	CParticlesObject::Destroy(m_pLaserDot);
				return;
			}
			m_LaserBeam.Publish(bfrom, baxis, wdot, wdist < 197.f, wdist < 197.f, wdot);	// wdist is already *0.99
		}
		PlaceLaserDot(wdot, 0);
		return;
	}

	IKinematics* K = hi->m_model;
	u16 bid = K->LL_BoneID(m_sLaserBone);
	if (bid == BI_NONE)															{ StopLaserDot(); return; }

	// The volumetric beam's emitter and axis, read off the model's own mesh beam (SLaserEmitter). It also
	// keeps the dot working when that bone is hidden (laser_beam_hide_mesh): the skeleton stops
	// recalculating a hidden bone, so its pose is rebuilt from the device bone it hangs off instead.
	// The gun is not in the picture: a 3D lens frame (the world drawn again at the optic's power, CActor::OnHUDDraw)
	// or the flat 2D scope, which hides the hud model altogether (need_renderable). Seen through either, the
	// beam would start in the air.
	const bool no_gun = (g_pGamePersistent && g_pGamePersistent->m_bLensFrameNow) || !need_renderable();
	const bool em_ok = m_LaserBeam.enabled
		&& m_LaserBeam.hud.Update(K, m_sLaserRayBones.size() ? m_sLaserRayBones.c_str() : m_sLaserBone.c_str(), m_sLaserBone.c_str());
	Fmatrix ref_full;
	if (em_ok)	ref_full.mul_43(hi->m_item_transform, K->LL_GetTransform(m_LaserBeam.hud.ref_bone));

	// laser bone -> world (same construction as the fire point): item_transform * bone_local
	Fmatrix full;
	if (em_ok && !K->LL_GetBoneVisible(bid))	full.mul_43(ref_full, m_LaserBeam.hud.attach_rel);
	else										full.mul_43(hi->m_item_transform, K->LL_GetTransform(bid));
	Fvector pos;	full.transform_tiny(pos, m_vLaserOffset);
	Fvector beam_from, beam_dir;	// the volumetric beam's start and axis (hud space)
	if (em_ok)
	{
		Fvector lp;	lp.add(m_LaserBeam.hud.pos, m_vLaserBeamOffset);
		ref_full.transform_tiny	(beam_from, lp);
		ref_full.transform_dir	(beam_dir, m_LaserBeam.hud.dir);
	}
	else
	{
		full.transform_tiny		(beam_from, m_vLaserBeamOffset);
		beam_dir.set			(full.k);
	}
	beam_dir.normalize_safe();
	Fvector dir;	dir.set(full.k);	dir.normalize_safe();
	if (!_valid(pos) || !_valid(dir))											{ StopLaserDot(); return; }

	// Part of the gun standing in the beam's way (laser_stop_bones: the launcher's leaf sight, which comes up
	// right in front of the emitter) or the hands passing through it (the left hand raising that leaf, a
	// thumb on the LAM's switch): the beam ends on it and the dot sits there. Tested against the models'
	// posed triangles, so it follows the animation -- the beam is cut when the leaf actually swings into it
	// while the launcher is being raised, and freed when it folds away. This comes before all the ray work
	// below, none of which applies to a point on the gun. The hud->world fix keeps depth, so the procedural
	// dot lands on the pixels of what it hit; the particle dot is drawn with the world, behind the HUD
	// models, so it goes.
	if (m_LaserBeam.enabled)
	{
		float stop			= LASER_BEAM_GUN_RANGE;
		bool blocked		= LaserBeam_PickBones(K, hi->m_item_transform, m_sLaserStopBones.c_str(), beam_from, beam_dir, stop);
		if (hi->m_parent->pick_hands(beam_from, beam_dir, stop))	blocked = true;
		if (blocked)
		{
			// a lens frame or the 2D scope has neither the gun nor the hands in it: what the beam stops on is
			// not in the picture, so neither is the beam (the dot's light is left as the last frame put it)
			if (no_gun)
			{
				if (m_pLaserDot)	CParticlesObject::Destroy(m_pLaserDot);
				return;
			}
			Fvector hit;	hit.mad(beam_from, beam_dir, stop);
			LaserBeam_HudPointToWorld	(hit);
			LaserBeam_HudPointToWorld	(beam_from);
			LaserBeam_HudDirToWorld		(beam_dir);
			m_LaserBeam.Publish			(beam_from, beam_dir, hit, true, true, hit);
			if (m_pLaserDot)	CParticlesObject::Destroy(m_pLaserDot);
			return;
		}
	}

	// GS ProcessLaserdot 1st-person ray setup (WeaponUpdate.pas:153-177). Note GS's condition:
	// `if (IsAimNow or IsHolderInAimState) and (not IsGrenadeMode)` -- aiming the GRENADE LAUNCHER
	// does NOT pull the dot to the crosshair, because the sight you are looking through is the GL's,
	// not the weapon's; the dot keeps coming off the emitter like it does from the hip.
	// Hip and aim used to be an if/else on IsZoomed(), so every difference between them switched in ONE
	// frame and the dot visibly jumped as ADS began (user: "точка резко снапится"). m_fZoomRotationFactor
	// already ramps 0..1 over zoom_rotate_time in BOTH directions, so use it as a blend weight everywhere
	// instead of a boolean: at 0 this is exactly the old hip path, at 1 exactly the old aim path.
	// GS keeps the hip ray while the GRENADE LAUNCHER is up (the sight in use is the GL's), so aim_k is
	// forced to 0 there.
	float aim_k = IsGrenadeMode() ? 0.f : GetZoomRotationFactor();
	clamp(aim_k, 0.f, 1.f);
	const bool aim_ray = (aim_k >= 1.f);
	{
		Fvector cd;	cd.set(Device.vCameraDirection);

		// hip: CorrectDirFromWorldToHud -- the hud model is rendered with the narrower hud projection, so
		// the world-space ray's deviation from the camera must be widened by hud_recalc_koef*fov/hud_fov
		// for the dot to land where the beam visually points (psHUD_FOV is the hud/world fov fraction)
		const float m = m_fLaserHudRecalcKoef / psHUD_FOV;
		Fvector dir_hip;	dir_hip.sub(dir, cd);	dir_hip.mul(m);	dir_hip.add(cd);	dir_hip.normalize_safe();

		// aiming: blend the ray origin/direction from the laser bone toward the camera by the zoom factor,
		// so the dot converges exactly onto the crosshair at full ADS (dir/pos = cam + (cam-bone)*(f-1))
		const float f1 = aim_k - 1.f;
		Fvector t, dir_aim;
		t.sub(cd, dir);							t.mul(f1);
		dir_aim.add(cd, t);						dir_aim.normalize_safe();
		t.sub(Device.vCameraPosition, pos);		t.mul(f1);
		pos.add(Device.vCameraPosition, t);		// continuous already: f1 = -1 at hip gives the bone position

		dir.lerp(dir_hip, dir_aim, aim_k);		dir.normalize_safe();
		// (parallax zero is applied to the DOT position below, not the dir, so the gun sway is preserved)
	}

	// GS hud_treshold (laserdot_hud_treshold, GS base.ltx sets 90 = hide only when the laser points away
	// from the camera): GS stops the 1st-person dot instead of switching it to a HUD render
	if (Device.vCameraDirection.dotproduct(dir) < m_fLaserCosHudTreshold)		{ StopLaserDot(); return; }

	CObject* ignore = smart_cast<CObject*>(H_Parent());
	// GS: dist = TraceAsView(...)*0.99 -- alpha-transparent statics don't stop the ray
	float dist = TraceLaserAsView(pos, dir, 200.0f, ignore) * 0.99f;
	const bool beam_hit = dist < 197.f;	// else the ray ran out of range (dist is already *0.99: 198 = nothing hit)


	// GS's two modes (laserdot_correction on/off). OFF = the dot is drawn at (near) its REAL distance,
	// pulled 15% up the ray so the sprite clears the surface it lands on; real depth means the z-test
	// handles everything physically: the rmNear-squashed HUD hands/weapon always occlude it, bush leaves
	// occlude per-pixel (the dot shows through the gaps), glass tints it, walls cut it hard. Apparent size
	// is kept by switching laserdot_particle_0..N at laserdot_dist_1..N.
	const bool corr = m_bLaserCorrection && !m_LaserScaleDist.empty();
	// GS pulls the real-depth dot 15% up the ray off the surface (dist*=0.85). Combined with our z=-0.6 origin
	// pull-back that lands the dot noticeably in FRONT of the wall (closer to camera => the sprite looks bigger
	// than GS, where it appears to sit ON the object). Configurable via laserdot_surface_pull (1.0 = on the
	// surface, GS default 0.85). Tune toward 1 to seat the dot on the object and shrink the apparent size.
	if (!corr)		dist *= m_fLaserSurfacePull;

	Fvector dot;	dot.mad(pos, dir, dist);

	// PARALLAX ZERO (laserdot_zero_dist), applied to the DOT (not the dir) so the gun SWAY is preserved: the dot's
	// steady offset from screen center comes from the emitter sitting off the view axis by a ~constant vector P.
	// Subtract t*P where t ramps 0->1 over 0..zero_dist and CLAMPS at 1 beyond it, so:
	//  - close (t<1): only part of P removed -> the dot still runs to the device near a wall (converge, unchanged);
	//  - at/after zero_dist (t=1): full P removed -> the RESTING dot sits at screen center and STAYS there at any
	//    farther range (no drift), while the bone motion (which lives in dir*dist, not P) keeps it breathing.
	// ...faded out over the SAME aim blend (aim_k): at full ADS the ray already points at the crosshair,
	// so removing P again would double-correct -- but switching it off in one frame is exactly what made
	// the dot jump when ADS started, so it is scaled by (1 - aim_k) instead of gated on the boolean.
	if (m_fLaserZeroDist > 0.f && aim_k < 1.f)
	{
		Fvector rel;	rel.sub(pos, Device.vCameraPosition);					// emitter relative to camera
		float apos =	rel.dotproduct(Device.vCameraDirection);
		Fvector P;		P.mad(rel, Device.vCameraDirection, -apos);				// emitter's off-axis (perpendicular) part
		Fvector dv;		dv.sub(dot, Device.vCameraPosition);
		float along =	dv.dotproduct(Device.vCameraDirection);					// dot depth along the view axis
		float t = along / m_fLaserZeroDist;	clamp(t, 0.f, 1.f);
		t *= (1.f - aim_k);														// fade out across the ADS blend
		dot.mad(dot, P, -t);													// dot -= t*P

		// ...but that shift is a pure TRANSLATION in the screen plane, so on a wall that is not
		// perpendicular to the view it slides the dot OFF the surface it was computed on -- toward the
		// far side wherever the wall recedes. The dot then sits physically behind the wall (the log
		// showed it a steady 0.16-0.22 m past the hit), our own occlusion check sees a wall between the
		// eye and the dot, and hides it: "исчезает под определённым углом". Re-seat the shifted dot on
		// whatever surface is actually visible in its new direction -- only ever pulling it CLOSER, so
		// a shift into open air keeps its computed position and nothing new can appear in front.
		Fvector cd;		cd.sub(dot, Device.vCameraPosition);
		float cdd =		cd.magnitude();
		if (cdd > EPS_L)
		{
			cd.mul(1.f / cdd);
			const float hit = TraceLaserAsView(Device.vCameraPosition, cd, cdd, ignore) * 0.99f;
			if (hit < cdd)	dot.mad(Device.vCameraPosition, cd, hit);
		}
	}

	// Real-depth (correction=off) HIP dot: the trace/hit is in true world space, but the HUD weapon is drawn with
	// the narrower psHUD_FOV projection, so the world sprite lands off the visible `line` bone and doesn't converge
	// onto it near a wall (user: "не сдвигается в точку откуда идёт лазер"). Reproject the hit into HUD-apparent
	// screen space (depth preserved) so it tracks the emitter like the flashlight cone. Aim (zoom) already blends
	// to the crosshair; correction=on draws near the camera and is handled by its own camera-pull below.
	if (!corr && aim_k < 1.f)
		LaserCorrectPointWorldToHud(dot, m_fLaserHudPointKoef * (1.f - aim_k));	// faded over the ADS blend, not switched

	// Volumetric beam: from the emitter to the dot as it stands now -- after the aim blend, the parallax
	// zero and the hud reprojection, but before the camera-pull below, which only moves the dot along
	// the line of sight (same pixel). Published even if the dot is hidden behind something right after:
	// the beam itself is still there.
	// The whole line goes through the hud->world fix, start AND direction, so the beam covers the pixels
	// of the HUD model's own axis. While the gun looks ahead it runs to the dot; when an animation swings
	// the gun away (reload, sprint) it turns onto that axis, and the dot follows it there.
	if (m_LaserBeam.enabled)
	{
		LaserBeam_HudPointToWorld	(beam_from);
		LaserBeam_HudDirToWorld		(beam_dir);
		Fvector	beam_to		= dot;
		bool	beam_to_hit	= beam_hit;
		// How far the gun is swung off the view. Measured on the apparent axis, not on the weapon's bones:
		// the swing of a reload or a sprint is the HANDS' animation, which reaches the weapon through
		// m_item_transform -- the weapon model's own bones barely move (wpn_ak74: 79 of 94 clips hold
		// wpn_body still), so a bind-pose measure read ~0 exactly when it mattered.
		float c = beam_dir.dotproduct(Device.vCameraDirection);	clamp(c, -1.f, 1.f);
		const float swing	= acosf(c);
		const float w		= m_LaserBeam.AxisWeight(swing) * (1.f - aim_k);
		if (w > 0.f)
		{
			Fvector td;	td.sub(dot, beam_from);	td.normalize_safe();
			Fvector bd;	bd.lerp(td, beam_dir, w);	bd.normalize_safe();
			float bl	= TraceLaserAsView(beam_from, bd, 200.0f, ignore);
			beam_to_hit	= bl < 199.f;
			beam_to.mad	(beam_from, bd, bl * 0.99f);
			if (m_LaserBeam.dot_follow)	dot.lerp(dot, beam_to, w);
		}
		// The procedural dot lies on the surface seen through the dot's pixel: a trace from the eye through
		// the dot (as it stands here -- the camera-pull below keeps that pixel). It finds the surface the
		// real-depth dot sits 15% in front of, and nothing at all for a dot on the sky: no dot there.
		Fvector	dot_surf;	dot_surf.set(dot);
		bool	dot_ok		= false;
		if (m_LaserBeam.dot)
		{
			const Fvector& cp = Device.vCameraPosition;
			Fvector vd;	vd.sub(dot, cp);
			const float vl = vd.magnitude();
			if (vl > EPS_L)
			{
				vd.mul(1.f / vl);
				const float range	= vl * 1.25f + 0.5f;
				const float h		= TraceLaserAsView(cp, vd, range, ignore);
				if (h < range - EPS_L)	{ dot_surf.mad(cp, vd, h); dot_ok = true; }
			}
		}
		// A 3D lens frame has no weapon in it, so the beam would start in the air inside the picture: run its
		// start back towards the eye, out of the lens's view. Not for the flat 2D scope: its art is open
		// round the glass, and the start run back would be seen crossing the world there -- the renderer
		// runs it back inside the glass only (phase_laser_beams, the eyepiece circle).
		if (g_pGamePersistent && g_pGamePersistent->m_bLensFrameNow)
			LaserBeam_LensFrameStart	(beam_from, beam_to);
		m_LaserBeam.Publish			(beam_from, beam_dir, beam_to, beam_to_hit, dot_ok, dot_surf);
	}

	if (corr)
	{
		// physical occlusion (ours, not in GS): the camera-pull correction below draws the dot right in
		// front of the camera, so the z-test can no longer hide it when an obstacle blocks the VIEW of the
		// dot (weapon-ray vs eye parallax at edges -> a dim dot "through" the obstacle). Trace camera->dot
		// with the same vision-transparent callback (glass/nets do not occlude) and hide when blocked.
		{
			Fvector cdir;	cdir.sub(dot, Device.vCameraPosition);
			float cdist = cdir.magnitude();
			if (cdist > EPS_L)
			{
				cdir.mul(1.f / cdist);
				// Stop short of the surface the dot sits on. The margin must be ABSOLUTE, not a
				// percentage: the eye and the emitter see the same wall from different points, so at
				// a grazing angle the camera->dot ray clips the wall a few centimetres before the dot.
				// With the old flat 2% that slack was 2.4 cm at 1.2 m -> the dot hid itself against
				// any angled wall up close, and only "came back" past ~5 m where 2% finally exceeded
				// the parallax error (user: "вблизи не видно, отошёл на 5 метров - появился").
				// 12 cm covers the eye/emitter separation; the relative term keeps long shots sane.
				float vis_range = cdist - _max(0.12f, cdist * 0.02f);
				const float occl = (vis_range > EPS_L)
					? TraceLaserAsView(Device.vCameraPosition, cdir, vis_range, ignore) : vis_range;
				if (vis_range > EPS_L && occl < vis_range - EPS)
					{ StopLaserDot(); return; }
			}
		}

		// GS laserdot correction: pull the dot toward the camera along the camera->hit line to a COMPRESSED
		// distance (per the treshold/scale segments) so it renders in front of geometry (no z-clip into
		// surfaces -> "visible only on edges") at a consistent screen size, still exactly over the aim point.
		Fvector to_cam;	to_cam.sub(Device.vCameraPosition, dot);
		float d2cam = to_cam.magnitude();
		if (d2cam > EPS_L)
		{
			// NOTE the implicit GS zero-segment (InstallLaser, WeaponAdditionalBuffer.pas:1276-1277):
			// element[0] = {startdist 0, multiplier 1} -- the first treshold_1 meters are NOT compressed
			// (a point-blank dot sits at its REAL distance), and every farther distance carries that
			// uncompressed 0.5m. Missing this shifted the whole curve and made the dot ~2-4x too big.
			float newd = 0.f, tmp = d2cam;
			u32 n = m_LaserScaleDist.size();
			float seg = m_LaserScaleDist[0];
			if (tmp > seg)	{ tmp -= seg; newd += seg; }
			else			{ newd = tmp; tmp = 0.f; }
			for (u32 i = 1; i < n && tmp > 0.f; ++i)
			{
				seg = m_LaserScaleDist[i] - m_LaserScaleDist[i-1];
				if (tmp > seg)	{ tmp -= seg; newd += seg * m_LaserScaleMul[i-1]; }
				else			{ newd += tmp * m_LaserScaleMul[i-1]; tmp = 0.f; }
			}
			newd += tmp * m_LaserScaleMul[n-1];
			to_cam.mul(1.f / d2cam);					// normalize
			dot.mad(dot, to_cam, d2cam - newd);			// move toward camera so |cam-dot| == newd
		}
	}

	// correction mode always uses particle_0 (the compression keeps a fixed apparent size); the real-depth
	// mode picks the particle by distance (GS distswitch: >= laserdot_dist_i -> particle_i)
	int idx = 0;
	if (!corr)
	{
		for (u32 j = 0; j < m_LaserSwitchDist.size(); ++j)
			if (dist >= m_LaserSwitchDist[j])	idx = int(j) + 1;
		if (idx >= int(m_LaserParticles.size()))	idx = int(m_LaserParticles.size()) - 1;
	}
	PlaceLaserDot(dot, idx);
}

// Create (or re-create on a particle switch) the dot and park it at `dot`, billboarded to the camera.
void CWeapon::PlaceLaserDot(const Fvector& dot, int idx)
{
	// the particle dot is the fallback of the procedural one (laser_beam_dot_particle)
	if (!m_LaserBeam.DrawParticleDot())	{ if (m_pLaserDot) CParticlesObject::Destroy(m_pLaserDot); return; }
	if (idx < 0 || idx >= int(m_LaserParticles.size()))	return;
	if (!m_pLaserDot || m_iLaserParticleIdx != idx)
	{
		if (m_pLaserDot)	CParticlesObject::Destroy(m_pLaserDot);	// not StopLaserDot: that also puts out the dot's light
		m_pLaserDot			= CParticlesObject::Create(m_LaserParticles[idx].c_str(), FALSE, false);
		m_iLaserParticleIdx	= idx;
	}
	// face the dot toward the camera (billboard) so the sprite isn't seen edge-on
	Fmatrix xf;	xf.identity();
	Fvector to_cam2;	to_cam2.sub(Device.vCameraPosition, dot);
	if (to_cam2.magnitude() > EPS_L)
	{
		to_cam2.normalize();
		xf.k.set(to_cam2);
		Fvector::generate_orthonormal_basis_normalized(xf.k, xf.j, xf.i);
	}
	xf.c.set(dot);
	m_pLaserDot->SetXFORM(xf);
	// WORLD render like GS (SetParticlesHudStatus(false)): the dot depth-tests against the scene and the
	// hands/weapon (the HUD pass draws over everything and with the hud-fov projection, which also made the
	// sprite oversized). Smooth tracking comes from SetXFORM (rigid whole-system move) each frame, not from
	// the render pass. NOTE CParticlesObject::Play(true) latches SetHudMode(true) and never clears it.
	if (!m_pLaserDot->IsPlaying())	m_pLaserDot->Play(false);
}

// ---- weapon-mounted flashlight (GS LightUtils NewTorchlight port) --------------------------------
void CWeapon::LoadFlashlightParams()
{
	m_sFlashBone	= NULL;
	m_vFlashOffset.set(0.f,0.f,0.f);
	LPCSTR wsect = cNameSect().c_str();
	if (!pSettings->line_exist(wsect, "flashlight_params_section"))	return;
	LPCSTR fp = pSettings->r_string(wsect, "flashlight_params_section");
	if (!fp || !fp[0] || !pSettings->section_exist(fp))				return;

	if (pSettings->line_exist(fp, "torch_light_bone"))	m_sFlashBone = pSettings->r_string(fp, "torch_light_bone");
	m_vFlashOffset.x = READ_IF_EXISTS(pSettings, r_float, fp, "torch_attach_offset_x", 0.f);
	m_vFlashOffset.y = READ_IF_EXISTS(pSettings, r_float, fp, "torch_attach_offset_y", 0.f);
	m_vFlashOffset.z = READ_IF_EXISTS(pSettings, r_float, fp, "torch_attach_offset_z", 0.f);
	// world-model origins (GS LightUtils.pas:362-372). The omni pair defaults to the spot pair, as in GS.
	m_vFlashWorldOffset.x = READ_IF_EXISTS(pSettings, r_float, fp, "torch_world_attach_offset_x", 0.f);
	m_vFlashWorldOffset.y = READ_IF_EXISTS(pSettings, r_float, fp, "torch_world_attach_offset_y", 0.f);
	m_vFlashWorldOffset.z = READ_IF_EXISTS(pSettings, r_float, fp, "torch_world_attach_offset_z", 0.f);
	m_vFlashOmniWorldOffset.x = READ_IF_EXISTS(pSettings, r_float, fp, "torch_omni_world_attach_offset_x", m_vFlashWorldOffset.x);
	m_vFlashOmniWorldOffset.y = READ_IF_EXISTS(pSettings, r_float, fp, "torch_omni_world_attach_offset_y", m_vFlashWorldOffset.y);
	m_vFlashOmniWorldOffset.z = READ_IF_EXISTS(pSettings, r_float, fp, "torch_omni_world_attach_offset_z", m_vFlashWorldOffset.z);
	// r2 (deferred) colour/range set -- IX-Ray runs r2/r3
	m_FlashColor.set(
		READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_color_r", 0.6f),
		READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_color_g", 0.55f),
		READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_color_b", 0.55f),
		READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_color_a", 1.0f));
	m_fFlashRange	= READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_range", 50.f);
	m_fFlashCone	= deg2rad(READ_IF_EXISTS(pSettings, r_float, fp, "torch_spot_angle", 60.f));
	m_sFlashSpotTex	= pSettings->line_exist(fp, "torch_spot_texture") ? pSettings->r_string(fp, "torch_spot_texture") : "internal\\internal_light_torch_r2";
	m_FlashOmniColor.set(
		READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_omni_color_r", 1.0f),
		READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_omni_color_g", 1.0f),
		READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_omni_color_b", 1.0f),
		READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_omni_color_a", 0.0f));
	m_fFlashOmniRange	= READ_IF_EXISTS(pSettings, r_float, fp, "torch_r2_omni_range", 0.25f);
	m_bFlashGlow		= !!READ_IF_EXISTS(pSettings, r_bool, fp, "create_glow", TRUE);
	m_sFlashGlowTex		= pSettings->line_exist(fp, "torch_glow_texture") ? pSettings->r_string(fp, "torch_glow_texture") : "glow\\glow_torch_r2";
	m_fFlashGlowRadius	= READ_IF_EXISTS(pSettings, r_float, fp, "torch_glow_radius", 0.3f);
}

void CWeapon::StopFlashlight()
{
	if (m_pFlashSpot)	m_pFlashSpot->set_active(false);
	if (m_pFlashOmni)	m_pFlashOmni->set_active(false);
	if (m_pFlashGlowObj)	m_pFlashGlowObj->set_active(false);
	m_fFlashFade = 0.f;		// so the next draw fades the light back in from dark (task)
}

void CWeapon::ScheduleFlashlightToggle(bool e, u32 delay_ms)
{
	if (!delay_ms)	{ m_bFlashEnabled = e; m_dwFlashToggleAt = 0; return; }
	m_bFlashPendingState	= e;
	m_dwFlashToggleAt		= Device.dwTimeGlobal + delay_ms;
}

// Position the spot/omni/glow at the flash bone (HUD model) each render frame. Mirrors CTorch's
// bone-attached light but in HUD space (like the laser dot), so the beam tracks the gun smoothly.
void CWeapon::UpdateFlashlight()
{
	// pending toggle from the anm_torch_on/off gesture (flips at lock_time_start like GS)
	if (m_dwFlashToggleAt && Device.dwTimeGlobal >= m_dwFlashToggleAt)
	{
		m_bFlashEnabled		= m_bFlashPendingState;
		m_dwFlashToggleAt	= 0;
	}
	if (!m_bFlashInstalled || !m_bFlashEnabled)							{ StopFlashlight(); return; }
	// Control taken away -- a scripted cutscene (level.disable_input) or the intro's osoznanie talk.
	// These lights hang off the HUD item transform, which is rebuilt from the camera every frame, so a
	// fly-through drags the beam along and sweeps the level from wherever the camera went. Nobody is
	// holding a weapon at that point. This is the same decision the self-shadow and the first-person
	// legs already make, and it is made in ONE place -- CActor::UpdateCL -- so read the result rather
	// than testing the game state a third time; the 500 ms tail comes with it. m_bFlashEnabled is left
	// alone, so the light comes back by itself when the scene ends.
	if (g_pGamePersistent && g_pGamePersistent->m_bSuppressActorShadow)	{ StopFlashlight(); return; }

	// GS WeaponAdditionalBuffer.pas:1490 -- three cases:
	//  1. the ACTOR owns it but it isn't the active item -> light off (it stays `enabled`, just not shining)
	//  2. hud item present AND it's the actor's active item -> 1st-person, off the HUD bone
	//  3. otherwise (NPC-held, dropped, or no hud) -> WORLD, off the weapon's own transform
	CObject* owner = H_Parent();
	bool is_actor_owned = (owner && owner == Level().CurrentEntity());
	attachable_hud_item* hi = (GetHUDmode() && m_sFlashBone.size()) ? HudItemData() : nullptr;
	bool hud_branch = (hi && hi->m_model && is_actor_owned);
	if (is_actor_owned && !hud_branch)									{ StopFlashlight(); return; }

	Fvector pos, dir, omnipos, right;
	if (hud_branch)
	{
		IKinematics* K = hi->m_model;
		u16 bid = K->LL_BoneID(m_sFlashBone);
		if (bid == BI_NONE)												{ StopFlashlight(); return; }
		Fmatrix full;	full.mul_43(hi->m_item_transform, K->LL_GetTransform(bid));
		full.transform_tiny(pos, m_vFlashOffset);
		omnipos = pos;
		dir.set(full.k);	dir.normalize_safe();
		right.set(full.i);	right.normalize_safe();
		// GS CorrectDirFromWorldToHud (ActorUtils.pas): the hud is drawn at its own, narrower field of view, so a gun
		// turned by an angle on the hud looks turned further on the screen than a beam at that angle in the world --
		// the beam lagged behind the barrel, short of a few degrees, as the gun swung aside. Its lean off the camera's
		// axis is scaled by the world's fov over the hud's, times the hud section's hud_recalc_koef (default 1).
		{
			const float	hud_fov		= psHUD_FOV * Device.fFOV_HUD;
			const float	koef		= READ_IF_EXISTS(pSettings, r_float, HudSection(), "hud_recalc_koef", 1.f);
			if (hud_fov > EPS_L)
			{
				const Fvector&	cd	= Device.vCameraDirection;
				dir.sub(cd).mul(koef * Device.fFOV / hud_fov).add(cd);
				dir.normalize_safe();
				right.mad(dir, -right.dotproduct(dir));		// square again with the new direction
				right.normalize_safe();
			}
		}
	}
	else
	{
		// world: origin = weapon XFORM applied to the world offsets, direction = the barrel (fire) direction
		const Fmatrix& X = XFORM();
		X.transform_tiny(pos,     m_vFlashWorldOffset);
		X.transform_tiny(omnipos, m_vFlashOmniWorldOffset);
		dir.set(X.k);		dir.normalize_safe();
		right.set(X.i);		right.normalize_safe();
	}
	if (!_valid(pos) || !_valid(dir) || !_valid(omnipos))				{ StopFlashlight(); return; }

	// lazily create the lights (r2/r3 deferred)
	if (!m_pFlashSpot)
	{
		m_pFlashSpot = ::Render->light_create();
		m_pFlashSpot->set_type(IRender_Light::SPOT);
		m_pFlashSpot->set_shadow(true);
		m_pFlashSpot->set_cone(m_fFlashCone);
		m_pFlashSpot->set_range(m_fFlashRange);
		m_pFlashSpot->set_color(m_FlashColor);
		m_pFlashSpot->set_texture(m_sFlashSpotTex.c_str());
		// WORLD light, NOT hud: the muzzle-mounted flashlight sits FORWARD of the hands, so it must light the
		// scene ahead -- never the HUD hands (hud_mode would light only the hands and nothing else). The main
		// character headlamp (CTorch) is the one that lights the hands.
		m_pFlashSpot->set_hud_mode(false);
		// ...but keep the ACTOR's own body out of its shadow map: the light sits on his weapon, so the
		// silhouette it would cast of him comes from inside him. Only matters with r__actor_shadow on.
		m_pFlashSpot->set_actor_shadow(false);
		m_pFlashOmni = ::Render->light_create();
		m_pFlashOmni->set_type(IRender_Light::POINT);
		m_pFlashOmni->set_shadow(false);
		m_pFlashOmni->set_range(m_fFlashOmniRange);
		m_pFlashOmni->set_color(m_FlashOmniColor);
		m_pFlashOmni->set_hud_mode(false);
		if (m_bFlashGlow)
		{
			m_pFlashGlowObj = ::Render->glow_create();
			m_pFlashGlowObj->set_texture(m_sFlashGlowTex.c_str());
			m_pFlashGlowObj->set_color(m_FlashColor);
			m_pFlashGlowObj->set_radius(m_fFlashGlowRadius);
		}
	}

	// The mounted flashlight is a WORLD light in both first-person and world views (it lights the scene, not
	// the HUD hands), so no hud<->world re-flag is needed -- it stays world-mode always.

	// draw/holster fade (task):
	//  - DRAW (eShowing): ramp the light in over the show anim (looks good, keep).
	//  - HOLSTER (eHiding): stay full and only fade out in the LAST FLASH_FADE_TIME of the hide anim, so the
	//    beam dies right as the weapon leaves view instead of dimming through the whole holster.
	//  - everything else (idle/fire, key-toggle on): snap to full -- toggling the flashlight on/off with the
	//    key must be ABRUPT, not a fade.
	const float FLASH_FADE_TIME = 0.22f;
	const float fade_step = (FLASH_FADE_TIME > 0.f) ? (Device.fTimeDelta / FLASH_FADE_TIME) : 1.0f;
	float fade_target;
	u32 wstate = GetState();
	if (!hud_branch)
	{
		// dropped / NPC-held WORLD weapon: the draw/holster fade is a 1st-person-only concept and its eShowing/
		// eHiding states don't apply here -- a dropped weapon can sit in eHiding (SwitchState(eHidden) on drop)
		// whose MotionEndTm() is already past, which would drive fade_target to 0 and kill the light. Force full.
		m_fFlashFade = 1.0f;
		fade_target  = 1.0f;
	}
	else if (wstate == eShowing)
	{
		fade_target = 1.0f;								// fade in over the draw
	}
	else if (wstate == eHiding)
	{
		u32 end = MotionEndTm();
		float remain = (end > Device.dwTimeGlobal) ? (float(end - Device.dwTimeGlobal) / 1000.0f) : 0.0f;
		fade_target = (remain <= FLASH_FADE_TIME) ? 0.0f : 1.0f;	// hold full until the hide anim's last moment
	}
	else
	{
		m_fFlashFade = 1.0f;							// abrupt on key-toggle / steady state
		fade_target  = 1.0f;
	}
	if (m_fFlashFade < fade_target)			m_fFlashFade += fade_step;
	else if (m_fFlashFade > fade_target)	m_fFlashFade -= fade_step;
	clamp(m_fFlashFade, 0.0f, 1.0f);
	if (m_fFlashFade <= 0.f)	{ StopFlashlight(); return; }

	Fcolor spot_clr = m_FlashColor;		spot_clr.mul_rgb(m_fFlashFade);
	Fcolor omni_clr = m_FlashOmniColor;	omni_clr.mul_rgb(m_fFlashFade);

	m_pFlashSpot->set_color(spot_clr);
	m_pFlashSpot->set_position(pos);
	m_pFlashSpot->set_rotation(dir, right);
	// On our own weapon this lamp rides the hud models, so it has nothing to say to their
	// screen-space contact shadow; on an NPC's weapon it is a world light like any other.
	m_pFlashSpot->set_inside_hud(!!GetHUDmode());
	m_pFlashSpot->set_active(true);
	m_pFlashOmni->set_color(omni_clr);
	m_pFlashOmni->set_position(omnipos);
	m_pFlashOmni->set_rotation(dir, right);
	// Same as the spot: on our own weapon it rides the hud models. It matters beyond its own pass --
	// every per-light hud shadow multiplies the WHOLE accumulator, so a lamp running after the muzzle
	// flash darkens the flash's light on the hands too.
	m_pFlashOmni->set_inside_hud(!!GetHUDmode());
	m_pFlashOmni->set_active(true);
	if (m_pFlashGlowObj)
	{
		// The glow is a billboard sitting ON the device, so it is meant to be read from a distance.
		// In 1st person the device is already ~0.3 m from the eye and ADS pulls it closer still --
		// the sprite then fills the screen as a haze and lights the weapon back (user: "при включении
		// фонаря на камере появляется свечение, в aim позе оружие подсвечивается"). Fade it out over
		// the last GLOW_NEAR metres so it disappears exactly when it would start glaring, and keep it
		// unchanged at any normal viewing distance (world weapon, other actors, dropped).
		const float GLOW_NEAR = 0.6f, GLOW_FULL = 1.2f;
		float d = Device.vCameraPosition.distance_to(pos);
		float k = (d - GLOW_NEAR) / (GLOW_FULL - GLOW_NEAR);
		clamp(k, 0.f, 1.f);
		if (k <= EPS_L)
			m_pFlashGlowObj->set_active(false);
		else
		{
			Fcolor gc = spot_clr;	gc.mul_rgb(k);
			m_pFlashGlowObj->set_color(gc);
			m_pFlashGlowObj->set_position(pos);
			m_pFlashGlowObj->set_direction(dir);
			m_pFlashGlowObj->set_active(true);
		}
	}
}

void CWeapon::LoadFireParams		(LPCSTR section)
{
	cam_recoil.Dispersion = deg2rad( pSettings->r_float( section,"cam_dispersion" ) ); 
	cam_recoil.DispersionInc = 0.0f;

	if ( pSettings->line_exist( section, "cam_dispersion_inc" ) )	{
		cam_recoil.DispersionInc = deg2rad( pSettings->r_float( section, "cam_dispersion_inc" ) ); 
	}
	
	zoom_cam_recoil.Dispersion		= cam_recoil.Dispersion;
	zoom_cam_recoil.DispersionInc	= cam_recoil.DispersionInc;

	if ( pSettings->line_exist( section, "zoom_cam_dispersion" ) )	{
		zoom_cam_recoil.Dispersion		= deg2rad( pSettings->r_float( section, "zoom_cam_dispersion" ) ); 
	}
	if ( pSettings->line_exist( section, "zoom_cam_dispersion_inc" ) )	{
		zoom_cam_recoil.DispersionInc	= deg2rad( pSettings->r_float( section, "zoom_cam_dispersion_inc" ) ); 
	}

	CShootingObject::LoadFireParams(section);
};



BOOL CWeapon::net_Spawn		(CSE_Abstract* DC)
{
	BOOL bResult					= inherited::net_Spawn(DC);
	CSE_Abstract					*e	= (CSE_Abstract*)(DC);
	CSE_ALifeItemWeapon			    *E	= smart_cast<CSE_ALifeItemWeapon*>(e);

	//iAmmoCurrent					= E->a_current;
	iAmmoElapsed					= E->a_elapsed;
	m_flagsAddOnState				= E->m_addon_flags.get();
	// ...and with it, WHICH scope is on the gun -- see StoreScopeIndexInFlags in Weapon.h. Has to be
	// read before InitAddons() below, which already asks m_cur_scope for the bones and the offsets.
	m_cur_scope						= (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope)
									? ScopeIndexFromFlags() : u8(0xFF);
	m_ammoType						= E->ammo_type;
	SetState						(E->wpn_state);
	SetNextState					(E->wpn_state);
	
	m_DefaultCartridge.Load(*m_ammoTypes[m_ammoType], u8(m_ammoType));	
	if(iAmmoElapsed) 
	{
		m_fCurrentCartirdgeDisp = m_DefaultCartridge.param_s.kDisp;
		for(int i = 0; i < iAmmoElapsed; ++i) 
			m_magazine.push_back(m_DefaultCartridge);
	}

	// LAST, after everything that sets a visual: CGameObject::net_Spawn takes it from the server
	// object, and for a launcher-capable weapon the upgrades were installed BEFORE that (see
	// CWeaponMagazinedWGrenade::net_Spawn), so an upgrade's own model was overwritten on every
	// respawn -- save-load, level change -- and the weapon came back wearing the stock body with its
	// attachment bones visible but no geometry on them.
	gwr_ApplyUpgradeVisual();

	UpdateAddonsVisibility();
	InitAddons();

	m_dwWeaponIndependencyTime = 0;

	VERIFY((u32)iAmmoElapsed == m_magazine.size());
	m_bAmmoWasSpawned		= false;

	return bResult;
}

void CWeapon::net_Destroy	()
{
	inherited::net_Destroy	();

	//удалить объекты партиклов
	StopFlameParticles	();
	StopFlameParticles2	();
	gwr_ReloadSmokeStop	();
	StopLight			();
	StopLaserDot		();
	Light_Destroy		();
	StopScopeDetector	();		// tracked objects die with the level -- never outlive them

	while (m_magazine.size()) m_magazine.pop_back();
}

BOOL CWeapon::IsUpdating()
{	
	bool bIsActiveItem = m_pInventory && m_pInventory->ActiveItem()==this;
	return bIsActiveItem || bWorking || IsPending() || getVisible();
}

void CWeapon::net_Export(NET_Packet& P)
{
	inherited::net_Export	(P);

	P.w_float_q8			(GetCondition(),0.0f,1.0f);


	u8 need_upd				= IsUpdating() ? 1 : 0;
	P.w_u8					(need_upd);
	P.w_u16					(u16(iAmmoElapsed));
	P.w_u8					(m_flagsAddOnState);
	P.w_u8					((u8)m_ammoType);
	P.w_u8					((u8)GetState());
	P.w_u8					((u8)IsZoomed());
}

void CWeapon::net_Import(NET_Packet& P)
{
	inherited::net_Import (P);
	
	float _cond;
	P.r_float_q8			(_cond,0.0f,1.0f);
	SetCondition			(_cond);

	u8 flags				= 0;
	P.r_u8					(flags);

	u16 ammo_elapsed = 0;
	P.r_u16					(ammo_elapsed);

	u8						NewAddonState;
	P.r_u8					(NewAddonState);

	m_flagsAddOnState		= NewAddonState;
	m_cur_scope				= (m_flagsAddOnState & CSE_ALifeItemWeapon::eWeaponAddonScope)
							? ScopeIndexFromFlags() : u8(0xFF);
	UpdateAddonsVisibility	();

	u8 ammoType, wstate;
	P.r_u8					(ammoType);
	P.r_u8					(wstate);

	u8 Zoom;
	P.r_u8					((u8)Zoom);

	if (H_Parent() && H_Parent()->Remote())
	{
		if (Zoom) OnZoomIn();
		else OnZoomOut();
	};
	switch (wstate)
	{	
	case eFire:
	case eFire2:
	case eSwitch:
	case eReload:
		{
		}break;	
	default:
		{
			if (ammoType >= m_ammoTypes.size())
				Msg("!! Weapon [%d], State - [%d]", ID(), wstate);
			else
			{
				m_ammoType = ammoType;
				SetAmmoElapsed((ammo_elapsed));
			}
		}break;
	}
	
	VERIFY((u32)iAmmoElapsed == m_magazine.size());
}

void CWeapon::save(NET_Packet &output_packet)
{
	inherited::save	(output_packet);
	save_data		(iAmmoElapsed,					output_packet);
	save_data		(m_flagsAddOnState, 			output_packet);
	save_data		(m_ammoType,					output_packet);
	save_data		(m_zoom_params.m_bIsZoomModeNow,output_packet);
	save_data		(m_bLaserEnabled,				output_packet);	// GS laser toggle survives save/load (SAVE FORMAT +1 byte)
	save_data		(m_bFlashEnabled,				output_packet);	// GS flashlight toggle (SAVE FORMAT +1 byte)
	save_data		(m_cur_scope,					output_packet);	// GS multi-scope: which scope is attached (SAVE FORMAT +1 byte)
	for (int i = 0; i < 16; ++i)	save_data(m_scope_illum_step_by_scope[i], output_packet);	// per-scope brightness (SAVE FORMAT +64 bytes)
}

void CWeapon::load(IReader &input_packet)
{
	inherited::load	(input_packet);
	load_data		(iAmmoElapsed,					input_packet);
	load_data		(m_flagsAddOnState,				input_packet);
	UpdateAddonsVisibility			();
	load_data		(m_ammoType,					input_packet);
	load_data		(m_zoom_params.m_bIsZoomModeNow,input_packet);
	load_data		(m_bLaserEnabled,				input_packet);
	load_data		(m_bFlashEnabled,				input_packet);
	load_data		(m_cur_scope,					input_packet);	// GS multi-scope
	for (int i = 0; i < 16; ++i)	load_data(m_scope_illum_step_by_scope[i], input_packet);	// per-scope brightness
	{	// restore the active scope's brightness step
		const int idx = (m_cur_scope < 16) ? (int)m_cur_scope : 0;
		if (m_scope_illum_step_by_scope[idx] >= 0)	m_scope_illum_step = m_scope_illum_step_by_scope[idx];
		LoadScopeIllumParams();
	}
	// GS variable magnification is runtime-only (deliberately NOT in the save stream, so loading an old save
	// stays compatible) -- re-derive it from the attached scope's section.
	ResetLensStepToDefault();
	m_bAlterZoom = false;

	if (m_zoom_params.m_bIsZoomModeNow)
			OnZoomIn();
		else			
			OnZoomOut();
}


void CWeapon::OnEvent(NET_Packet& P, u16 type) 
{
	switch (type)
	{
	case GE_ADDON_CHANGE:
		{
			P.r_u8					(m_flagsAddOnState);
			InitAddons();
			UpdateAddonsVisibility();
		}break;

	case GE_WPN_STATE_CHANGE:
		{
			u8				state;
			P.r_u8			(state);
			P.r_u8			(m_sub_state);		
//			u8 NewAmmoType = 
				P.r_u8();
			u8 AmmoElapsed = P.r_u8();
			u8 NextAmmo = P.r_u8();
			if (NextAmmo == u8(-1))
				m_set_next_ammoType_on_reload = u32(-1);
			else
				m_set_next_ammoType_on_reload = u8(NextAmmo);

			if (OnClient()) SetAmmoElapsed(int(AmmoElapsed));			
			OnStateSwitch	(u32(state));
		}
		break;
	default:
		{
			inherited::OnEvent(P,type);
		}break;
	}
};

void CWeapon::shedule_Update	(u32 dT)
{
	// Queue shrink
//	u32	dwTimeCL		= Level().timeServer()-NET_Latency;
//	while ((NET.size()>2) && (NET[1].dwTimeStamp<dwTimeCL)) NET.pop_front();	

	// Inherited
	inherited::shedule_Update	(dT);
}

void CWeapon::OnH_B_Independent	(bool just_before_destroy)
{
	RemoveShotEffector			();

	// Dropped from hands -> becomes a world object. The UpdateCL world-branch (the UpdateFlashlight call for
	// weapons the actor isn't holding) keeps ticking a dropped/NPC-held weapon's mounted flashlight, so KEEP
	// it lit when it was on -- a dropped weapon with the flashlight on goes on shining on the ground. The laser
	// dot is restricted to the actor's own active weapon (UpdateLaserDot world-branch), so still kill it here.
	if (!m_bFlashEnabled)		StopFlashlight();
	StopLaserDot				();
	gwr_ReloadSmokeStop			();

	inherited::OnH_B_Independent(just_before_destroy);

	FireEnd						();
	SetPending					(FALSE);
	SwitchState					(eHidden);

	m_strapped_mode				= false;
	m_zoom_params.m_bIsZoomModeNow	= false;
	UpdateXForm					();

}

void CWeapon::OnH_A_Independent	()
{
	m_dwWeaponIndependencyTime = Level().timeServer();
	inherited::OnH_A_Independent();
	Light_Destroy				();
	UpdateAddonsVisibility		();
};

void CWeapon::OnH_A_Chield		()
{
	inherited::OnH_A_Chield		();
	UpdateAddonsVisibility		();
	// Picked up into an inventory. A dropped weapon keeps its mounted flashlight lit (see
	// OnH_B_Independent), and that light is driven by the UpdateCL WORLD branch -- which is gated on
	// `H_Parent() != Level().CurrentEntity()`. The moment the ACTOR takes it, that branch stops running
	// and CActor::UpdateCL only ticks the ACTIVE item, so nothing ever calls UpdateFlashlight again and
	// the ref_lights stay set_active(true) frozen where the weapon was lying. Kill them here; if the
	// weapon is (or becomes) the active one, UpdateFlashlight re-creates and re-activates them on its
	// next tick. An NPC picking it up still has the world branch, so it just relights next frame.
	StopFlashlight				();
};

void CWeapon::OnActiveItem ()
{
	ResetLoweredPose		();		// drawn up -- or already down on a base
	//. from Activate
	UpdateAddonsVisibility();
	m_dwAmmoCurrentCalcFrame = 0;

//. Show
	SwitchState					(eShowing);
//-

	inherited::OnActiveItem		();
	//если мы занружаемся и оружие было в руках
//.	SetState					(eIdle);
//.	SetNextState				(eIdle);
}

void CWeapon::OnHiddenItem ()
{
	m_dwAmmoCurrentCalcFrame = 0;
	StopFlashlight	();		// don't leave the mounted light on after holstering (UpdateFlashlight only runs for the active weapon)
	StopLaserDot	();
	gwr_ReloadSmokeStop	();	// (nothing would move it along with the barrels any more)
//. Hide
	if(IsGameTypeSingle())
		SwitchState(eHiding);
	else
		SwitchState(eHidden);
	OnZoomOut();
//-
	inherited::OnHiddenItem		();
//.	SetState					(eHidden);
//.	SetNextState				(eHidden);

	m_set_next_ammoType_on_reload = u32(-1);
}

void CWeapon::SendHiddenItem()
{
	if (!CHudItem::object().getDestroy() && m_pInventory)
	{
		// !!! Just single entry for given state !!!
		NET_Packet		P;
		CHudItem::object().u_EventGen		(P,GE_WPN_STATE_CHANGE,CHudItem::object().ID());
		P.w_u8			(u8(eHiding));
		P.w_u8			(u8(m_sub_state));
		P.w_u8			(u8(m_ammoType& 0xff));
		P.w_u8			(u8(iAmmoElapsed & 0xff));
		P.w_u8			(u8(m_set_next_ammoType_on_reload & 0xff));
		CHudItem::object().u_EventSend		(P, net_flags(TRUE, TRUE, FALSE, TRUE));
		SetPending		(TRUE);
	}
}


void CWeapon::OnH_B_Chield		()
{
	m_dwWeaponIndependencyTime = 0;
	inherited::OnH_B_Chield		();

	OnZoomOut					();
	m_set_next_ammoType_on_reload	= u32(-1);
}

extern u32 hud_adj_mode;

void CWeapon::UpdateCL		()
{
	inherited::UpdateCL		();
	gwr_ShellCasingUpdate	();	// a real case waiting for the hud shell animation to leave the port
	// the smoke out of a break-action gun's opened barrels rides a hud bone: it is moved from CActor::UpdateCL,
	// after g_player_hud->update(), where the bone and the camera are this frame's (as the laser dot is)
	UpdateHUDAddonsVisibility();
	UpdateAlterZoomBlend	(Device.fTimeDelta);	// GS alter zoom: eased ramp between the two aim poses
	UpdateScopeFade		();		// arms/disarms the zoom-in/out easing (ScopeFadeFactor)
	UpdateLensTravel		(Device.fTimeDelta);	// GS lens_speed: magnification walks toward the picked step
	UpdateScopeNV			();						// GS scope_nightvision: the optic's own PPE while aiming
	UpdateScopePPZoom	();		// TEST: digital magnification inside the eyepiece
	UpdateScopeDetector		();						// scope_alive_detector: the binoculars vision on an optic
	// world-model attachment bones (scope / reticle illum / laser ray / bayonet / flashlight lens): these
	// toggle at runtime and UpdateAddonsVisibility only fires on addon+upgrade events, so track them here.
	// Guarded by the state signature, so it's a no-op on the frames nothing changed.
	if (IKinematics* wk = smart_cast<IKinematics*>(Visual()))
		gwr_UpdateWorldBones(wk, false);
	// SOMEBODY ELSE picked this weapon up (an NPC): GS kills the mounted light and the laser on it.
	//  - torch (WeaponAdditionalBuffer.pas:1457): `if (GetOwner<>nil) and (GetOwner<>GetActor()) then
	//    SwitchTorch(false)` -- unconditional, and unlike the "in the actor's inventory but not in hands"
	//    case (:1490, which re-sets enabled=true so the light returns when you draw it) the ENABLED FLAG
	//    is really cleared: take the gun back off a corpse and the flashlight is off until you press the key.
	//  - laser (WeaponUpdate.pas:83): same owner test, but gated on the `npc_lasers` console flag (GS ships
	//    it ON in rspec_default/high/extreme, off in low/minimum). With it on the BEAM stays visible on the
	//    NPC's weapon; the projected DOT is actor-active-weapon-only in both engines anyway.
	// A DROPPED weapon (H_Parent()==nullptr) is deliberately not covered -- it keeps shining on the ground.
	{
		// GS tests GetOwner(wpn) against GetActor(), NOT against the current VIEW entity -- and so do we:
		// the flags cleared below are persistent (saved), so a frame where Level().CurrentEntity() happens
		// to be something else must not wipe the player's own laser/flashlight state.
		CObject* wowner = H_Parent();
		CActor*  wactor = Actor();
		if (wowner && wactor && wowner != (CObject*)wactor)
		{
			if (m_bFlashInstalled && (m_bFlashEnabled || m_dwFlashToggleAt))
			{
				m_bFlashEnabled		= false;
				m_dwFlashToggleAt	= 0;
			}
			if (!psActorFlags.test(AF_NPC_LASERS) && m_bLaserInstalled && (m_bLaserEnabled || m_dwLaserToggleAt))
			{
				m_bLaserEnabled		= false;
				m_dwLaserToggleAt	= 0;
				StopLaserDot		();
			}
		}
	}
	// World-model flashlight. For the ACTOR's own weapon this is driven from CActor::UpdateCL instead (there
	// it runs after g_player_hud->update(), so the hud bone transform is fresh) -- so only handle the weapons
	// the actor isn't holding: dropped ones and the ones in NPC hands, which otherwise never got updated at
	// all and so never lit anything. NOT done for the laser dot: GS restricts that to the actor's own active
	// weapon, so there is nothing to update here for it.
	if (m_bFlashInstalled && H_Parent() != Level().CurrentEntity())
		UpdateFlashlight();
	//подсветка от выстрела
	UpdateLight				();
	// лазерный целеуказатель обновляется из CActor::UpdateCL ПОСЛЕ g_player_hud->update(), когда
	// HUD-трансформ кости уже свежий для этого кадра рендера -> точка не дёргается (не отстаёт на кадр)

	//нарисовать партиклы
	UpdateFlameParticles	();
	UpdateFlameParticles2	();

	if(!IsGameTypeSingle())
		make_Interpolation		();
	
	auto i1 = g_player_hud->attached_item(1);
	if (i1 && HudItemData())
	{
		auto det = smart_cast<CCustomDetector*>(i1->m_parent_hud_item);
		if (det && (det->GetState() == CCustomDetector::eIdle || !det->NeedActivation()))
		{
			if (bAmmotypeKeyPressed || bReloadKeyPressed)
			{
				if (bReloadKeyPressed)
				{
					bReloadKeyPressed = false;
					Action(kWPN_RELOAD, CMD_START);
				}
				else
				{
					bAmmotypeKeyPressed = false;
					Action(kWPN_NEXT, CMD_START);
				}
			}
		}
	}

	if( (GetNextState()==GetState()) && IsGameTypeSingle() && H_Parent()==Level().CurrentEntity())
	{
		CActor* pActor	= smart_cast<CActor*>(H_Parent());
		if(pActor && !pActor->AnyMove() && this==pActor->inventory().ActiveItem())
		{
			if (!m_bDisableBore &&		// GS disable_bore (hud section, default true): skip the idle fidget anim
				hud_adj_mode==0 &&
				GetState()==eIdle &&
				(Device.dwTimeGlobal-m_dw_curr_substate_time>20000) &&
				!IsZoomed()&&
				g_player_hud->attached_item(1)==NULL)
			{
				SwitchState			(eBore);
				ResetSubStateTime	();
			}
		}
	}
}

// Third-person counterpart of the HUD tuner (player_hud_tune.cpp). m_Offset is what seats the WORLD
// model in the owner's hand -- CWeapon::UpdateXForm does
// `XFORM().mul(trans, m_strapped_mode ? m_StrapOffset : m_Offset)` -- so nudging it here shows up
// immediately, no reload needed. The two lines logged are exactly what the weapon's .ltx wants.
// Tunes the ACTOR's seat, not the shared one: you are looking at the player when you tune, and the
// pack these offsets are for is his alone. So the logged block is the `<section>_actor` override that
// goes into configs\weapons\actor_wpn_pos.ltx -- paste it there, never into the weapon's own section.
void CWeapon::TuneWorldOffset(const Fvector& dpos, const Fvector& dypr)
{
	m_world_pos_actor.add	(dpos);
	m_world_ypr_actor.add	(dypr);
	m_bHasActorOffset		= true;

	Fvector ypr		= m_world_ypr_actor;
	ypr.mul			(PI/180.f);
	m_OffsetActor.setHPB			(ypr.x, ypr.y, ypr.z);
	m_OffsetActor.translate_over	(m_world_pos_actor);

	Msg("[%s_actor]", cNameSect().c_str());
	Msg("position                = %f, %f, %f", m_world_pos_actor.x, m_world_pos_actor.y, m_world_pos_actor.z);
	Msg("orientation             = %f, %f, %f", m_world_ypr_actor.x, m_world_ypr_actor.y, m_world_ypr_actor.z);
	Log("-----------");
}

bool  CWeapon::need_renderable()
{
	// GS IsHudModelForceUnhide (collimator.pas:77), which patches this very function:
	//   IsCollimatorInstalled or (IsLensedScopeInstalled and IsLensEnabled) or IsAlterZoomMode
	// The first two ride our UseScopeTexture cascade already (ZoomTexture() == NULL keeps the weapon
	// drawn). The ALTER pose is the one GS force-unhides unconditionally, and we were missing it: with
	// the 3D lens off the optic still has a 2D texture, so ZoomTexture() stays non-NULL and the weapon
	// went on hiding even though render_item_ui_query no longer paints the scope over it -- zoom gone,
	// no gun, just the world. In the alter pose you are looking at the backup sight ON the weapon, so
	// the weapon has to be there.
	if (IsAlterZoom())	return true;
	return !( IsZoomed() && ZoomTexture() && Scope2DReady() );
}

void CWeapon::renderable_Render		()
{
	UpdateXForm				();

	//нарисовать подсветку

	RenderLight				();	

	//если мы в режиме снайперки, то сам HUD рисовать не надо
	// ...unless the alter (backup) sight is up -- same exemption as need_renderable above, or the object
	// renders but its HUD model does not, which looks identical to the weapon being gone.
	if(IsZoomed() && Scope2DReady() && ZoomTexture() && !IsAlterZoom())
		RenderHud		(FALSE);
	else
		RenderHud		(TRUE);

	inherited::renderable_Render	();
}

// The weapon you are NOT holding, drawn on your back. Seats it on its own strap bones
// (strap_bone0/strap_bone1 -- the same pair CObjectHandler::weapon_bones hands to a stalker) and
// switches the offset to m_StrapOffset, then draws the WORLD model only: no hud model, because this
// is not the item in your hands, and no muzzle light, because it is not being fired.
// The bone maths is UpdateXForm's two-bone case verbatim, so a weapon whose strap pose was authored
// for an NPC's back sits identically on the actor's.
// Returns false and draws NOTHING when the weapon has no strap bones or the visual does not carry
// them -- better an absent gun than one stuck at the owner's feet.
bool CWeapon::render_strapped(bool mirrored)
{
	if (!m_can_be_strapped)					return false;
	CEntityAlive* E = smart_cast<CEntityAlive*>(H_Parent());
	if (!E)									return false;
	IKinematics* V = smart_cast<IKinematics*>(E->Visual());
	if (!V)									return false;

	const u16 b0 = V->LL_BoneID(m_strap_bone0);
	const u16 b1 = V->LL_BoneID(m_strap_bone1);
	if (BI_NONE == b0 || BI_NONE == b1)		return false;

	V->CalculateBones		();
	const Fmatrix& mR		= V->LL_GetTransform(b0);
	const Fmatrix& mL		= V->LL_GetTransform(b1);

	Fmatrix					mRes;
	Fvector					R, D, N;
	D.sub					(mL.c, mR.c);
	// The degenerate case (both strap bones in the same spot) has no axis to build a basis from, so it
	// falls back to the owner's own orientation and is already in WORLD space -- nothing more is done
	// to it, mirroring included: there is no meaningful side to move a gun that has no direction.
	if (fis_zero(D.magnitude()))
	{
		mRes.set			(E->XFORM());
		mRes.c.set			(mR.c);
		strapped_mode		(true);
		UpdatePosition		(mRes);
		CGameObject::renderable_Render();
		return				true;
	}

	D.normalize				();
	R.crossproduct			(mR.j, D);
	N.crossproduct			(D, R);
	N.normalize				();
	mRes.set				(R, N, D, mR.c);

	mRes.mulA_43			(E->XFORM());
	strapped_mode			(true);

	if (!mirrored)
		UpdatePosition		(mRes);
	else
	{
		// The SECOND weapon goes on the other side of the back so the two do not sit inside each other.
		//
		// Mirror the OFFSET, not the bone frame. What actually places the gun is mRes * m_StrapOffset
		// (see UpdatePosition): mRes is the spine bone, m_StrapOffset carries the gun from that bone to
		// where it hangs, so the side it hangs on lives in the offset alone.
		//
		// THE AXES OF THE STRAP OFFSET ARE NOT THE WORLD AXES (user, 2026-08-29):
		//     x = forward / back,   y = right / left,   z = up / down
		// so the mirror is y, and only y. Getting this wrong is not subtle and cost two rounds in game:
		// negating x moved the gun to the actor's chest, and negating z (with a rotateY on top, which
		// turns about the BONE's y and therefore does not stand the gun up) left it there with the muzzle
		// pointing at the sky. x and z are deliberately untouched: they are how far behind the shoulders
		// and how high the gun hangs, and those should match the first weapon exactly.
		// THE MIRROR POSE, WITHOUT A MIRROR.
		//
		// The pose we want is off * S, where S reflects the seat frame's y (y is left/right here). It looks
		// exactly right -- and its determinant is NEGATIVE, which inverts triangle winding and rendered the
		// pkm see-through on the back and nowhere else (user 2026-08-30).
		//
		// A reflection is never a rigid pose, so it can only be paid for with a SECOND reflection: two of
		// them compose into a rotation. The second one has to be a plane the GUN ITSELF is symmetric about,
		// or it shows. That plane is a property of the MODEL, not of its bounding box -- measuring the
		// thinnest bbox axis (an earlier attempt) picks up bipods, drums and stacked barrels, which is why
		// toz34 ended up in front of the actor while the pkm did not move at all. X-Ray weapon models put
		// their local X across the gun, so that is the plane: F = diag(-1,1,1) in the gun's own space.
		//
		//     off'' = F * off * S       ->   det = (-1) * (+) * (-1) = positive
		//
		// In row-vector form F negates the whole i row, and S negates the y column. What is left over
		// against a true mirror is only the gun's own chirality -- the bolt handle stays on the side the
		// model was built with. No rigid transform can change that, and at this size it does not read.
		Fmatrix	off			= m_StrapOffset;

		off.i.x				= -off.i.x;		// F: reflect the gun across its own longitudinal plane
		off.i.y				= -off.i.y;
		off.i.z				= -off.i.z;

		off.i.y				= -off.i.y;		// S: reflect the seat across the actor's sagittal plane
		off.j.y				= -off.j.y;
		off.k.y				= -off.k.y;
		off.c.y				= -off.c.y;

		Position().set		(mRes.c);
		XFORM().mul			(mRes, off);
	}
	// CGameObject::renderable_Render explicitly, NOT inherited:: -- the classes in between add the
	// held-item behaviour we do not want here, and any early-out in them would silently skip the draw.
	// This is the same two lines the base does: set the transform, hand the visual to the renderer.
	CGameObject::renderable_Render();
	return true;
}

void CWeapon::signal_HideComplete()
{
	if(H_Parent()) 
		setVisible			(FALSE);
	SetPending				(FALSE);
}

void CWeapon::SetDefaults()
{
	SetPending			(FALSE);

	m_flags.set			(FUsingCondition, TRUE);
	bMisfire			= false;
	m_bMisfireCooldown	= false;
	m_flagsAddOnState	= 0;
	m_cur_scope			= 0xFF;
	for (int i = 0; i < 16; ++i)	m_scope_illum_step_by_scope[i] = -1;	// per-scope brightness, unset
	m_zoom_params.m_bIsZoomModeNow	= false;
}

void CWeapon::UpdatePosition(const Fmatrix& trans)
{
	Position().set		(trans.c);
	// The ACTOR gets his own seat when the config supplies one. Everything about the new animation
	// pack is player-only (the omf is bolted onto his visual alone -- see CActor::OnChangeVisual /
	// extra_motions), so a hand offset tuned for it must not follow the weapon into NPC hands, which
	// still animate on the stock set. m_bHasActorOffset is false unless a `<section>_actor` section
	// exists, and then this is bit-for-bit the old behaviour.
	const Fmatrix& off	= m_strapped_mode ? m_StrapOffset
						: ((m_bHasActorOffset && H_Parent() && H_Parent() == (CObject*)Actor()) ? m_OffsetActor : m_Offset);
	XFORM().mul			(trans, off);
	VERIFY				(!fis_zero(DET(renderable.xform)));
}


bool CWeapon::Action(s32 cmd, u32 flags) 
{
	if(inherited::Action(cmd, flags)) return true;

	
	switch(cmd) 
	{
		case kWPN_FIRE: 
			{
				//если оружие чем-то занято, то ничего не делать
				{				
					if(IsPending())		
						return				false;

					if(flags&CMD_START) 
						FireStart			();
					else 
						FireEnd				();
				};
			} 
			return true;
		case kWPN_NEXT: 
			{
				return SwitchAmmoType(flags);
			} 

		case kWPN_ZOOM:
			// Track the physical aim key (down between CMD_START and CMD_STOP), mirroring m_bTriggerHeld
			// for fire. Convenience flag for aim-held logic; set regardless of whether zoom is enabled.
			m_bZoomKeyHeld = !!(flags & CMD_START);
			// GS CanAimNow: no aiming while a lock is up. A shot arms one from `lock_time_<shot anim>`, and
			// the aim-in below starts with SwitchState(eIdle) to stop the fire -- which CUT the shot
			// animation the moment the key was pressed (the hip shot never played out). The press is not
			// dropped: GS's aim key is a repeat flag that retries every frame, and our held-aim resume
			// (CWeaponMagazined::UpdateCL) is the same mechanism -- it waits for this lock too.
			if ((flags & CMD_START) && !IsZoomed() && AimBlockedByShot())
			{
				if (b_toggle_weapon_aim)	m_bZoomToggleWanted = true;	// toggle mode has no held key to fall back on
				return true;
			}
			if(IsZoomEnabled())
			{
				if(b_toggle_weapon_aim)
				{
					if(flags&CMD_START)
					{
						if(!IsZoomed())
						{
							if(!IsPending())
							{
								// aiming stops the current action (incl. firing) and plays the
								// aim-in transition (deferred to switch2_Idle when mid-fire)
								if(GetState()!=eIdle)
									SwitchState(eIdle);
								m_bZoomToggleWanted = false;
								OnZoomIn	();
							}
							else
								// busy (mid-shot on a slow gun, reloading...) -- the press would
								// otherwise be lost, and in toggle mode there is no held key to fall
								// back on. Remember it; CWeaponMagazined::UpdateCL aims when we settle.
								m_bZoomToggleWanted = true;
						}else
						{
							m_bZoomToggleWanted = false;
							OnZoomOut	();
						}
					}
				}else
				{
					if(flags&CMD_START)
					{
						if(!IsZoomed() && !IsPending())
						{
							// aiming stops the current action (incl. firing) and plays the
							// aim-in transition (deferred to switch2_Idle when mid-fire)
							if(GetState()!=eIdle)
								SwitchState(eIdle);
							OnZoomIn	();
						}
					}else
					{
						// Hold aim: the release must be honoured even when the aim never got off the
						// ground. Pressing aim during a sprint only QUEUES the aim-in (it waits for the
						// sprint-exit animation, CWeaponMagazined::OnZoomIn), and testing IsZoomed()
						// here dropped the key-up on the floor -- the queued aim-in then started long
						// after the key was let go and the weapon stayed at the sights with nothing
						// left to lower them. OnZoomOut guards on IsZoomed() itself for the real
						// aim-out work, so calling it unconditionally only cancels what is pending.
						OnZoomOut	();
					}
				}
				return true;
			}else 
				return false;

		case kWPN_ZOOM_INC:
		case kWPN_ZOOM_DEC:
			if(IsZoomEnabled() && IsZoomed())
			{
				// GS variable magnification first: a dual/variable-power optic (ELCAN) steps its LENS power
				// with the wheel. Returns false for fixed-power scopes so the stock dynamic zoom still runs.
				if (ChangeLensStep(cmd==kWPN_ZOOM_INC ? +1 : -1))	return true;
				if(cmd==kWPN_ZOOM_INC)  ZoomInc();
				else					ZoomDec();
				return true;
			}else
				return false;
	}
	return false;
}

bool CWeapon::SwitchAmmoType( u32 flags ) 
{
	if (IsPending() || OnClient())
		return false;

	if (!(flags & CMD_START))
		return false;

	if (bReloadKeyPressed || bAmmotypeKeyPressed)
		return false;

	bAmmotypeKeyPressed = true;

	auto i1 = g_player_hud->attached_item(1);
	if (i1 && HudItemData())
	{
		auto det = smart_cast<CCustomDetector*>(i1->m_parent_hud_item);
		if (det && det->GetState() != CCustomDetector::eIdle)
			return false;
	}

	u32 l_newType = m_ammoType;
	bool b1, b2;
	do 
	{
		l_newType = (l_newType+1) % m_ammoTypes.size();
		b1 = l_newType != m_ammoType;
		b2 = unlimited_ammo() ? false : ( !m_pInventory->GetAny( *m_ammoTypes[l_newType] ) );						
	} while( b1 && b2 );

	if ( l_newType != m_ammoType )
	{
		m_set_next_ammoType_on_reload = l_newType;
		if ( OnServer() )
		{
			Reload();
		}
	}
	return true;
}

void CWeapon::SpawnAmmo(u32 boxCurr, LPCSTR ammoSect, u32 ParentID) 
{
	if(!m_ammoTypes.size())			return;
	if (OnClient())					return;
	m_bAmmoWasSpawned				= true;
	
	int l_type						= 0;
	l_type							%= m_ammoTypes.size();

	if(!ammoSect) ammoSect			= *m_ammoTypes[l_type]; 
	
	++l_type; 
	l_type							%= m_ammoTypes.size();

	CSE_Abstract *D					= F_entity_Create(ammoSect);

	if (D->m_tClassID==CLSID_OBJECT_AMMO	||
		D->m_tClassID==CLSID_OBJECT_A_M209	||
		D->m_tClassID==CLSID_OBJECT_A_VOG25	||
		D->m_tClassID==CLSID_OBJECT_A_OG7B)
	{	
		CSE_ALifeItemAmmo *l_pA		= smart_cast<CSE_ALifeItemAmmo*>(D);
		R_ASSERT					(l_pA);
		l_pA->m_boxSize				= (u16)pSettings->r_s32(ammoSect, "box_size");
		D->s_name					= ammoSect;
		D->set_name_replace			("");
//.		D->s_gameid					= u8(GameID());
		D->s_RP						= 0xff;
		D->ID						= 0xffff;
		if (ParentID == 0xffffffff)	
			D->ID_Parent			= (u16)H_Parent()->ID();
		else
			D->ID_Parent			= (u16)ParentID;

		D->ID_Phantom				= 0xffff;
		D->s_flags.assign			(M_SPAWN_OBJECT_LOCAL);
		D->RespawnTime				= 0;
		l_pA->m_tNodeID				= g_dedicated_server ? u32(-1) : ai_location().level_vertex_id();

		if(boxCurr == 0xffffffff) 	
			boxCurr					= l_pA->m_boxSize;

		while(boxCurr) 
		{
			l_pA->a_elapsed			= (u16)(boxCurr > l_pA->m_boxSize ? l_pA->m_boxSize : boxCurr);
			NET_Packet				P;
			D->Spawn_Write			(P, TRUE);
			Level().Send			(P,net_flags(TRUE));

			if(boxCurr > l_pA->m_boxSize) 
				boxCurr				-= l_pA->m_boxSize;
			else 
				boxCurr				= 0;
		}
	};
	F_entity_Destroy				(D);
}

int CWeapon::GetSuitableAmmoTotal(bool use_item_to_spawn) const
{
	int l_count = iAmmoElapsed;
	if(!m_pInventory) return l_count;

	//чтоб не делать лишних пересчетов
	if(m_pInventory->ModifyFrame()<=m_dwAmmoCurrentCalcFrame)
		return l_count + iAmmoCurrent;

 	m_dwAmmoCurrentCalcFrame = Device.dwFrame;
	iAmmoCurrent = 0;

	for(int i = 0; i < (int)m_ammoTypes.size(); ++i) 
	{
		LPCSTR l_ammoType = *m_ammoTypes[i];

		for(TIItemContainer::iterator l_it = m_pInventory->m_belt.begin(); m_pInventory->m_belt.end() != l_it; ++l_it) 
		{
			CWeaponAmmo *l_pAmmo = smart_cast<CWeaponAmmo*>(*l_it);

			if(l_pAmmo && !xr_strcmp(l_pAmmo->cNameSect(), l_ammoType)) 
			{
				iAmmoCurrent = iAmmoCurrent + l_pAmmo->m_boxCurr;
			}
		}

		for(TIItemContainer::iterator l_it = m_pInventory->m_ruck.begin(); m_pInventory->m_ruck.end() != l_it; ++l_it) 
		{
			CWeaponAmmo *l_pAmmo = smart_cast<CWeaponAmmo*>(*l_it);
			if(l_pAmmo && !xr_strcmp(l_pAmmo->cNameSect(), l_ammoType)) 
			{
				iAmmoCurrent = iAmmoCurrent + l_pAmmo->m_boxCurr;
			}
		}

		if (!use_item_to_spawn)
			continue;

		if (!inventory_owner().item_to_spawn())
			continue;

		iAmmoCurrent += inventory_owner().ammo_in_box_to_spawn();
	}
	return l_count + iAmmoCurrent;
}

int CWeapon::GetCurrentTypeAmmoTotal() const
{
	int l_count = iAmmoElapsed;
	if ( !m_pInventory )
	{
		return l_count;
	}

	//чтоб не делать лишних пересчетов
	if ( m_pInventory->ModifyFrame() <= m_dwAmmoCurrentCalcFrame )
	{
		return l_count + iAmmoCurrent;
	}

	m_dwAmmoCurrentCalcFrame = Device.dwFrame;
	iAmmoCurrent = 0;

	VERIFY( 0 <= m_ammoType && m_ammoType < m_ammoTypes.size() );
	{
		LPCSTR l_ammoType = m_ammoTypes[m_ammoType].c_str();

		for(TIItemContainer::iterator l_it = m_pInventory->m_belt.begin(); m_pInventory->m_belt.end() != l_it; ++l_it) 
		{
			CWeaponAmmo *l_pAmmo = smart_cast<CWeaponAmmo*>(*l_it);

			if(l_pAmmo && !xr_strcmp(l_pAmmo->cNameSect(), l_ammoType)) 
			{
				iAmmoCurrent = iAmmoCurrent + l_pAmmo->m_boxCurr;
			}
		}

		for(TIItemContainer::iterator l_it = m_pInventory->m_ruck.begin(); m_pInventory->m_ruck.end() != l_it; ++l_it) 
		{
			CWeaponAmmo *l_pAmmo = smart_cast<CWeaponAmmo*>(*l_it);
			if(l_pAmmo && !xr_strcmp(l_pAmmo->cNameSect(), l_ammoType)) 
			{
				iAmmoCurrent = iAmmoCurrent + l_pAmmo->m_boxCurr;
			}
		}
	}
	return l_count + iAmmoCurrent;
}

int CWeapon::GetAmmoCountByType(u32 type) const
{
	if (!m_pInventory || type >= m_ammoTypes.size())	return 0;
	int cnt = 0;
	LPCSTR sect = m_ammoTypes[type].c_str();
	for (TIItemContainer::iterator it = m_pInventory->m_belt.begin(); it != m_pInventory->m_belt.end(); ++it)
	{ CWeaponAmmo* a = smart_cast<CWeaponAmmo*>(*it); if (a && !xr_strcmp(a->cNameSect(), sect)) cnt += a->m_boxCurr; }
	for (TIItemContainer::iterator it = m_pInventory->m_ruck.begin(); it != m_pInventory->m_ruck.end(); ++it)
	{ CWeaponAmmo* a = smart_cast<CWeaponAmmo*>(*it); if (a && !xr_strcmp(a->cNameSect(), sect)) cnt += a->m_boxCurr; }
	return cnt;
}

// GS ammo_mag_size_for_type_<N> (HudItemUtils.pas GetMagCapacity): an ammo type may fill the magazine to
// its own count instead of ammo_mag_size -- the gauss takes 10+1 ordinary cells but only 6+1 cardan, one
// pack. Counted like ammo_mag_size (with ammo_in_chamber the chambered round is included). Read from the
// weapon section; an installed upgrade's effect section then SETS it, the last one that has the key wins
// (GS FindIntValueInUpgradesDef). No key anywhere = ammo_mag_size as upgraded. Grenade mode has none.
int CWeapon::GetMagSizeForType(u32 type) const
{
	int res = iMagazineSize;
	if (IsGrenadeMode() || type >= m_ammoTypes.size())	return res;
	string64 key;
	xr_sprintf(key, "ammo_mag_size_for_type_%u", type);
	res = READ_IF_EXISTS(pSettings, r_s32, cNameSect(), key, res);
	for (const shared_str& up : m_upgrades)
	{
		if (!up.size())	continue;
		LPCSTR es = pSettings->line_exist(up, "section") ? pSettings->r_string(up, "section") : up.c_str();
		if (pSettings->line_exist(es, key))	res = pSettings->r_s32(es, key);
	}
	return res;
}

// The AI's "is the weapon full" tests: the type that is actually in the magazine decides.
int CWeapon::GetAmmoMagSize() const
{
	return GetMagSizeForType(m_magazine.empty() ? u32(m_ammoType) : u32(m_magazine.back().m_LocalAmmoType));
}

float CWeapon::GetConditionMisfireProbability() const
{
	// Gunslinger model: no jams while condition is above misfireStartCondition; below it, the jam chance ramps
	// linearly from misfireStartProb (at start) to misfireEndProb (at/below misfireEndCondition).
	if (misfireStartCondition > 0.f)
	{
		const float cond = GetCondition();
		if (cond >= misfireStartCondition)	return 0.0f;
		const float span = misfireStartCondition - misfireEndCondition;
		float t = (span > 1e-4f) ? (misfireStartCondition - cond) / span : 1.0f;
		clamp(t, 0.0f, 1.0f);
		float mis = misfireStartProb + t * (misfireEndProb - misfireStartProb);
		clamp(mis, 0.0f, 0.99f);
		return mis;
	}

	// legacy model
	if( GetCondition()>0.95f ) return 0.0f;
	float mis = misfireProbability+powf(1.f-GetCondition(), 3.f)*misfireConditionK;
	clamp(mis,0.0f,0.99f);
	return mis;
}

BOOL CWeapon::CheckForMisfire	()
{
	if (OnClient()) return FALSE;

	// GS (WeaponEvents.pas:824): during a controller suicide the weapon is force-UNjammed and never
	// rolls a misfire -- the scene must not be rescued by a dud round.
	{
		CActor* act = smart_cast<CActor*>(H_Parent());
		if (act && act == Actor() && act->IsSuicideInProgress())
		{
			bMisfire = false;
			return FALSE;
		}
	}

	// the shot right after clearing a jam never jams again -> no back-to-back jams (min 1 clean shot)
	if (m_bMisfireCooldown)
	{
		m_bMisfireCooldown = false;
		return FALSE;
	}

	// GS misfire_after_problems_level (WeaponEvents.pas:2591): once the emission's electronics
	// interference passes this level the weapon jams on the trigger pull. GS defaults it to 10 for
	// EVERY weapon; we deliberately do NOT (the blanket surge-misfire was cut on request), so only a
	// weapon whose config carries the key opts in -- today just the gauss, whose `magnetic_shield`
	// node raises the threshold (+10) and so buys immunity for most of a surge.
	if (m_fMisfireProblemsLevel > 0.f)
	{
		extern float g_electronics_problems;	// ActorInput.cpp -- ramped by the surge
		if (g_electronics_problems >= m_fMisfireProblemsLevel)
		{
			FireEnd				();
			bMisfire			= true;
			m_bMisfireCooldown	= true;
			SwitchState			(eMisfire);
			return TRUE;
		}
	}

	float rnd = ::Random.randF(0.f,1.f);
	float mp = GetConditionMisfireProbability();
	if(rnd < mp)
	{
		FireEnd();

		bMisfire = true;
		m_bMisfireCooldown = true;	// suppress the very next shot's jam roll
		SwitchState(eMisfire);

		return TRUE;
	}
	else
	{
		return FALSE;
	}
}

BOOL CWeapon::IsMisfire() const
{	
	return bMisfire;
}
void CWeapon::Reload()
{
	OnZoomOut();
}


bool CWeapon::IsGrenadeLauncherAttached() const
{
	return (ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
			0 != (m_flagsAddOnState&CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher)) || 
			ALife::eAddonPermanent == m_eGrenadeLauncherStatus;
}

bool CWeapon::IsScopeAttached() const
{
	return (ALife::eAddonAttachable == m_eScopeStatus &&
			0 != (m_flagsAddOnState&CSE_ALifeItemWeapon::eWeaponAddonScope)) || 
			ALife::eAddonPermanent == m_eScopeStatus;

}

int CWeapon::ScopeIndexByItem(LPCSTR item_sect) const
{
	if (!item_sect)	return -1;
	for (u32 i = 0; i < m_scopes.size(); ++i)
		if (pSettings->line_exist(m_scopes[i], "scope_name") &&
			0 == xr_strcmp(pSettings->r_string(m_scopes[i], "scope_name"), item_sect))
			return (int)i;
	return -1;
}

shared_str CWeapon::GetCurrentScopeSection() const
{
	if (m_cur_scope < m_scopes.size())	return m_scopes[m_cur_scope];
	// attached but index unknown (legacy save / alife spawn): match the weapon's single scope_name to a section,
	// else return that scope_name (legacy per-item params) so the single-scope path keeps working.
	if (!m_scopes.empty() && m_sScopeName.size())
	{
		int i = ScopeIndexByItem(*m_sScopeName);
		if (i >= 0)	return m_scopes[i];
	}
	return m_sScopeName;
}

shared_str CWeapon::GetAttachedScopeName() const
{
	// the ATTACHED scope's addon item (its section's scope_name), so detach spawns the right object and the
	// inventory shows the right icon -- not the weapon's default scope_name.
	shared_str sc = GetCurrentScopeSection();
	if (sc.size() && sc != m_sScopeName && pSettings->line_exist(*sc, "scope_name"))
		return pSettings->r_string(*sc, "scope_name");
	return m_sScopeName;
}

bool CWeapon::IsSilencerAttached() const
{
	return (ALife::eAddonAttachable == m_eSilencerStatus &&
			0 != (m_flagsAddOnState&CSE_ALifeItemWeapon::eWeaponAddonSilencer)) || 
			ALife::eAddonPermanent == m_eSilencerStatus;
}

bool CWeapon::GrenadeLauncherAttachable()
{
	return (ALife::eAddonAttachable == m_eGrenadeLauncherStatus);
}
bool CWeapon::ScopeAttachable()
{
	return (ALife::eAddonAttachable == m_eScopeStatus);
}
bool CWeapon::SilencerAttachable()
{
	return (ALife::eAddonAttachable == m_eSilencerStatus);
}

shared_str wpn_scope				= "wpn_scope";
shared_str wpn_silencer				= "wpn_silencer";
shared_str wpn_grenade_launcher		= "wpn_launcher";




void CWeapon::UpdateHUDAddonsVisibility()
{//actor only
	if(!GetHUDmode())										return;

//.	return;

	if(ScopeAttachable())
	{
		HudItemData()->set_bone_visible(wpn_scope, IsScopeAttached() );
	}

	if(m_eScopeStatus==ALife::eAddonDisabled )
	{
		HudItemData()->set_bone_visible(wpn_scope, FALSE, TRUE );
	}else
		if(m_eScopeStatus==ALife::eAddonPermanent)
			HudItemData()->set_bone_visible(wpn_scope, TRUE, TRUE );

	if(SilencerAttachable())
	{
		HudItemData()->set_bone_visible(wpn_silencer, IsSilencerAttached());
	}
	if(m_eSilencerStatus==ALife::eAddonDisabled )
	{
		HudItemData()->set_bone_visible(wpn_silencer, FALSE, TRUE);
	}
	else
		if(m_eSilencerStatus==ALife::eAddonPermanent)
			HudItemData()->set_bone_visible(wpn_silencer, TRUE, TRUE);

	if(GrenadeLauncherAttachable())
	{
		HudItemData()->set_bone_visible(wpn_grenade_launcher, IsGrenadeLauncherAttached());
	}
	if(m_eGrenadeLauncherStatus==ALife::eAddonDisabled )
	{
		HudItemData()->set_bone_visible(wpn_grenade_launcher, FALSE, TRUE);
	}else
		if(m_eGrenadeLauncherStatus==ALife::eAddonPermanent)
			HudItemData()->set_bone_visible(wpn_grenade_launcher, TRUE, TRUE);

}

// ---- Gunslinger world-model bone visibility (xr_BoneUtils.pas: SetWorldModelBoneStatus) ----
// Silent by design: one config lists bones shared across the hud and world .ogf, which don't carry the
// same set (the world model has no separate mag/rail meshes on some weapons), so a missing bone is a
// skip, not an assert -- exactly how the hud path treats it.
void CWeapon::gwr_SetWorldBone(IKinematics* K, LPCSTR bone, BOOL show)
{
	if (!K || !bone || !bone[0])	return;
	u16 bid = K->LL_BoneID(bone);
	if (bid == BI_NONE)				return;
	if (K->LL_GetBoneVisible(bid) != show)
		K->LL_SetBoneVisible(bid, show, TRUE);
}

// Comma-separated list -> world model. Mirrors CWeaponMagazined::gwr_SetBones' parsing.
void CWeapon::gwr_SetWorldBonesCSV(IKinematics* K, LPCSTR csv, BOOL show)
{
	if (!K || !csv || !csv[0])	return;
	string256 name;
	LPCSTR p = csv;
	while (*p)
	{
		while (*p == ' ' || *p == ',')	++p;			// skip separators/space
		LPCSTR s = p;
		while (*p && *p != ',')			++p;
		u32 n = (u32)(p - s);
		while (n && s[n-1] == ' ')		--n;			// trim trailing space
		if (n && n < sizeof(name))
		{
			strncpy_s(name, sizeof(name), s, n);  name[n] = 0;
			gwr_SetWorldBone(K, name, show);
		}
	}
}

// Static + per-upgrade bone lists applied to the WORLD visual. Same sources and same order as the hud
// path (CWeaponMagazined::gwr_UpdateBones): def_hide_bones then def_show_bones, then each installed
// upgrade in install order, reading BOTH its effect section (the `section` key, where GS keeps them)
// and the node itself (older CS style); hide first, then show, so show wins on overlap.
// Split a comma-separated bone list into `out` (appends, de-duplicated). Same parsing rules as
// gwr_SetBones, kept separate so callers can reason about a list without touching the models.
void CWeapon::gwr_CollectBoneNames(LPCSTR csv, xr_vector<shared_str>& out)
{
	if (!csv || !csv[0])	return;
	string256 name;
	LPCSTR p = csv;
	while (*p)
	{
		while (*p == ' ' || *p == ',')	++p;
		LPCSTR s = p;
		while (*p && *p != ',')			++p;
		u32 n = (u32)(p - s);
		while (n && s[n-1] == ' ')		--n;
		if (n && n < sizeof(name))
		{
			strncpy_s(name, sizeof(name), s, n);  name[n] = 0;
			shared_str b = name;
			if (std::find(out.begin(), out.end(), b) == out.end())	out.push_back(b);
		}
	}
}

void CWeapon::gwr_UpdateWorldBones(IKinematics* K, bool force)
{
	if (!K)	return;

	// Attachment-state signature: everything below that can change at runtime. The per-frame caller only
	// does the work when one of these flipped -- an upgrade install goes through the forced path instead.
	shared_str cur_scope = GetCurrentScopeSection();
	u32 sig =  (IsScopeAttached()						? 1u : 0u)
			| ((ScopeIllumValue() > 0.f)				? 2u : 0u)
			| ((m_bLaserInstalled && m_bLaserEnabled && !LaserSurgeOff())	? 4u : 0u)	// the emission puts it out (same as the hud)
			| ((m_bFlashInstalled && m_bFlashEnabled)	? 8u : 0u)
			| (IsBayonetActive()						? 16u : 0u)
			| (IsGrenadeLauncherAttached()				? 32u : 0u)		// def_hide_bones_override_when_gl_attached
			| (u32(cur_scope.size() ? cur_scope._get()->dwCRC : 0) << 6);
	// ...and the two things the pass READS that used to be outside it. The upgrade list is where
	// every show_bones comes from, and the model is what they are written to: if this ever runs with
	// the list still empty, or against a visual that is replaced afterwards, def_hide_bones takes the
	// attachment bones off and the recorded signature stops anyone from ever putting them back. That
	// is what a level change did -- the launcher, the laser and the tactical grip stayed hidden on
	// the third-person model until an unrelated flip (aiming, the torch) happened to change the
	// signature.
	u32 up_crc = 0;
	for (const shared_str& u : m_upgrades)
		if (u.size())	up_crc ^= u._get()->dwCRC;
	sig ^= up_crc * 2654435761u;					// Knuth's mixer, we only need "did it change"
	sig ^= u32((uintptr_t)K) * 2246822519u;			// a new model instance is a new set of bones

	if (!force && sig == m_gwr_world_bones_sig)	return;
	m_gwr_world_bones_sig = sig;

	const shared_str& wsect = cNameSect();
	if (pSettings->line_exist(wsect, "def_hide_bones"))	gwr_SetWorldBonesCSV(K, pSettings->r_string(wsect, "def_hide_bones"), FALSE);
	if (pSettings->line_exist(wsect, "def_show_bones"))	gwr_SetWorldBonesCSV(K, pSettings->r_string(wsect, "def_show_bones"), TRUE);

	// Mirrors the hud path: remember which bones an upgrade NAMED, so the recursive show_bones collateral
	// can be undone below (set_bone_visible recurses, so revealing a parent reveals its whole subtree).
	xr_vector<shared_str> shown;
	if (pSettings->line_exist(wsect, "def_show_bones"))
		gwr_CollectBoneNames(pSettings->r_string(wsect, "def_show_bones"), shown);
	for (const shared_str& up : m_upgrades)
	{
		if (!up.size())	continue;
		shared_str esect = pSettings->line_exist(up, "section") ? (shared_str)pSettings->r_string(up, "section") : up;
		const shared_str srcs[2] = { esect, up };
		for (const shared_str& s : srcs)
		{
			if (!s.size())	continue;
			if (pSettings->line_exist(s, "hide_bones"))				gwr_SetWorldBonesCSV(K, pSettings->r_string(s, "hide_bones"), FALSE);
			if (pSettings->line_exist(s, "hide_bones_override"))	gwr_SetWorldBonesCSV(K, pSettings->r_string(s, "hide_bones_override"), FALSE);
			if (pSettings->line_exist(s, "show_bones"))
			{
				LPCSTR csv = pSettings->r_string(s, "show_bones");
				gwr_SetWorldBonesCSV(K, csv, TRUE);
				gwr_CollectBoneNames(csv, shown);
			}
		}
	}

	// addon-conditional OVERRIDES, a separate pass AFTER the loop like the hud path and like GS
	// (inline they would be undone by the same upgrade's show_bones)
	for (const shared_str& up : m_upgrades)
	{
		if (!up.size())	continue;
		shared_str esect = pSettings->line_exist(up, "section") ? (shared_str)pSettings->r_string(up, "section") : up;
		const shared_str srcs[2] = { esect, up };
		for (const shared_str& s : srcs)
		{
			if (!s.size())	continue;
			if (IsSilencerAttached() && pSettings->line_exist(s, "hide_bones_override_when_silencer_attached"))
				gwr_SetWorldBonesCSV(K, pSettings->r_string(s, "hide_bones_override_when_silencer_attached"), FALSE);
			if (IsScopeAttached() && pSettings->line_exist(s, "hide_bones_override_when_scope_attached"))
				gwr_SetWorldBonesCSV(K, pSettings->r_string(s, "hide_bones_override_when_scope_attached"), FALSE);
			if ((m_eGrenadeLauncherStatus == ALife::eAddonPermanent || IsGrenadeLauncherAttached())
				&& pSettings->line_exist(s, "hide_bones_override_when_gl_attached"))
				gwr_SetWorldBonesCSV(K, pSettings->r_string(s, "hide_bones_override_when_gl_attached"), FALSE);
		}
	}

	// re-hide every def_hide_bones entry nobody named (undo the recursive collateral)
	if (pSettings->line_exist(wsect, "def_hide_bones"))
	{
		xr_vector<shared_str> hide_list;
		gwr_CollectBoneNames(pSettings->r_string(wsect, "def_hide_bones"), hide_list);
		for (const shared_str& b : hide_list)
			if (std::find(shown.begin(), shown.end(), b) == shown.end())
				gwr_SetWorldBonesCSV(K, *b, FALSE);
	}

	// ---- attachment state, same passes the hud path runs after the upgrade loop ----
	// parts the launcher replaces -- same pass as the hud path (GS def_hide_bones_override_when_gl_attached)
	if ((m_eGrenadeLauncherStatus == ALife::eAddonPermanent || IsGrenadeLauncherAttached())
		&& pSettings->line_exist(wsect, "def_hide_bones_override_when_gl_attached"))
		gwr_SetWorldBonesCSV(K, pSettings->r_string(wsect, "def_hide_bones_override_when_gl_attached"), FALSE);

	// def_hide_bones above hides EVERY optional scope bone, so without this the world model never shows the
	// mounted optic: re-show the ATTACHED scope's own `bones` (per-scope section, weapon scope_bones fallback).
	// Hide EVERY other listed scope's bones first: a rail upgrade that names the mounts in its own show_bones
	// (winchester/protecta: `show_bones = rail, scope1..4`) would otherwise leave all four optics on the model.
	for (const shared_str& sc : m_scopes)
		if (sc.size() && sc != cur_scope && pSettings->line_exist(*sc, "bones"))
			gwr_SetWorldBonesCSV(K, pSettings->r_string(*sc, "bones"), FALSE);

	LPCSTR scope_bones = (cur_scope.size() && pSettings->line_exist(*cur_scope, "bones"))
							? pSettings->r_string(*cur_scope, "bones")
							: (pSettings->line_exist(wsect, "scope_bones") ? pSettings->r_string(wsect, "scope_bones") : nullptr);
	if (scope_bones)
		gwr_SetWorldBonesCSV(K, scope_bones, IsScopeAttached() ? TRUE : FALSE);
	else if (cur_scope.size() && !IsScopeAttached() && pSettings->line_exist(*cur_scope, "bones"))
		gwr_SetWorldBonesCSV(K, pSettings->r_string(*cur_scope, "bones"), FALSE);


	// what the mount does to the rest of the weapon while this optic is on (GS per-scope keys) --
	// same pass as the hud path in CWeaponMagazined::gwr_UpdateBones
	if (cur_scope.size() && IsScopeAttached())
	{
		if (pSettings->line_exist(*cur_scope, "overriding_hide_bones"))
			gwr_SetWorldBonesCSV(K, pSettings->r_string(*cur_scope, "overriding_hide_bones"), FALSE);
		if (pSettings->line_exist(*cur_scope, "overriding_show_bones"))
			gwr_SetWorldBonesCSV(K, pSettings->r_string(*cur_scope, "overriding_show_bones"), TRUE);
	}

	// reticle illumination bones: only while a scope is on AND brightness > 0
	LPCSTR illum_bones = (cur_scope.size() && pSettings->line_exist(*cur_scope, "scope_illum_bones"))
							? pSettings->r_string(*cur_scope, "scope_illum_bones")
							: (pSettings->line_exist(wsect, "scope_illum_bones") ? pSettings->r_string(wsect, "scope_illum_bones") : nullptr);
	if (illum_bones)
		gwr_SetWorldBonesCSV(K, illum_bones, (IsScopeAttached() && ScopeIllumValue() > 0.f) ? TRUE : FALSE);

	// laser ray bone follows the toggle (symmetric -- a PERMANENT designator has no upgrade show_bones to
	// bring it back, see the matching block in CWeaponMagazined::UpdateHUDAddonsVisibility)
	if (m_bLaserInstalled && m_sLaserBone.size())
		gwr_SetWorldBonesCSV(K, m_sLaserRayBones.size() ? m_sLaserRayBones.c_str() : m_sLaserBone.c_str(),
							 (m_bLaserEnabled && !LaserSurgeOff()) ? TRUE : FALSE);

	// bayonet blade removed when a silencer/GL occupies the barrel
	if (m_bBayonetInstalled && !IsBayonetActive())
		gwr_SetWorldBonesCSV(K, m_sBayonetBone.size() ? m_sBayonetBone.c_str() : "knife", FALSE);

	// flashlight glow lens follows the on/off toggle (the device itself stays shown by show_bones)
	if (m_bFlashInstalled)
	{
		LPCSTR fb = pSettings->line_exist(wsect, "flashlight_bone") ? pSettings->r_string(wsect, "flashlight_bone") : "flash";
		gwr_SetWorldBonesCSV(K, fb, m_bFlashEnabled ? TRUE : FALSE);
	}
}

// Per-scope inventory-icon offset (GS keeps scope_x/scope_y inside each [scope_*_<wpn>] section, since
// every optic lands on a different part of the icon). Falls back to the weapon-level value loaded at
// Load() when the active scope section doesn't define one, so single-scope weapons are unchanged.
// HQ icons double the offset, matching how m_iScopeX/Y are read.
int CWeapon::GetScopeX()
{
	shared_str s = GetCurrentScopeSection();
	if (s.size() && pSettings->line_exist(*s, "scope_x"))
		return pSettings->r_s32(*s, "scope_x") * (GameConstants::GetUseHQ_Icons() ? 2 : 1);
	return m_iScopeX;
}

int CWeapon::GetScopeY()
{
	shared_str s = GetCurrentScopeSection();
	if (s.size() && pSettings->line_exist(*s, "scope_y"))
		return pSettings->r_s32(*s, "scope_y") * (GameConstants::GetUseHQ_Icons() ? 2 : 1);
	return m_iScopeY;
}

// The `visual` of every installed upgrade, applied in install order (the last one wins, exactly as
// when they are bought one after another). Silent when no upgrade names a model.
void CWeapon::gwr_ApplyUpgradeVisual()
{
	for (const shared_str& up : m_upgrades)
	{
		if (!up.size())	continue;
		shared_str esect = pSettings->line_exist(up, "section") ? (shared_str)pSettings->r_string(up, "section") : up;
		const shared_str srcs[2] = { esect, up };
		for (const shared_str& s : srcs)
		{
			if (!s.size())									continue;
			if (!pSettings->line_exist(s, "visual"))		continue;
			shared_str v = pSettings->r_string(s, "visual");
			if (v.size() && v != cNameVisual())				cNameVisual_set(v);
		}
	}
}

void CWeapon::UpdateAddonsVisibility()
{
	IKinematics* pWeaponVisual = smart_cast<IKinematics*>(Visual()); R_ASSERT(pWeaponVisual);

	u16  bone_id;
	UpdateHUDAddonsVisibility								();

	pWeaponVisual->CalculateBones_Invalidate				();

	// GS bone lists FIRST, so the stock addon logic below (scope/silencer/GL) still has the final say
	// on wpn_scope/wpn_silencer/wpn_launcher -- same ordering the hud path uses.
	gwr_UpdateWorldBones									(pWeaponVisual);

	bone_id = pWeaponVisual->LL_BoneID					(wpn_scope);
	if(ScopeAttachable())
	{
		if(IsScopeAttached())
		{
			if(!pWeaponVisual->LL_GetBoneVisible		(bone_id))
			pWeaponVisual->LL_SetBoneVisible				(bone_id,TRUE,TRUE);
		}else{
			if(pWeaponVisual->LL_GetBoneVisible				(bone_id))
				pWeaponVisual->LL_SetBoneVisible			(bone_id,FALSE,TRUE);
		}
	}
	if(m_eScopeStatus==ALife::eAddonDisabled && bone_id!=BI_NONE && 
		pWeaponVisual->LL_GetBoneVisible(bone_id) )
	{
		pWeaponVisual->LL_SetBoneVisible					(bone_id,FALSE,TRUE);
//		Log("scope", pWeaponVisual->LL_GetBoneVisible		(bone_id));
	}
	bone_id = pWeaponVisual->LL_BoneID						(wpn_silencer);
	if(SilencerAttachable())
	{
		if(IsSilencerAttached()){
			if(!pWeaponVisual->LL_GetBoneVisible		(bone_id))
				pWeaponVisual->LL_SetBoneVisible			(bone_id,TRUE,TRUE);
		}else{
			if( pWeaponVisual->LL_GetBoneVisible			(bone_id))
				pWeaponVisual->LL_SetBoneVisible			(bone_id,FALSE,TRUE);
		}
	}
	if(m_eSilencerStatus==ALife::eAddonDisabled && bone_id!=BI_NONE && 
		pWeaponVisual->LL_GetBoneVisible(bone_id) )
	{
		pWeaponVisual->LL_SetBoneVisible					(bone_id,FALSE,TRUE);
//		Log("silencer", pWeaponVisual->LL_GetBoneVisible	(bone_id));
	}

	bone_id = pWeaponVisual->LL_BoneID						(wpn_grenade_launcher);
	if(GrenadeLauncherAttachable())
	{
		if(IsGrenadeLauncherAttached())
		{
			if(!pWeaponVisual->LL_GetBoneVisible		(bone_id))
				pWeaponVisual->LL_SetBoneVisible			(bone_id,TRUE,TRUE);
		}else{
			if(pWeaponVisual->LL_GetBoneVisible				(bone_id))
				pWeaponVisual->LL_SetBoneVisible			(bone_id,FALSE,TRUE);
		}
	}
	if(m_eGrenadeLauncherStatus==ALife::eAddonDisabled && bone_id!=BI_NONE && 
		pWeaponVisual->LL_GetBoneVisible(bone_id) )
	{
		pWeaponVisual->LL_SetBoneVisible					(bone_id,FALSE,TRUE);
//		Log("gl", pWeaponVisual->LL_GetBoneVisible			(bone_id));
	}
	

	pWeaponVisual->CalculateBones_Invalidate				();
	pWeaponVisual->CalculateBones							(TRUE);
}


void CWeapon::InitAddons()
{
}

float CWeapon::CurrentZoomFactor()
{
	return IsScopeAttached() ? m_zoom_params.m_fScopeZoomFactor : m_zoom_params.m_fIronSightZoomFactor;
};


void CWeapon::OnZoomIn()
{
	// GS CanAimNow (WeaponAdditionalBuffer.pas:900): aiming is refused outright for the whole scene.
	// We used to only force an unzoom on the next frame, so the sight still flicked up on every press.
	if (SuicideBlocksAim())				return;

	m_zoom_params.m_bIsZoomModeNow		= true;
	m_zoom_params.m_fCurrentZoomFactor	= CurrentZoomFactor();

	// The lens block is re-derived here, not just on scope attach / save load: it is now also fed by the
	// INSTALLED UPGRADES (the gauss's `zoom` node turns 1 fixed step into 5 between 5x and 30x), and an
	// upgrade bought at a mechanic never touches the scope, so nothing else would refresh it. Without
	// this the first aim after the upgrade still ran on the base numbers and the wheel then snapped the
	// magnification across as soon as ChangeLensStep re-read them.
	LoadLensFactorParams				();
	clamp								(m_lens_step, 0, m_lens_steps);
	// the brightness block too, for the same reason: the gauss buys it with an upgrade, and after a save
	// load it was read before the upgrades were back (see LoadScopeIllumParams)
	LoadScopeIllumParams				();
	ApplyScopeIllumUI					();
	// ...and START the aim at the step the player actually picked. m_fLensPos is the TRAVELLING position
	// (GS lens_speed); raising the sights must show that power at once -- only a wheel change mid-aim is
	// worth ramping. A stale position left over from the old step count was what made the very first aim
	// come up at full magnification and then dive to the minimum on the first wheel click.
	m_fLensPos							= (m_lens_steps > 0) ? (float(m_lens_step) / float(m_lens_steps)) : 0.f;
	m_dwLensGyroSndTm					= 0;
	// GS IsLastZoomAlter (collimator.pas:132): if the previous aim ENDED in the alter pose, come back
	// straight into it instead of the normal one. The blend factor is set to 1 rather than ramped --
	// this is a continuation of the pose the player left, not a fresh toggle, so it must not play the
	// switch transition on every re-aim.
	if (m_bAlterZoomLast && IsAlterZoomAllowed())
	{
		m_bAlterZoom		= true;
		m_fAlterZoomFactor	= 1.f;
	}

	RefreshZoomDOF						();
}

// GS ReadLensDOFVector (ActorDOF.pas:353): the hud section carries the weapon's lens DOF, and the
// section of the scope ACTUALLY ATTACHED gets the last word -- different optics focus differently,
// and the scope can be swapped between aims, so this is resolved here rather than at Load.
Fvector CWeapon::LensDof() const
{
	Fvector v = m_zoom_params.m_LensDof;
	shared_str sc = GetCurrentScopeSection();
	if (sc.size() && pSettings->section_exist(sc))
	{
		v.x = READ_IF_EXISTS(pSettings, r_float, *sc, "lens_dof_near",  v.x);
		v.y = READ_IF_EXISTS(pSettings, r_float, *sc, "lens_dof_focus", v.y);
		v.z = READ_IF_EXISTS(pSettings, r_float, *sc, "lens_dof_far",   v.z);
	}
	return v;
}

// GS RefreshZoomDOF (ActorDOF.pas:96). Which DOF an aim applies depends on what you are looking
// through, and the LENS branch comes first, exactly as in GS:
//   * PiP scope, normal pose  -> lens_dof_*: the lens image stays sharp, the world around it blurs
//   * no scope (iron sights)  -> the ordinary zoom_dof_*
//   * plain 2D scope / alter pose (lens faded out) -> nothing, so whatever is applied eases back out
// Called on aim-in and whenever the answer can change mid-aim (the alter-pose toggle turns the lens
// off and on, see [alter zoom]).
// Speed for the flat (2D) scope's DOF: UpdateDof moves by td*speed of the whole distance per frame,
// so anything this large lands in a single frame.
static const float SCOPE_2D_DOF_SNAP = 1000.f;

void CWeapon::RefreshZoomDOF()
{
	if (!IsZoomed())	return;

	// ...the lens-off prism mode too: the world round the tube blurs as with the 3D lens, and the renderer keeps
	// the glass sharp (r__dsgraph_render.cpp g_scope_glass_hole -> dof_scope_hole)
	if ((IsLensedScope() || IsScopePrismCfg()) && !m_bAlterZoom)
	{
		GamePersistent().SetEffectorDOF	(LensDof(), m_zoom_params.m_fZoomInDofSpeed);
		return;
	}
	if (m_zoom_params.m_bZoomDofEnabled && !IsScopeAttached())
	{
		GamePersistent().SetEffectorDOF	(m_zoom_params.m_ZoomDof, m_zoom_params.m_fZoomInDofSpeed);
		return;
	}
	// no-op when nothing was applied (RestoreEffectorDOF checks m_dof_changed)
	// ...and snapped when what is being taken away is the flat scope's DOF (the alter pose drops the
	// picture at once): see UpdateScopePPZoom.
	GamePersistent().RestoreEffectorDOF	(m_bScope2DDofSet ? SCOPE_2D_DOF_SNAP : m_zoom_params.m_fZoomOutDofSpeed);
}

void CWeapon::OnZoomOut()
{
	m_zoom_params.m_bIsZoomModeNow		= false;
	m_zoom_params.m_fCurrentZoomFactor	= g_fov;
	m_bZoomToggleWanted					= false;	// leaving aim cancels any queued toggle aim-in
	// GS SetLastZoomAlter: remember which of the two aim poses the player left, so the next aim returns
	// to it (only while the scope still offers one -- see OnZoomIn).
	if (IsAlterZoomAllowed())			m_bAlterZoomLast = m_bAlterZoom;
	m_bAlterZoom						= false;	// GS: the second aim pose ends with the aim itself
	// leaving aim: forget any "sprint already entered" state (it can be stale-true through the aim-out
	// transition, which owns the idle slot). So sprinting straight out of aim always plays the enter anim
	// (anm_idle_sprint_start) instead of snapping into the loop. Pairs with the m_bPrevSprint edge check.
	m_bSprintStarted					= false;
	m_bPrevSprint						= false;
	StopScopeNV							();			// the optic's nightvision belongs to the aim, like GS's zoom ppe
	StopScopeDetector					();			// ...and so does its alive detector (CWeaponBinoculars does the same)

	// GS WeaponEvents.pas:1895 -- leaving aim eases the DOF back out over its OWN (slower) speed,
	// which is most of what made vanilla's flat 0.2s in/out feel wrong next to GS.
	GamePersistent().RestoreEffectorDOF	(m_bScope2DDofSet ? SCOPE_2D_DOF_SNAP : m_zoom_params.m_fZoomOutDofSpeed);	// the flat scope's DOF leaves with its picture
	ResetSubStateTime					();
}

// Where in the aim rotation the magnification starts arriving. Lower = the view begins growing into
// the optic earlier and the whole move is longer: at 0.25 of a ~0.25s zoom_rotate_time it spans some
// 190ms. It still ENDS exactly where it always did, at the top of the rotation.
static const float SCOPE_FADE_START = 0.25f;

// 0..1 along that stretch, SMOOTHERSTEP (6k^5-15k^4+10k^3), not the usual smoothstep. Both are flat in
// VALUE at the ends, but smoothstep's acceleration is still -6 the instant it lands: the fov decelerates
// and then that deceleration itself stops dead, which is the "it halts abruptly at the end" you feel on a
// ramp this short. Smootherstep zeroes the second derivative too, so the move eases out of its own
// braking -- at both ends, hence the exit gets it for free.
// Runs in BOTH directions: m_fZoomRotationFactor decays back to 0 after the aim is released, so the
// same curve carries the zoom out. m_bScopeFadeActive is what keeps that honest -- see UpdateScopeFade.
float CWeapon::ScopeFadeFactor() const
{
	// The backup 1x sight magnifies nothing -- but it does not arrive instantly either. m_bAlterZoom
	// flips on the keypress while the weapon spends alter_zoom_time travelling between the two aim
	// poses, so reading the flag dropped the whole magnification in one frame and put it back the same
	// way. Ride the pose blend instead: the world zoom leaves as the eye leaves the optic and comes
	// back as it returns, which is also what puts it in step with the 2D picture.
	const float alter = AlterZoomBlend();
	if (alter >= 1.f)				return 0.f;
	if (!IsZoomed() && !m_bScopeFadeActive)	return 0.f;	// never got in: there is nothing to ease out
	const float f = m_zoom_params.m_fZoomRotationFactor;
	if (f <= SCOPE_FADE_START)			return 0.f;
	float k = (f - SCOPE_FADE_START) / (1.f - SCOPE_FADE_START);
	clamp						(k, 0.f, 1.f);
	return k * k * k * (k * (k * 6.f - 15.f) + 10.f) * (1.f - alter);	// smootherstep
}

// The aim rotation factor alone cannot tell an aim-out apart from the frame the ALTER pose is entered
// or left -- OnZoomOut clears the alter flag and the zoom flag in one call while the factor is still
// ~1. Reading it blind there would push the magnified fov in for a frame and then decay it: exactly
// the aim-out click the old `factor > 0.999` gate existed to avoid. So the fade is armed only while
// the optic is genuinely being looked through, and disarmed the moment it is not.
// The 2D picture used to appear the very frame m_fZoomRotationFactor reached 1. That factor runs on
// zoom_rotate_time, which is usually shorter than the aim-in animation, so the scope -- and the
// weapon vanishing behind it -- arrived while the hands were visibly still moving. Hold it for a
// short beat after the ramp ends; scope_2d_show_delay (seconds, scope section first) tunes it.
bool CWeapon::Scope2DReady() const
{
	return m_dwScope2DReadyAt && Device.dwTimeGlobal >= m_dwScope2DReadyAt;
}

void CWeapon::UpdateScopeFade()
{
	{
		// The ALTER pose counts as a rotation of its own. Flipping back to the main optic clears
		// m_bAlterZoom at once, but the weapon is still travelling between the two aim poses for
		// alter_zoom_time -- and the picture used to be back on screen for all of it, because the delay
		// had been armed long ago and Scope2DReady was still true. A 3D lens has no such seam: it rides
		// the pose home and only then fills the tube. Hold the arming until the blend is fully out
		// past HALFWAY (the eased blend, so it is half of what the eye sees and not half of a raw timer)
		// and the usual scope_2d_show_delay then runs from THERE: the optic is most of the way back
		// before anything is drawn in it, without waiting out the whole travel.
		if (IsZoomed() && !IsRotatingToZoom() && !IsAlterZoom() && AlterZoomBlend() <= 0.5f)
		{
			if (!m_dwScope2DReadyAt)
			{
				shared_str sc = GetCurrentScopeSection();
				float d = (sc.size() && pSettings->line_exist(*sc, "scope_2d_show_delay"))
						? pSettings->r_float(*sc, "scope_2d_show_delay")
						: READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_2d_show_delay", 0.04f);
				clamp			(d, 0.f, 1.f);
				m_dwScope2DReadyAt = Device.dwTimeGlobal + u32(1000.f * d);
			}
		}
		else
			m_dwScope2DReadyAt = 0;
	}

	const float f = m_zoom_params.m_fZoomRotationFactor;
	if (IsAlterZoom())					m_bScopeFadeActive = false;
	else if (IsZoomed() && f > SCOPE_FADE_START)	m_bScopeFadeActive = true;
	else if (f <= SCOPE_FADE_START)			m_bScopeFadeActive = false;
}

// How much the look must slow down while aiming THIS optic.
float CWeapon::AimSenseScale() const
{
	// A plain 2D scope or iron sights zoom the camera itself, and IR_OnMouseMove's own f_fov/g_fov
	// term already carries exactly that ratio -- there is nothing to add here.
	// With the camera left wide of the optic's full power the engine's f_fov/g_fov term is short, so the
	// slowdown has to come from the eyepiece factor instead.
	{
		const float dz = Scope2DDigitalZoom();
		if (dz > 1.001f)
		{
			// The camera's share is already in IR_OnMouseMove's f_fov/g_fov term for a plain 2D scope,
			// so only the eyepiece's share is left to apply. An optic with a lens config gets its share
			// through the late fov override, which that term never sees -- there the whole thing is
			// ours to apply.
			return IsLensedScopeCfg() ? (1.f / Scope2DTotalZoom()) : (1.f / dz);
		}
	}
	if (!IsZoomed() || !IsLensedScopeCfg())		return 1.f;
	// The alter (backup 1x) pose magnifies nothing, and ZoomMouseSenseKoef already falls back to the
	// weapon's own value there.
	if (IsAlterZoom())				return ZoomMouseSenseKoef();
	// 3D lens ON: the main view stays wide (all the magnification lives in the lens), so f_fov/g_fov is
	// ~1 and the configured koef is the whole slowdown -- the case GS tuned its numbers for.
	if (IsLensedScope())				return ZoomMouseSenseKoef();
	// Lens OFF: the same optic magnifies the WHOLE SCREEN instead, through the late fov override in
	// CGamePersistent::ComputeLensFrame -- which the camera's f_fov never sees, so the mouse code has no
	// idea the world just got 8x bigger and the koef alone (0.3 on the G36) is far too weak. Use the real
	// fov ratio, on the same ramp the override follows, so the slowdown arrives together with the
	// magnification instead of stepping in after it.
	const float lens = GetWorldLensFOV();
	if (lens <= 0.f)				return ZoomMouseSenseKoef();
	extern float g_fov;
	if (g_fov <= 0.f)				return 1.f;
	const float cur = g_fov + (lens - g_fov) * ScopeFadeFactor();
	// A magnification is a ratio of TANGENTS (Scope2DTotalZoom has the story), not of fovs: the plain
	// cur/g_fov fell short of the power more the stronger the optic -- 1.53x of slowdown for a world zoomed
	// 1.68x, 3.6x for 4.2x -- so the look through a fake 3D optic ran faster than the picture moved.
	const float t_cur = tanf(deg2rad(cur) * 0.5f), t_base = tanf(deg2rad(g_fov) * 0.5f);
	if (t_base <= EPS_S)			return 1.f;
	// ...and the lens-off prism mode's eyepiece adds its own share on top of the world's (ScopePrismLensZoom)
	return t_cur / t_base / ScopePrismLensZoom();
}

CUIWindow* CWeapon::ZoomTexture()
{
	if (UseScopeTexture())
		return m_UIScope;
	else
		return NULL;
}

// A lensed (3D PiP) scope must NOT use the vanilla 2D scope texture -- returning false here cascades:
// ZoomTexture()->NULL, so need_renderable() keeps the weapon visible, RenderHud stays on, and
// render_item_ui_query() stops drawing the full-screen 2D scope. The 3D lens ($user$scope) takes over.
// A collimator rides the same cascade to stay visible, but without any lens (see IsCollimatorScope).
bool CWeapon::UseScopeTexture()
{
	return !IsLensedScope() && !IsCollimatorScope() && !IsScopePrismCfg();
}

// The 3D lens switched OFF in the options. Instead of the stock 2D scope (the weapon hidden behind a
// full-screen picture), a magnifying optic then works the way the Rakurs prism sight does: the weapon and
// its eyepiece stay, the eyepiece glass cuts the hud out (models_zoom.s l_special, the prism's mask passes)
// so the world -- already drawn at the optic's magnification, ComputeLensFrame's lens-off branch -- shows
// through it, and the lens itself draws nothing but its reticle (model_scope_lense.ps, m_collim_prism.w).
// R2 and R3: the eyepiece's cut exists there (r__dsgraph_render.cpp). lens_off_prism = false keeps an optic on the 2D
// picture. Night optics and the gauss take part too: their lens shader works on the picture, so the one
// world render of the frame is copied for it (IsScopePrismCapture) -- still no second view.
bool CWeapon::IsScopePrismCfg() const
{
	if (IsLensedScope())								return false;	// the real 3D lens is on
	extern u32 g_scope_mode;											// the options' scope mode: 1 = fake 3D
	if (g_scope_mode != 1)								return false;	// (console_commands.cpp CCC_ScopeMode)
	if (!IsLensedScopeCfg())							return false;	// not a magnifying optic
	if (!psDeviceFlags.test(rsR2|rsR3))					return false;
	shared_str sc = GetCurrentScopeSection();
	if (sc.size() && pSettings->line_exist(*sc, "lens_off_prism"))
		return !!pSettings->r_bool(*sc, "lens_off_prism");
	return !!READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "lens_off_prism", TRUE);
}

// On from the first moment of the aim to the last of the aim-out, and through the walk to and from the alter
// pose: the lens fades in and out over the cut (black -> the world, like the 3D lens over the tube), so the
// cut has to be there for the whole of it, or the eyepiece would pop.
bool CWeapon::IsScopePrismNow() const
{
	if (!IsScopePrismCfg())								return false;
	if (AlterZoomBlend() >= 1.f)						return false;
	return IsZoomed() || GetInertionAimFactor() > 0.001f;
}


// GS IsLensedScopeInstalled: the currently-attached scope (its addon section) is flagged need_lens_frame.
// Fallback to the weapon section (for a permanent/built-in lensed optic). Only true while a scope is on.
// The raw config test: "this optic is a PiP scope as far as the configs are concerned", ignoring the
// options switch. Needed because with the lens turned OFF the weapon is still a lensed scope in every
// way that matters to the ZOOM -- it just gets the magnification as a flat world FOV instead of a lens.
bool CWeapon::IsLensedScopeCfg() const
{
	if (!IsScopeAttached())	return false;
	if (IsGrenadeMode())	return false;	// aiming the GL ladder sight -- the scope zoom/lens must NOT apply
	shared_str sc = GetCurrentScopeSection();
	if (sc.size() && pSettings->line_exist(*sc, "need_lens_frame"))
		return !!pSettings->r_bool(*sc, "need_lens_frame");
	return READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "need_lens_frame", FALSE);
}

bool CWeapon::IsLensedScope() const
{
	// The options switch. Everything else about the lens -- UseScopeTexture, need_renderable, the
	// double-render, the DOF, the mouse-sense koef, the scope detector -- asks this one function, so
	// saying "no" here restores the stock 2D scope wholesale. GS gates the same way, in its
	// LensConditions (collimator.pas:82) and IsForceHideZoomTexture (:496).
	// The MAGNIFICATION is deliberately NOT part of this -- see CGamePersistent::ComputeLensFrame.
	// R1 has no render target to put the lens picture in: $user$scope is created by CRenderTarget in
	// the R2/R3 trees only, so on R1 the lens material sampled nothing and the optic went black.
	// Force the stock 2D scope there -- same test the options menu already applies to the checkbox.
	extern bool gwr_render_is_r1();
	if (gwr_render_is_r1())					return false;
	return !!psActorFlags.test(AF_LENS_3D) && IsLensedScopeCfg();
}

// GS `collimator`: a red-dot sight. Its reticle is part of the weapon MODEL, so the vanilla 2D scope path
// (which hides the weapon behind a full-screen picture) is wrong, and so is the PiP lens (nothing to
// magnify at 1x). This is the third mode: weapon + HUD stay visible, no lens, no world zoom.
bool CWeapon::IsCollimatorScope() const
{
	if (!IsScopeAttached())	return false;
	if (IsGrenadeMode())	return false;	// aiming the GL ladder sight -- the scope must not apply
	shared_str sc = GetCurrentScopeSection();
	if (sc.size() && pSettings->line_exist(*sc, "collimator"))
		return !!pSettings->r_bool(*sc, "collimator");
	return READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "collimator", FALSE);
}

// A real red dot's glass is coated to reflect the emitter's colour back at the eye, so the world seen
// through it takes the complementary cast. Not tied to the aim or the GL ladder: the glass is there
// whenever the optic is, and the reticle is a separate model that draws over it untinted.
Fvector CWeapon::CollimatorTint() const
{
	Fvector tint;
	tint.set(128.f, 128.f, 128.f);
	shared_str sect = CollimatorParamSection("collimator_tint");
	if (sect.size())
		tint = pSettings->r_fvector3(*sect, "collimator_tint");

	clamp(tint.x, 0.f, 255.f);
	clamp(tint.y, 0.f, 255.f);
	clamp(tint.z, 0.f, 255.f);
	return tint;
}

// The same coating seen from the eye's side: the glass mirrors the sky in the coating's colour, the way a
// fully glossy coloured specular would. The aim slides the strength from its hip value to its aim value,
// so the mirror does not wash out the view through it. No collimator_reflect = no reflection.
Fvector4 CWeapon::CollimatorReflect() const
{
	Fvector4 res;
	res.set(0.f, 0.f, 0.f, 0.25f);
	shared_str sf = CollimatorParamSection("collimator_reflect_f0");
	if (sf.size())
		res.w = pSettings->r_float(*sf, "collimator_reflect_f0");
	clamp(res.w, 0.f, 1.f);

	Fvector col;
	if (CollimatorReflectColor("collimator_reflect", col))
	{
		const float k = CollimatorReflectStrength();
		res.x = col.x * k;
		res.y = col.y * k;
		res.z = col.z * k;
	}
	return res;
}

// The same mirror where the sun does not reach it: the sky's own light (the weather's hemi colour), in a
// colour of its own -- a coloured specular with no map. Shares the strength, F0, curve and contrast.
Fvector4 CWeapon::CollimatorReflectIndirect() const
{
	Fvector4 res;
	res.set(0.f, 0.f, 0.f, 0.f);
	Fvector col;
	if (CollimatorReflectColor("collimator_reflect_indirect", col))
	{
		const float k = CollimatorReflectStrength();
		res.set(col.x * k, col.y * k, col.z * k, 0.f);
	}
	return res;
}

Fvector4 CWeapon::CollimatorCube() const
{
	float curve = 1.f;
	shared_str sc = CollimatorParamSection("collimator_reflect_cube_curve");
	if (sc.size())
		curve = pSettings->r_float(*sc, "collimator_reflect_cube_curve");
	clamp(curve, 0.f, 10.f);
	Fvector4 res;
	res.set(curve, 0.f, 0.f, 0.f);
	return res;
}

// collimator_reflect_strength = hip, aim, for the current aim (default 1, 0.3)
float CWeapon::CollimatorReflectStrength() const
{
	Fvector2 strength;
	strength.set(1.f, 0.3f);
	shared_str ss = CollimatorParamSection("collimator_reflect_strength");
	if (ss.size())
		strength = pSettings->r_fvector2(*ss, "collimator_reflect_strength");
	return _max(0.f, strength.x + (strength.y - strength.x) * GetInertionAimFactor());
}

// a 0..255 colour key of the optic's glass, as 0..1; false when no section has it
bool CWeapon::CollimatorReflectColor(LPCSTR key, Fvector& col) const
{
	shared_str sect = CollimatorParamSection(key);
	if (!sect.size())	return false;
	col = pSettings->r_fvector3(*sect, key);
	clamp(col.x, 0.f, 255.f);
	clamp(col.y, 0.f, 255.f);
	clamp(col.z, 0.f, 255.f);
	col.div(255.f);
	return true;
}

Fvector4 CWeapon::CollimatorReflectShape() const
{
	Fvector4 res;
	res.set(0.f, 1.f, 0.f, 0.f);
	shared_str sk = CollimatorParamSection("collimator_reflect_contrast");
	if (sk.size())
		res.y = pSettings->r_float(*sk, "collimator_reflect_contrast");
	shared_str sm = CollimatorParamSection("collimator_reflect_mask");
	if (sm.size())
		res.z = pSettings->r_float(*sm, "collimator_reflect_mask");
	res.w = 2.f;
	shared_str sl = CollimatorParamSection("collimator_reflect_limit");
	if (sl.size())
		res.w = pSettings->r_float(*sl, "collimator_reflect_limit");
	clamp(res.y, 0.1f, 8.f);
	clamp(res.z, 0.f, 1.f);
	clamp(res.w, 0.f, 100.f);
	return res;
}

Fvector4 CWeapon::CollimatorSpecular() const
{
	Fvector4 res;
	res.set(0.f, 64.f, 0.f, 0.5f);
	shared_str ss = CollimatorParamSection("collimator_specular");
	if (ss.size())
	{
		// strength, glossiness
		float v[2] = { 0.f, 64.f };
		sscanf(pSettings->r_string(*ss, "collimator_specular"), "%f,%f", &v[0], &v[1]);
		res.x = v[0];
		res.y = v[1];
	}
	shared_str sm = CollimatorParamSection("collimator_specular_mask");
	if (sm.size())
		res.z = pSettings->r_float(*sm, "collimator_specular_mask");
	shared_str sl = CollimatorParamSection("collimator_specular_lamps");
	if (sl.size())
		res.w = pSettings->r_float(*sl, "collimator_specular_lamps");
	clamp(res.x, 0.f, 100.f);
	clamp(res.y, 1.f, 4096.f);
	clamp(res.z, -1.f, 1.f);
	clamp(res.w, 0.f, 10.f);
	return res;
}

Fvector CWeapon::CollimatorSpecularColor() const
{
	Fvector col;
	if (!CollimatorReflectColor("collimator_specular_color", col))
		col.set(1.f, 1.f, 1.f);
	return col;
}

float CWeapon::CollimatorSpecularWorld() const
{
	float w = 0.f;
	shared_str sw = CollimatorParamSection("collimator_specular_world");
	if (sw.size())
		w = pSettings->r_float(*sw, "collimator_specular_world");
	clamp(w, 0.f, 1000.f);
	return w;
}

void CWeapon::OpticGlints(Fvector4* out) const
{
	const u32 n = IGame_Persistent::HUD_OPTIC_GLINTS;
	for (u32 i = 0; i < n*2; ++i)
		out[i].set(0.f, 0.f, 0.f, 0.f);
	shared_str sect = CollimatorParamSection("optic_glint_1");
	if (!sect.size())	return;
	for (u32 i = 0; i < n; ++i)
	{
		string32 key;
		xr_sprintf(key, "optic_glint_%d", i + 1);
		if (!pSettings->line_exist(*sect, key))	continue;
		// curvature, glossiness, strength, r, g, b
		float v[6] = { 0.f, 64.f, 0.f, 255.f, 255.f, 255.f };
		sscanf(pSettings->r_string(*sect, key), "%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]);
		clamp(v[1], 1.f, 4096.f);
		clamp(v[2], 0.f, 100.f);
		out[i*2].set(v[0], v[1], v[2], 0.f);
		out[i*2+1].set(_max(v[3], 0.f) / 255.f, _max(v[4], 0.f) / 255.f, _max(v[5], 0.f) / 255.f, 0.f);
	}
}

float CWeapon::CollimatorGlassStrength() const
{
	Fvector2 strength;
	strength.set(1.f, 1.f);
	shared_str sect = CollimatorParamSection("collimator_glass_strength");
	if (sect.size())
		strength = pSettings->r_fvector2(*sect, "collimator_glass_strength");
	return _max(0.f, strength.x + (strength.y - strength.x) * GetInertionAimFactor());
}

int CWeapon::CollimatorMarkCount() const
{
	shared_str sect = CollimatorParamSection("collimator_marks");
	if (!sect.size())	return 0;
	return _GetItemCount(pSettings->r_string(*sect, "collimator_marks"));
}

// The brightness step picks the mark: the same keys, sounds and per-optic memory (saved with the game) as an
// optical sight's reticle levels -- LoadScopeIllumParams gives an optic with marks one step per mark.
shared_str CWeapon::CollimatorMarkTexture() const
{
	shared_str sect = CollimatorParamSection("collimator_marks");
	if (!sect.size())	return shared_str();
	LPCSTR list = pSettings->r_string(*sect, "collimator_marks");
	const int n = _GetItemCount(list);
	if (n <= 0)			return shared_str();
	int i = CollimatorMarkIllumSwitch() ? 0 : m_scope_illum_step;	// the steps light it up instead
	clamp(i, 0, n - 1);
	string_path one;
	_GetItem(list, i, one);
	return shared_str(one);
}

Fvector4 CWeapon::CollimatorMarkColor() const
{
	Fvector col;
	col.set(255.f, 255.f, 255.f);
	shared_str sc = CollimatorParamSection("collimator_mark_color");
	if (sc.size())
		col = pSettings->r_fvector3(*sc, "collimator_mark_color");
	clamp(col.x, 0.f, 255.f);
	clamp(col.y, 0.f, 255.f);
	clamp(col.z, 0.f, 255.f);
	float k = 1.f;
	shared_str si = CollimatorParamSection("collimator_mark_intensity");
	if (si.size())
		k = _max(0.f, pSettings->r_float(*si, "collimator_mark_intensity"));

	Fvector4 res;
	res.set(col.x / 255.f * k, col.y / 255.f * k, col.z / 255.f * k, 1.f);
	return res;
}

Fvector4 CWeapon::CollimatorMarkShape() const
{
	Fvector4 res;
	res.set(2.f, 0.f, 0.f, 0.f);
	shared_str ss = CollimatorParamSection("collimator_mark_size");
	if (ss.size())
		res.x = pSettings->r_float(*ss, "collimator_mark_size");
	clamp(res.x, 0.01f, 90.f);
	shared_str so = CollimatorParamSection("collimator_mark_offset");
	if (so.size())
	{
		Fvector2 o = pSettings->r_fvector2(*so, "collimator_mark_offset");
		res.y = o.x;
		res.z = o.y;
	}
	return res;
}

Fvector4 CWeapon::CollimatorPrism() const
{
	Fvector4 res;
	res.set(0.f, 1.f, 0.f, 0.f);
	shared_str sp = CollimatorParamSection("collimator_prism");
	if (sp.size() && pSettings->r_bool(*sp, "collimator_prism"))
	{
		res.x = 13.f;
		shared_str sf = CollimatorParamSection("collimator_prism_fov");
		if (sf.size())	res.x = pSettings->r_float(*sf, "collimator_prism_fov");
		shared_str ss = CollimatorParamSection("collimator_prism_fov_soft");
		if (ss.size())	res.y = pSettings->r_float(*ss, "collimator_prism_fov_soft");
		res.w = 0.5f;
		shared_str sv = CollimatorParamSection("collimator_prism_veil");
		if (sv.size())	res.w = pSettings->r_float(*sv, "collimator_prism_veil");
		clamp(res.x, 0.1f, 170.f);
		clamp(res.y, 0.f, 90.f);
		clamp(res.w, 0.f, 1.f);
	}
	shared_str sd = CollimatorParamSection("collimator_mark_dark");
	if (sd.size())		res.z = pSettings->r_float(*sd, "collimator_mark_dark");
	clamp(res.z, 0.f, 1.f);
	return res;
}

bool CWeapon::CollimatorMarkIllumSwitch() const
{
	shared_str sect = CollimatorParamSection("collimator_mark_illum_switch");
	return sect.size() && pSettings->r_bool(*sect, "collimator_mark_illum_switch");
}

// collimator_marks_bright_first = true: the marks are brightness levels listed from the brightest down (the
// EOTech's), so the first -- the default step -- is the full glow, and "brighter" is a step back.
bool CWeapon::CollimatorMarksBrightFirst() const
{
	shared_str sect = CollimatorParamSection("collimator_marks_bright_first");
	return sect.size() && pSettings->r_bool(*sect, "collimator_marks_bright_first");
}

bool CWeapon::CollimatorMarkAutoIllum(Fvector& range) const
{
	shared_str sect = CollimatorParamSection("collimator_mark_auto_illum");
	if (!sect.size())	return false;
	LPCSTR v = pSettings->r_string(*sect, "collimator_mark_auto_illum");
	range.set(0.f, 0.f, 3.f);
	sscanf(v, "%f,%f,%f", &range.x, &range.y, &range.z);
	if (range.z < 0.f)	range.z = 0.f;
	return true;
}

// An optic's tritium reticle (Weapon.h). Only the optic's own sections are asked -- the scope section, then the
// addon item -- never the weapon's: a gun's built-in collimator keys must not light up whatever optic is put on it.
bool CWeapon::ScopeReticleAutoIllum(Fvector& range) const
{
	if (!IsScopeAttached() || IsCollimatorScope())	return false;
	static const char* key = "scope_reticle_auto_illum";
	LPCSTR sect	= nullptr;
	shared_str sc	= GetCurrentScopeSection();
	if (sc.size() && pSettings->section_exist(*sc) && pSettings->line_exist(*sc, key))
		sect	= *sc;
	else
	{
		shared_str item	= GetAttachedScopeName();
		if (item.size() && pSettings->section_exist(*item) && pSettings->line_exist(*item, key))
			sect	= *item;
	}
	if (!sect)	return false;
	range.set(0.f, 0.f, 3.f);
	sscanf(pSettings->r_string(sect, key), "%f,%f,%f", &range.x, &range.y, &range.z);
	if (range.z < 0.f)	range.z = 0.f;
	return true;
}

// Where an optic's glass keys live: the scope section, then its addon item, then the weapon. Empty when
// no scope is on or none of them has the key.
shared_str CWeapon::CollimatorParamSection(LPCSTR key) const
{
	if (IsScopeAttached())
	{
		shared_str sc	= GetCurrentScopeSection();
		if (sc.size() && pSettings->section_exist(*sc) && pSettings->line_exist(*sc, key))
			return sc;
		shared_str item	= GetAttachedScopeName();
		if (item.size() && pSettings->section_exist(*item) && pSettings->line_exist(*item, key))
			return item;
	}
	// ...and the weapon's own section, scope or no scope: a collimator built into the gun (the P90's,
	// scope_status = 0) has no scope section at all, its keys sit in the weapon's
	if (pSettings->line_exist(cNameSect(), key))
		return cNameSect();
	// An optic (a scope that is not a collimator) with no mirror keys of its own: its glass mirrors as the shared
	// [optic_glass_reflect] says (gunsl_scopes.ltx) -- the optics' glass draws the collimators' mirror over itself
	// (Blender_Model_EbB, model_sniperlens.ps). Only the mirror's keys and the inner lenses' glints (optic_glint_N):
	// nothing else of a collimator's is lent out.
	static const char* s_optic_glass = "optic_glass_reflect";
	if (IsScopeAttached() && !IsCollimatorScope()
		&& (0 == strncmp(key, "collimator_reflect", 18) || 0 == strncmp(key, "collimator_specular", 19)
			|| 0 == strncmp(key, "optic_glint_", 12))
		&& pSettings->section_exist(s_optic_glass) && pSettings->line_exist(s_optic_glass, key))
		return shared_str(s_optic_glass);
	return shared_str();
}

// GS GetLensFOV: the FOV (degrees) to render the world at for the scope lens frame -- the base world FOV
// narrowed by the scope magnification (scope_lens_factor). fov_lens = 2*atan(tan(base/2)/factor). Read the
// factor from the attached scope's addon section first, else the weapon section (default 2.0). 0 = disabled.
float CWeapon::GetLensFOV() const
{
	extern float g_fov;
	float factor = 2.0f;
	shared_str sc = GetCurrentScopeSection();
	// GS variable magnification: a scope with lens_factor_levels_count steps between min_lens_factor and
	// max_lens_factor (ELCAN 1.8x <-> 10x, switched with the wheel). Fixed scope_lens_factor otherwise.
	if (m_lens_steps > 0)
	{
		int step = m_lens_step;
		clamp(step, 0, m_lens_steps);
		float t = float(step) / float(m_lens_steps);
		// GS lens_speed: the picked step is only the target -- read the travelling position instead,
		// so the magnification ramps between the two powers rather than snapping (UpdateLensTravel).
		if (m_fLensSpeed > 0.f)	t = m_fLensPos;
		factor = m_lens_min + (m_lens_max - m_lens_min) * t;
	}
	else if (sc.size() && pSettings->line_exist(*sc, "scope_lens_factor"))
		factor = pSettings->r_float(*sc, "scope_lens_factor");
	else
		factor = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_lens_factor", 2.0f);
	if (factor < 1.01f)		factor = 1.01f;
	float half = deg2rad(g_fov) * 0.5f;
	return rad2deg(2.0f * atanf(tanf(half) / factor));
}

// An optic's magnification tuning (scope_prism_*, scope_lens_true_power): the active scope section, then the addon
// item it names -- one place for an optic that sits on many guns (the ELCAN's eleven scope sections) -- then the weapon.
float CWeapon::ScopeTuneFloat(LPCSTR key, float def) const
{
	shared_str sc = GetCurrentScopeSection();
	if (sc.size() && pSettings->line_exist(*sc, key))				return pSettings->r_float(*sc, key);
	if (IsScopeAttached())
	{
		shared_str item = GetAttachedScopeName();
		if (item.size() && pSettings->section_exist(*item) && pSettings->line_exist(*item, key))
			return pSettings->r_float(*item, key);
	}
	return READ_IF_EXISTS(pSettings, r_float, cNameSect(), key, def);
}

// THE 3D LENS AT ITS TRUE POWER (scope_lens_true_power = 1). The lens squeezes its whole capture into the ocular's
// mesh (Scope2DPipMatch has the story), so the eye gets the lens factor times the mesh's height on screen -- a number
// no config knows, different on every gun's hud. With this key the lens shader measures that height itself (the uv's
// screen derivatives, scope_field.h lens_quad_height) and samples only the capture's matching middle, so the eye gets
// the lens factor exactly: 1 = the world in the glass is the size of the world round it, 4 = four times that.
bool CWeapon::LensTruePower() const
{
	return IsLensedScope() && ScopeTuneFloat("scope_lens_true_power", 0.f) > 0.5f;
}

// THE LENS-OFF PRISM MODE'S POWER, and how it is split. In total it is the 3D lens's apparent power: the 3D lens
// stretches its whole frame over the glass, and the glass covers only ~0.8 of the screen's height, so the eye gets
// the factor times that (scope_prism_zoom_k, scope section then the weapon's). The default was 0.8, read off the PSO-type
// tube; most glasses are smaller on screen, so the fake 3D and the 2D picture came out a little stronger than the PiP
// lens: 0.6, measured against the PiP lens on the PSO-1 (side-by-side screenshots: 0.72 was still 1.19x too strong).
// An optic far off it gets its own key (the G36's porthole: 0.2).
// The world takes a fixed share of it (scope_prism_world_share, default 0.7) and the eyepiece the rest, resampling
// the frame inside the glass (model_scope_lense*.ps, m_hud_params.x) -- so through the glass things are bigger than
// round the tube, as through a real optic. A fixed share: a change of power moves both together, nothing catches up
// afterwards. The eyepiece can only zoom IN (zooming out would reach past the glass, where the hud is).
void CWeapon::ScopePrismPowers(float& total, float& world) const
{
	float k = ScopeTuneFloat("scope_prism_zoom_k", 0.6f);
	clamp(k, 0.1f, 2.f);
	float share = ScopeTuneFloat("scope_prism_world_share", 0.7f);
	clamp(share, 0.3f, 1.f);
	extern float g_fov;
	const float lens = GetLensFOV();
	total	= (lens > 0.f) ? (tanf(deg2rad(g_fov) * 0.5f) / tanf(deg2rad(lens) * 0.5f)) * k : 1.f;
	world	= ScopeWorldPower(total, share, k);
}

// The world's share of an optic's power: the lens-off prism mode's split, which the 2D picture uses as well
// (Scope2DPowers). A fixed share of the total; a variable-power optic (the ELCAN's 1.8x..10x) has the world follow
// the power only partly -- by scope_prism_power_follow in log space (0.5: the square root of the change, 1: all of
// it, 0: none) -- and the eyepiece takes the rest, so turning the power is seen mostly inside the glass. At its
// lowest power the split is the plain one. k = what the lens factor is scaled by to reach `total` (0 = no lens).
float CWeapon::ScopeWorldPower(float total, float share, float k) const
{
	float world	= total * share;
	if (k > 0.f && m_lens_steps > 0 && m_lens_min > 1.f)
	{
		float follow = ScopeTuneFloat("scope_prism_power_follow", 0.5f);
		clamp(follow, 0.f, 1.f);
		const float tmin	= _min(m_lens_min, m_lens_max) * k;
		if (tmin > 0.f && total > tmin)
			world			= tmin * share * powf(total / tmin, follow);
	}
	clamp(world, 1.02f, _max(total, 1.02f));		// never wider than the plain shouldered view (AimBaseFOV)
	return world;
}

// The lens-off prism mode with the aim's DOF: the circle round the eyepiece glass it leaves sharp, as a share of the
// screen's height -- scope_prism_dof_hole, scope section then the weapon's. The glass itself, not more: the depth
// cannot tell the lens picture from the world past the tube (the cut gives both the world's), so a bigger circle
// leaves that world sharp too. 0.36 covers the glasses measured (~0.30..0.37; its soft edge reaches 0.40).
float CWeapon::ScopePrismDofHole() const
{
	shared_str sc = GetCurrentScopeSection();
	float r = (sc.size() && pSettings->line_exist(*sc, "scope_prism_dof_hole"))
			? pSettings->r_float(*sc, "scope_prism_dof_hole")
			: READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_prism_dof_hole", 0.36f);
	clamp(r, 0.05f, 1.f);
	return r;
}

float CWeapon::ScopePrismLensZoom() const
{
	if (!IsScopePrismCfg())							return 1.f;
	float total, world;
	ScopePrismPowers(total, world);
	float z = total / world;
	if (z < 1.f)	z = 1.f;
	return 1.f + (z - 1.f) * ScopeFadeFactor();		// eased in with the aim, as the world's zoom is
}

// The world FOV for an optic with its lens switched off: GetLensFOV, except in the lens-off prism mode, where it is
// the world's share of the power (above).
float CWeapon::GetWorldLensFOV() const
{
	const float lens = GetLensFOV();
	if (lens <= 0.f || !IsScopePrismCfg())			return lens;
	extern float g_fov;
	float total, world;
	ScopePrismPowers(total, world);
	const float fov = rad2deg(2.f * atanf(tanf(deg2rad(g_fov) * 0.5f) / world));
	return _min(fov, AimBaseFOV());					// never wider than the plain shouldered view
}

// The world FOV a scoped weapon settles on when the optic itself adds NO magnification. GS's lensed
// scope sections all carry scope_zoom_factor 1.02, so shouldering one still narrows the world by two
// per cent -- the small "the world comes closer" cue every sight gives. Everything that decides the
// world fov for an optic goes through here (CActor::currentFOV, the alter/backup sight below), or the
// two disagree by that two per cent and the view visibly clicks when one hands over to the other --
// which is exactly what flipping to the backup sight used to do.
float CWeapon::AimBaseFOV() const
{
	extern float g_fov;
	return g_fov / 1.02f;
}

// scope_zoom_factor / ironsight_zoom_factor are ABSOLUTE in the configs: the aim fov is factor * 0.75,
// tuned against the default 75 deg base (98 -> 73.5, a two-per-cent push). Taken literally, a player
// fov of 55 made that 73.5 a zoom OUT. So the factor now means the magnification it gives at 75, and
// that magnification is applied to whatever base the player runs -- at 75 nothing changes.
float CWeapon::ZoomFactorFOV(float zoom_factor, float base_fov)
{
	const float ref_fov	= 75.f;
	const float aim_fov	= zoom_factor * 0.75f;
	if (aim_fov <= 0.1f || base_fov <= 0.f)	return base_fov;
	const float t_aim	= tanf(deg2rad(aim_fov) * 0.5f);
	if (t_aim <= EPS_S)						return base_fov;
	const float mag		= tanf(deg2rad(ref_fov) * 0.5f) / t_aim;
	return rad2deg(2.0f * atanf(tanf(deg2rad(base_fov) * 0.5f) / mag));
}

// GS alter_scope_zoom_factor (collimator.pas:28, GetAlterScopeZoomFactor): the magnification of the
// BACKUP sight -- the ELCAN's 1x notch you flip to with the alter key. A GS-scale multiplier, default
// 1.0 = no world zoom at all, fed through the same fov = 2*atan(tan(base/2)/factor) as the lens.
// Read from the active scope section first, then the weapon, exactly like GS.
float CWeapon::AlterZoomFOV() const
{
	extern float g_fov;
	float factor = 1.0f;
	shared_str sc = GetCurrentScopeSection();
	if (sc.size() && pSettings->line_exist(*sc, "alter_scope_zoom_factor"))
		factor = pSettings->r_float(*sc, "alter_scope_zoom_factor");
	else
		factor = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "alter_scope_zoom_factor", 1.0f);
	// 1x backup sight: no magnification of its OWN, but it is still an aimed sight -- hand back the same
	// fov the main optic aims at, not the raw base. Returning g_fov here dropped the aim zoom the moment
	// the alter pose engaged (and put it back on the way out): "fov resets when switching to them".
	const float base = AimBaseFOV();
	if (factor <= 1.0f)		return base;
	float half = deg2rad(base) * 0.5f;
	return rad2deg(2.0f * atanf(tanf(half) / factor));
}

// GS IsUIForceHiding (collimator.pas:301): while aiming, the optic can blank the ingame indicators.
// The key lives on the ADDON section named by the active scope section's `scope_name` for an
// attachable scope, and on the weapon itself for a permanent optic -- GS reads it in that order.
// A lensed scope hides the HUD anyway (show_indicators below); this is what covers the flat 2D
// scope, i.e. the same optic once the 3D lens option is switched off.
bool CWeapon::ZoomHideUI() const
{
	shared_str sc = GetCurrentScopeSection();
	if (IsScopeAttached() && sc.size() && pSettings->line_exist(*sc, "scope_name"))
	{
		LPCSTR addon = pSettings->r_string(*sc, "scope_name");
		if (addon && pSettings->section_exist(addon))
			return !!READ_IF_EXISTS(pSettings, r_bool, addon, "zoom_hide_ui", FALSE);
	}
	return !!READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "zoom_hide_ui", FALSE);
}

// GS variable magnification (min_lens_factor / max_lens_factor / lens_factor_levels_count on the active
// scope section). levels_count is the number of steps ABOVE the base, so `1` = a two-position optic.
// A scope that only sets the fixed scope_lens_factor gets m_lens_steps = 0 and behaves as before.
void CWeapon::LoadLensFactorParams()
{
	m_lens_steps = 0;
	m_lens_min = m_lens_max = 0.f;
	m_fLensSpeed = m_fLensGyroPeriod = 0.f;
	shared_str sc = GetCurrentScopeSection();
	// A PERMANENT optic (scope_status = 1, e.g. the gauss) has no scope section of its own; GS keeps its whole
	// lens block on the weapon section, so fall back there -- same order IsLensedScope/GetLensFOV already use.
	LPCSTR lsect = NULL;
	if (sc.size() && pSettings->line_exist(*sc, "lens_factor_levels_count"))			lsect = *sc;
	else if (pSettings->line_exist(cNameSect(), "lens_factor_levels_count"))			lsect = *cNameSect();

	// GS WeaponUpdate.pas:562 -- an installed upgrade REPLACES the lens block key by key. This whole
	// function re-reads config on every scope change, so the upgrade cannot be baked into a member at
	// install time; it is resolved here, exactly like GS resolves it in its own per-frame upgrade pass.
	// (The gauss's `zoom` node turns its fixed 15x into 5..30x over 5 steps.)
	int steps = lsect ? (int)pSettings->r_u32(lsect, "lens_factor_levels_count") : 0;
	steps = upgraded_int("lens_factor_levels_count", steps);
	if (steps < 1)	{ m_lens_steps = 0; return; }

	m_lens_steps = steps;
	m_lens_min = lsect ? READ_IF_EXISTS(pSettings, r_float, lsect, "min_lens_factor", 2.0f) : 2.0f;
	m_lens_max = lsect ? READ_IF_EXISTS(pSettings, r_float, lsect, "max_lens_factor", m_lens_min) : m_lens_min;
	m_lens_min = upgraded_float("min_lens_factor", m_lens_min);
	m_lens_max = upgraded_float("max_lens_factor", m_lens_max);
	if (m_lens_max < m_lens_min)	std::swap(m_lens_min, m_lens_max);
	clamp(m_lens_step, 0, m_lens_steps);

	// GS lens_speed / lens_gyro_sound_period (WeaponUpdate.pas:569): 0 = the magnification snaps to the
	// new step, >0 = it TRAVELS there at that many positions per second while the gyro motor ticks.
	// The gauss ships 0 and buys the travel with its `zoom` (+0.3) and `zoom_speed` (+0.9) nodes.
	m_fLensSpeed		= lsect ? READ_IF_EXISTS(pSettings, r_float, lsect, "lens_speed", 0.f) : 0.f;
	m_fLensGyroPeriod	= lsect ? READ_IF_EXISTS(pSettings, r_float, lsect, "lens_gyro_sound_period", 0.f) : 0.f;
	m_fLensSpeed		= upgraded_float("lens_speed", m_fLensSpeed);
	m_fLensGyroPeriod	= upgraded_float("lens_gyro_sound_period", m_fLensGyroPeriod);
}

// GS WeaponAdditionalBuffer.pas:747: with lens_speed set, the step the player picked is only a TARGET --
// the magnification walks to it and the gyro motor ticks all the way. Called every frame from UpdateCL.
void CWeapon::UpdateLensTravel(float dt)
{
	if (m_lens_steps <= 0)						{ m_fLensPos = 0.f; return; }

	float target = float(m_lens_step) / float(m_lens_steps);
	clamp(target, 0.f, 1.f);
	if (m_fLensSpeed <= 0.f)					{ m_fLensPos = target; return; }		// instant, as before
	if (fsimilar(m_fLensPos, target, EPS_L))	{ m_fLensPos = target; m_dwLensGyroSndTm = 0; return; }

	const float step = m_fLensSpeed * dt;
	if (_abs(target - m_fLensPos) <= step)		m_fLensPos  = target;
	else										m_fLensPos += (target > m_fLensPos) ? step : -step;

	// the motor is only audible while it actually moves; period 0 = no gyro sound at all
	if (m_fLensGyroPeriod > 0.f && Device.dwTimeGlobal >= m_dwLensGyroSndTm
		&& m_sounds.FindSoundItem("sndScopeZoomGyro", false))
	{
		PlaySound			("sndScopeZoomGyro", get_LastFP());
		m_dwLensGyroSndTm	= Device.dwTimeGlobal + iFloor(m_fLensGyroPeriod * 1000.f);
	}
}

void CWeapon::ResetLensStepToDefault()
{
	const int idx = (m_cur_scope < 16) ? (int)m_cur_scope : 0;
	if (m_lens_step_by_scope[idx] >= 0)
		m_lens_step = m_lens_step_by_scope[idx];
	else
	{
		shared_str sc = GetCurrentScopeSection();
		m_lens_step = sc.size() ? (int)READ_IF_EXISTS(pSettings, r_u32, *sc, "default_lens_factor_step", 0) : 0;
	}
	LoadLensFactorParams();
	// a scope that has just been (re)attached starts AT its power -- only a step CHANGE is worth ramping
	m_fLensPos			= (m_lens_steps > 0) ? (float(m_lens_step) / float(m_lens_steps)) : 0.f;
	m_dwLensGyroSndTm	= 0;
}

bool CWeapon::ChangeLensStep(int delta)
{
	// IsLensedScopeCfg: a variable-power optic still changes power with the 3D lens switched off -- the
	// magnification is then applied as a flat world zoom (ComputeLensFrame reads the same GetLensFOV),
	// so the wheel has to keep working. Gating this on the option left the wheel dead in 2D mode.
	if (!IsScopeAttached() || !IsLensedScopeCfg())	return false;
	LoadLensFactorParams();						// the scope may have changed since the last call
	if (m_lens_steps <= 0)						return false;	// fixed-power optic -> not ours to handle

	const int prev = m_lens_step;
	m_lens_step += delta;
	clamp(m_lens_step, 0, m_lens_steps);
	const int idx = (m_cur_scope < 16) ? (int)m_cur_scope : 0;
	m_lens_step_by_scope[idx] = m_lens_step;
	// GS gates the detent on `lens_params.factor_min <> lens_params.factor_max` (WeaponEvents.pas:1679):
	// a scope whose min and max magnification are the SAME cannot actually zoom, so turning the wheel on
	// it must be silent even though it still declares lens_factor_levels_count. The PO 4x34 is exactly
	// that (min = max = 6 with 5 levels).
	if (m_lens_step != prev && !fsimilar(m_lens_min, m_lens_max))
	{
		// reuse the scope-brightness click: GS plays a mechanical detent for the magnifier lever too
		if (m_sounds.FindSoundItem("sndScopeBrightPlus", false) && delta > 0)
			PlaySound("sndScopeBrightPlus", get_LastFP());
		else if (m_sounds.FindSoundItem("sndScopeBrightMinus", false) && delta < 0)
			PlaySound("sndScopeBrightMinus", get_LastFP());
	}
	return true;								// consumed, even at the end of the range
}

// GS CanStartAimNow's grenade-mode clause (WeaponAdditionalBuffer.pas:919): while the launcher is raised,
// `prohibit_aim_for_grenade_mode` forbids aiming. GS reads it from the CURRENT SCOPE section when a scope
// is attached and from the hud section otherwise -- so a weapon can allow iron-sight GL aiming and still
// refuse it through a mounted optic (the Groza's 5 optics all set it).
bool CWeapon::AimProhibitedByGrenadeMode() const
{
	if (!IsGrenadeMode())	return false;
	shared_str sect = IsScopeAttached() ? GetCurrentScopeSection() : HudSection();
	if (!sect.size() || !pSettings->section_exist(*sect))	return false;
	return !!READ_IF_EXISTS(pSettings, r_bool, *sect, "prohibit_aim_for_grenade_mode", FALSE);
}

// GS alter_zoom_allowed: the active scope offers a SECOND aim pose (the ELCAN magnifier -- the eye moves
// to the other optic), toggled while aiming. Its own aim offset / hud fov are read where those are applied.
shared_str CWeapon::AlterZoomSection() const
{
	if (IsScopeAttached())
	{
		shared_str sc = GetCurrentScopeSection();
		if (sc.size())	return sc;
	}
	return HudSection();
}

bool CWeapon::IsAlterZoomAllowed() const
{
	shared_str sc = AlterZoomSection();
	return sc.size() && pSettings->section_exist(*sc)
		&& !!READ_IF_EXISTS(pSettings, r_bool, *sc, "alter_zoom_allowed", FALSE);
}

void CWeapon::ToggleAlterZoom()
{
	if (!IsAlterZoomAllowed() || !IsZoomed())	{ m_bAlterZoom = false; return; }
	m_bAlterZoom = !m_bAlterZoom;
	// the alter pose cross-fades the PiP lens away, so the lens DOF has to go with it (and come back)
	RefreshZoomDOF();
}

// Ramp m_fAlterZoomFactor toward the target over `alter_zoom_time` seconds (scope section, else the
// weapon's zoom_rotate_time, else 0.25). GS eases this transition instead of snapping between the two
// eye positions.
void CWeapon::UpdateAlterZoomBlend(float dt)
{
	const float target = (m_bAlterZoom && IsZoomed()) ? 1.f : 0.f;
	if (fsimilar(m_fAlterZoomFactor, target))	{ m_fAlterZoomFactor = target; return; }

	shared_str sc = AlterZoomSection();
	float t = (sc.size() && pSettings->section_exist(*sc))
			? READ_IF_EXISTS(pSettings, r_float, *sc, "alter_zoom_time", 0.f) : 0.f;
	if (t <= EPS)	t = m_zoom_params.m_fZoomRotateTime;
	if (t <= EPS)	t = 0.25f;

	const float step = dt / t;
	if (target > m_fAlterZoomFactor)	m_fAlterZoomFactor = _min(1.f, m_fAlterZoomFactor + step);
	else								m_fAlterZoomFactor = _max(0.f, m_fAlterZoomFactor - step);
}

// Cubic ease-in-out == cubic-bezier(0.42, 0, 0.58, 1): slow at both ends, fastest in the middle.
float CWeapon::AlterZoomBlend() const
{
	float t = m_fAlterZoomFactor;
	clamp(t, 0.f, 1.f);
	if (t <= 0.f)	return 0.f;
	if (t >= 1.f)	return 1.f;
	return (t < 0.5f)
			? (4.f * t * t * t)
			: (1.f - powf(-2.f * t + 2.f, 3.f) * 0.5f);
}

// Gunslinger use_scope_anims: while a scope is attached the weapon plays the "_scope" animation variants
// (anm_shoot_aim_scope, anm_idle_aim_scope, ...). Condition mirrors WeaponAnims.pas: scope attached AND the
// HUD section's aim_scope_anims (default true) AND the scope section's use_scope_anims (default false). We
// read use_scope_anims from the attached scope addon section first, else the weapon section.
bool CWeapon::UseScopeAnims() const
{
	if (!IsScopeAttached())	return false;
	shared_str hud = READ_IF_EXISTS(pSettings, r_string, cNameSect(), "hud", 0);
	if (hud.size() && !READ_IF_EXISTS(pSettings, r_bool, *hud, "aim_scope_anims", TRUE))
		return false;
	shared_str sc = GetCurrentScopeSection();
	if (sc.size() && pSettings->line_exist(*sc, "use_scope_anims"))
		return !!pSettings->r_bool(*sc, "use_scope_anims");
	return READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "use_scope_anims", FALSE);
}

// Gunslinger zoom_mouse_sense_koef: look-sensitivity multiplier while aiming through this scope (default 1.0,
// set lower for higher magnification -- GS PSO x10 = 0.2). Read from the attached scope addon section first,
// else the weapon section. Applied only for a PiP lensed scope (whose world FOV stays wide, so the engine's
// f_fov/g_fov reduction doesn't kick in); 2D-scope weapons already slow down via the FOV.
float CWeapon::ZoomMouseSenseKoef() const
{
	// GS (ActorUtils.pas CActor__IR_OnMouseMove_CorrectMouseSense): the SCOPE's koef only applies while
	// looking through the scope itself -- `and not IsAlterZoom(wpn)`. In the alter pose the eye is on the
	// backup 1x sight, so the slowdown that matches the magnification must not apply; fall back to the
	// weapon's own value (1.0 by default).
	shared_str sc = GetCurrentScopeSection();
	if (!IsAlterZoom() && sc.size() && pSettings->line_exist(*sc, "zoom_mouse_sense_koef"))
		return ScaleSenseByLensStep(pSettings->r_float(*sc, "zoom_mouse_sense_koef"));
	// live read -> an upgrade has to be resolved here rather than at install time (GS's own pass does
	// the same); the gauss's `zoom` node re-specifies it together with the rest of the lens block
	return ScaleSenseByLensStep(upgraded_float("zoom_mouse_sense_koef",
			READ_IF_EXISTS(pSettings, r_float, cNameSect(), "zoom_mouse_sense_koef", 1.0f)));
}

// A VARIABLE-magnification optic (min_lens_factor != max_lens_factor with lens_factor_levels_count steps --
// the ELCAN 1.8x <-> 10x) must slow the look down FURTHER as the magnifier steps up: the configured
// zoom_mouse_sense_koef belongs to the scope's BASE power, and sensitivity scales as 1/magnification, so the
// koef is multiplied by min/current. Fixed-power scopes (m_lens_steps == 0, or min == max like the PO 4x34)
// and the alter pose are untouched. `zoom_mouse_sense_lens_power` on the scope section softens the curve:
// 1.0 = fully proportional (default), 0 = the old behaviour.
float CWeapon::ScaleSenseByLensStep(float k) const
{
	if (m_lens_steps <= 0 || fsimilar(m_lens_min, m_lens_max) || m_lens_min <= 0.f)	return k;
	if (IsAlterZoom())																return k;
	int step = m_lens_step;
	clamp(step, 0, m_lens_steps);
	float t = float(step) / float(m_lens_steps);
	if (m_fLensSpeed > 0.f)	t = m_fLensPos;			// follow the travelling power, not the target step
	const float cur = m_lens_min + (m_lens_max - m_lens_min) * t;
	if (cur <= m_lens_min)															return k;
	shared_str sc = GetCurrentScopeSection();
	float p = 1.0f;
	if (sc.size() && pSettings->line_exist(*sc, "zoom_mouse_sense_lens_power"))
		p = pSettings->r_float(*sc, "zoom_mouse_sense_lens_power");
	if (p <= 0.f)																	return k;
	return k * powf(m_lens_min / cur, p);
}

// GS collimator.pas GetZoomLensVisibilityFactor + LensConditions: with a lensed scope installed the PiP
// lens is rendered only while the eye is BEHIND it -- switching to the alter pose (the ELCAN's backup 1x
// sight) turns the lens off, and the direct switch cross-fades it instead of cutting. Our alter-pose ramp
// (AlterZoomBlend, 0 = scope, 1 = alter) is exactly GS's mixup factor, so the visibility is its inverse.
// 0 => the lens quad is discarded (shader alpha = min(aim, this)) and the $user$scope capture is skipped.
float CWeapon::LensVisibility() const
{
	// ...the lens-off prism mode draws the lens too (its reticle, or the copied frame) -- IsScopePrismCfg
	if (!IsLensedScope() && !IsScopePrismCfg())	return 0.f;
	return 1.f - AlterZoomBlend();
}

// Gunslinger scope illumination (LoadNightBrightnessParamsFromSection): read the stepped brightness params
// from the attached scope addon section (else the weapon section), clamp the current step, recompute the
// value. GS divides the config brightness by 3.
void CWeapon::LoadScopeIllumParams()
{
	shared_str sc = GetCurrentScopeSection();
	LPCSTR sect = (sc.size() && pSettings->line_exist(*sc, "steps_brightness"))
					? *sc : cNameSect().c_str();
	m_scope_illum_max	= READ_IF_EXISTS(pSettings, r_float, sect, "max_night_brightness", 1.f);
	m_scope_illum_min	= READ_IF_EXISTS(pSettings, r_float, sect, "min_night_brightness", 1.f);
	m_scope_illum_steps	= READ_IF_EXISTS(pSettings, r_u32,   sect, "steps_brightness",    0);
	m_scope_illum_jitter= READ_IF_EXISTS(pSettings, r_float, sect, "jitter_brightness",   0.f);
	// re-read from config on every scope change, so an upgrade cannot be baked into the members at
	// install time -- ask the installed upgrade sections, GS-style. The gauss's `nv` node is exactly
	// this case: the weapon itself ships no brightness steps at all and buys the whole block.
	m_scope_illum_max	= upgraded_float("max_night_brightness", m_scope_illum_max);
	m_scope_illum_min	= upgraded_float("min_night_brightness", m_scope_illum_min);
	m_scope_illum_steps	= upgraded_int  ("steps_brightness",     m_scope_illum_steps);
	m_scope_illum_jitter= upgraded_float("jitter_brightness",    m_scope_illum_jitter);
	m_scope_illum_max	/= 3.f;		// GS divides the configured brightness by 3
	m_scope_illum_min	/= 3.f;
	// A collimator with shader reticles: the steps pick the reticle, one per mark. Its own steps_brightness
	// does not count -- the scope sections inherit one from their base (scope_ak74m_base), and a red dot
	// has no brightness for the steps to drive anyway.
	// A reticle whose glow is switched by hand has two: off and on. A single reticle left to itself has none
	// -- the keys do nothing there (the Rakurs: its glow is the light sensor's alone).
	{
		const int marks = CollimatorMarkCount();
		if (marks > 0 && CollimatorMarkIllumSwitch())
			m_scope_illum_steps = 1;
		else if (marks > 0)
			m_scope_illum_steps = marks - 1;
		// ...and an optic's tritium reticle has none either: its glow is the light sensor's (ScopeReticleAutoIllum)
		Fvector si;
		if (marks <= 0 && ScopeReticleAutoIllum(si))
			m_scope_illum_steps = 0;
	}
	// The step the player picked for this optic is remembered per scope, and THAT is the truth -- the
	// working step is only a clamped copy. On a save load CWeapon::load restores it and calls this at once,
	// but the upgrades are installed only afterwards: the gauss, whose whole brightness block comes with
	// its `nv` upgrade, then saw 0 steps and clamped the step to 0 for good, while its night-vision noise
	// (resolved live from the upgrades) came back as before. Re-take the remembered step every time.
	{
		const int idx = (m_cur_scope < 16) ? (int)m_cur_scope : 0;
		if (m_scope_illum_step_by_scope[idx] >= 0)	m_scope_illum_step = m_scope_illum_step_by_scope[idx];
	}
	clamp(m_scope_illum_step, 0, m_scope_illum_steps);
	const int denom = (m_scope_illum_steps > 0) ? m_scope_illum_steps : 1;
	m_scope_illum_value = m_scope_illum_min + (m_scope_illum_max - m_scope_illum_min) * (float(m_scope_illum_step) / denom);
}

// GS UpdateWeaponZoomPpe (collimator.pas:523) + GetNightPPEFactor (WeaponAdditionalBuffer.pas:1794).
// `scope_nightvision` names an effector section ([scope_nightvision_gauss] -> nightvision_gauss.ppe).
// It sits on the ACTIVE SCOPE when one is attached, on the weapon for a permanent optic -- and for the
// gauss it arrives with an UPGRADE, which is why the upgrade sections are asked before the weapon's own.
// Two keys, because an optic can get its night vision from either of two places and they must not
// stack: `scope_nightvision` runs whenever the optic is aimed (the gauss buys it with its `nv` upgrade
// and its lens is a plain one, so the effector is that scope's only night vision, lens or no lens),
// while `scope_nightvision_2d` runs ONLY while the vanilla 2D scope image is up. The 1PN93/PN-23
// night scopes use the second: with the 3D lens on, the lens shader already draws the night picture
// inside the optic, and a fullscreen tint over it is simply wrong.
shared_str CWeapon::ScopeNVSectionKey(LPCSTR key) const
{
	shared_str sc = GetCurrentScopeSection();
	if (IsScopeAttached() && sc.size() && pSettings->line_exist(*sc, key))
		return pSettings->r_string(*sc, key);

	LPCSTR up = upgraded_string(key, NULL);
	if (up)											return up;
	if (pSettings->line_exist(cNameSect(), key))
		return pSettings->r_string(cNameSect(), key);
	return shared_str();
}

shared_str CWeapon::ScopeNVSection() const		{ return ScopeNVSectionKey("scope_nightvision"); }
shared_str CWeapon::ScopeNV2DSection() const	{ return ScopeNVSectionKey("scope_nightvision_2d"); }

// GS: the reticle-brightness step drives the PPE strength between scope_nightvision_min_factor (step 0)
// and full. A scope with no brightness steps at all runs the effect at full strength.
float CWeapon::ScopeNVFactor() const
{
	float min_f = 0.f;
	shared_str sc = GetCurrentScopeSection();
	if (IsScopeAttached() && sc.size() && pSettings->line_exist(*sc, "scope_nightvision_min_factor"))
		min_f = pSettings->r_float(*sc, "scope_nightvision_min_factor");
	else
		min_f = upgraded_float("scope_nightvision_min_factor",
					READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_nightvision_min_factor", 0.f));
	clamp(min_f, 0.f, 1.f);

	const float v = (m_scope_illum_steps > 0)
					? (float(m_scope_illum_step) / float(m_scope_illum_steps))
					: 1.0f;
	return min_f + (1.0f - min_f) * v;
}

// The flat night picture's brightness. The PPE cannot carry it: its green gain is a u32 colour and is
// already clamped at 1.0 on the lowest step, so on its own the steps only ever changed the noise.
// Step 0 is x1 -- exactly what the PPE leaves -- and the top step is pp_nv_2d_max_gain, linear between.
// Never below 1: a night scope at its dimmest must not show the world darker than no night scope does.
// CHAINED with the suit's night vision (the goggles look through the scope): the scope's own tint is off,
// so its amplification has to come from here instead -- pp_nv_2d_chain_gain (x2, what the tint's green gain
// was worth) on top of the step's gain. The gauss's lift becomes a gain the same way: for a grey pixel its
// formula is L*(1-z) + 3L*7z = L*(1 + 20z).
float CWeapon::ScopeNV2DGain() const
{
	float g = 1.f;
	if (m_scope_nv_2d_lens_tint)
		g = m_bScopeNVChain ? (1.f + 20.f * ScopeIllumValue()) : 1.f;
	else
	{
		const float t = (m_scope_illum_steps > 0)
						? (float(m_scope_illum_step) / float(m_scope_illum_steps))
						: 1.0f;
		g = 1.f + (_max(m_scope_nv_2d_max_gain, 1.f) - 1.f) * t;
	}
	if (m_bScopeNVChain)	g *= _max(m_scope_nv_2d_chain_gain, 1.f);
	return g;
}

// The gauss has no gain of its own: its night picture is the lens shader's grey-blue lift
// (model_scope_gauss.ps, strength m_zoom_deviation.z = the brightness value). With the 3D lens off the
// pp pass applies the same formula, so both modes brighten alike -- and 0 at the bottom step = untouched.
float CWeapon::ScopeNV2DLensTint() const
{
	return (m_scope_nv_2d_lens_tint && !m_bScopeNVChain) ? ScopeIllumValue() : 0.f;
}

void CWeapon::UpdateScopeNV()
{
	CActor* act = smart_cast<CActor*>(H_Parent());
	// GS gates it on the weapon being the ACTOR's (a PPE is the player's screen, nothing else has one)
	shared_str nv_sect;
	bool nv_2d = false;					// the tint came from the 2D-only key -> it gets the eyepiece mask
	if (act && act == Actor() && IsZoomed())
	{
		// the always-on variant first (gauss `nv` upgrade)
		nv_sect = ScopeNVSection();
		// ...then the 2D-only one. WHEN it runs: GS (and the stock SoC engine under it) starts the
		// effector on zoom-in, because a GS optic always shows its 3D lens and there is no second
		// image to be out of step with. Our 2D scope is drawn by the UI only once the aim rotation
		// has finished (CActor: IsZoomed() && !IsRotatingToZoom() && ZoomTexture()), so tying the
		// effector to exactly that puts the tint on screen with the scope picture and takes it off
		// with it -- and keeps it off entirely while the 3D lens is doing the night vision itself.
		const bool pic2d = ZoomTexture() && Scope2DReady() && !IsAlterZoom();
		if (!nv_sect.size() && pic2d)
			nv_sect = ScopeNV2DSection();
		// EITHER key gets the eyepiece mask and the brightness while the flat picture is up. The always-on
		// one is the gauss: its whole night picture lived in the lens shader, so with the 3D lens off it
		// was reduced to the PPE's noise smeared over the entire screen.
		nv_2d = pic2d && nv_sect.size() > 0;
	}
	if (!nv_sect.size())
	{
		m_bScopeNVChain = false;
		StopScopeNV();
		return;
	}

	// The suit's night vision is on as well: the goggles are looking THROUGH the scope. Two tints summed
	// in the PPE only clamp into one green mush (every gain sits at the same u32 ceiling), which is why the
	// goggles looked switched off. So chain them instead: the scope drops its own tint and just amplifies
	// (ScopeNV2DGain, applied inside the eyepiece), the goggles' effector grades the result -- colour, noise,
	// mask and stripes. Only for the flat picture; a 3D lens does its night vision in its own shader.
	m_bScopeNVChain = nv_2d && act->Cameras().GetPPEffector((EEffectorPPType)effNightvision) != NULL;
	if (m_bScopeNVChain)
	{
		if (m_bScopeNVActive)
		{
			m_bScopeNVActive = false;
			act->Cameras().RemovePPEffector((EEffectorPPType)effScopeNightvision);	// the goggles take over at once
		}
	}
	else
	{
		CPostprocessAnimator* pp = smart_cast<CPostprocessAnimator*>(
				act->Cameras().GetPPEffector((EEffectorPPType)effScopeNightvision));
		if (!pp)
		{
			AddEffector	(act, effScopeNightvision, nv_sect);
			pp = smart_cast<CPostprocessAnimator*>(
					act->Cameras().GetPPEffector((EEffectorPPType)effScopeNightvision));
			m_bScopeNVActive = (pp != NULL);
		}
		// re-applied every frame: the brightness keys change it live, exactly as in GS
		if (pp)	pp->SetCurrentFactor(ScopeNVFactor());
	}

	// The tint belongs INSIDE the optic. A 2D scope paints a round eyepiece over the middle of the
	// screen and the world is only visible through it, so the full-screen effector used to smear the
	// green over the black surround as well. Hand the pp pass the eyepiece circle; the radius is a
	// fraction of screen HEIGHT and can be overridden per scope with scope_nv_mask_radius.
	// It is deliberately WIDER than the eyepiece itself (the stock 1PN93/PN23 art measures ~0.25):
	// everything past the glass is opaque black, so the overshoot and the soft edge hide under the
	// scope body while the whole visible circle stays evenly lit -- a mask cut exactly to the hole
	// leaves a dim rim, which is what "the area is too small" looked like. The 3D lens does its night vision in its own shader, and the gauss has no 2D picture at
	// all -- neither wants a mask, so only the 2D case sets one.
	if (nv_2d)
	{
		// a little over the glass: the tint must cover the whole window, and its soft edge is meant to
		// land under the scope body rather than inside the picture.
		const float r = Scope2DGlassRadius() * 1.15f;
		const float aspect = (Device.fHeight_2 > 0.f) ? (Device.fWidth_2 / Device.fHeight_2) : 1.f;
		g_pGamePersistent->pp_mask_circle.set(0.5f, 0.5f, r / aspect, r);
		m_bScopeNVMaskSet = true;
		m_scope_nv_2d_lens_tint = !!READ_IF_EXISTS(pSettings, r_bool,  *nv_sect, "pp_nv_2d_lens_tint", FALSE);
		m_scope_nv_2d_max_gain  =   READ_IF_EXISTS(pSettings, r_float, *nv_sect, "pp_nv_2d_max_gain",  2.5f);
		m_scope_nv_2d_chain_gain=   READ_IF_EXISTS(pSettings, r_float, *nv_sect, "pp_nv_2d_chain_gain", 2.0f);
	}
	else
		ClearScopeNVMask();
}

// `scope_alive_detector` names a PARAMS section ([scope_detector]: vis_frame_speed / vis_frame_color /
// found_snd) for the VANILLA binoculars vision -- the same CBinocularsVision the binoculars use, only
// hung on an optic. Resolution order matches the nightvision: active scope, then the installed
// upgrades (the gauss buys it with its `detector` node), then the weapon section.
shared_str CWeapon::ScopeDetectorSection() const
{
	shared_str sc = GetCurrentScopeSection();
	if (IsScopeAttached() && sc.size() && pSettings->line_exist(*sc, "scope_alive_detector"))
		return pSettings->r_string(*sc, "scope_alive_detector");

	LPCSTR up = upgraded_string("scope_alive_detector", NULL);
	if (up)											return up;
	if (pSettings->line_exist(cNameSect(), "scope_alive_detector"))
		return pSettings->r_string(cNameSect(), "scope_alive_detector");
	return shared_str();
}

// Created on aim-in and destroyed on aim-out, exactly like CWeaponBinoculars does with its own vision
// (the frames are drawn from render_item_ui, which only runs for the active item while zoomed).
void CWeapon::UpdateScopeDetector()
{
	CActor* act = smart_cast<CActor*>(H_Parent());
	shared_str sect;
	if (act && act == Actor() && IsZoomed() && IsScopeAttached())	sect = ScopeDetectorSection();
	if (!sect.size())
	{
		StopScopeDetector();
		return;
	}

	if (!m_pScopeVision)
		m_pScopeVision = xr_new<CBinocularsVision>(sect);

	// A LENSED (PiP) optic updates its frames from render_item_ui instead -- see there. Their rects are
	// projected with Device.mFullTransform, and doing that HERE reads a matrix that does not belong to the
	// image the frames will land in.
	if (IsLensedScope())	return;

	m_pScopeVision->SetEyepiece(!IsLensedScope());	// 2D: frames mapped through the eyepiece and kept to its glass
	// The lens-off prism mode has no 2D eyepiece circle (pp_zoom_circle): the frames were drawn over the whole screen,
	// at the world's power. Its glass instead -- centred, the size the aim's DOF keeps sharp round it
	// (scope_prism_dof_hole, share of the screen height), the zoom the lens adds about the centre, its curvature.
	if (IsScopePrismNow())
	{
		const float	r	= ScopePrismDofHole();
		Fvector4	zc;	zc.set(r * float(Device.dwHeight) / float(_max(Device.dwWidth, 1u)), r, ScopePrismLensZoom(), 0.f);
		m_pScopeVision->SetEyepieceCircle(zc, g_pGamePersistent ? g_pGamePersistent->pp_scope_shadow.w : 0.f);
	}
	else
		m_pScopeVision->SetEyepieceCircle(Fvector4().set(0.f, 0.f, 1.f, 0.f), 0.f);
	m_pScopeVision->Update();
}

void CWeapon::StopScopeDetector()
{
	xr_delete(m_pScopeVision);		// no-op when already null
}

void CWeapon::net_Relcase(CObject* O)
{
	inherited::net_Relcase	(O);
	if (m_pScopeVision)		m_pScopeVision->remove_links(O);
}

// The eyepiece mask is ONE global, and UpdateScopeNV runs for every weapon being processed, not
// just the one in the actor's hands. A weapon that never published a mask must not wipe the one
// the actor's scope did -- that is exactly what kept the render reading zeroes from the very
// address the game had written a moment earlier.
// A 2D scope used to narrow the CAMERA alone, so the whole screen magnified and the optic's black
// surround showed a zoomed world it had no business showing. Now the camera takes a fixed share and the
// pp pass magnifies the already-rendered image inside the eyepiece circle for the rest. This was an
// option (g_scope_2d_zoom) while it was being built; it is simply how a flat scope works now.
// It is a resample -- upscaled pixels, no new detail -- so the factor is capped; a truthful magnified
// picture needs the second render the 3D lens does.

// The optic this weapon would magnify by, as a plain ratio (1 = none). Derived from the scope's own
// zoom factor: the fov it asks for against the base one.
// Does the eyepiece mode apply to this optic at all: the vanilla 2D picture only, since a lensed or
// collimator optic has none (UseScopeTexture) and it is that picture which provides the black surround
// the trick hides its edges behind. Says nothing about WHEN -- see Scope2DReady.
bool CWeapon::Scope2DModeActive() const
{
	if (!Scope2DEyepieceAllowed())							return false;
	// ...and it stays applicable while the aim is easing back OUT (m_bScopeFadeActive), so the camera's
	// share leaves on the same curve it arrived on instead of snapping to the base fov the frame the
	// aim key is released. ScopeFadeFactor is what actually walks it down to zero.
	if (!IsZoomed() && !m_bScopeFadeActive)					return false;
	// The alter (backup 1x) pose takes the eye OFF the optic, and everything drawn inside the glass goes
	// with the picture (UpdateScopePPZoom drops the circle on the flag, at once). The camera's SHARE of
	// the magnification must not: dropping it here the frame m_bAlterZoom flips left ComputeLensFrame
	// with nothing to return, so the world fov fell back to the plain aim ramp in one step while the
	// weapon was still travelling between the two poses -- the zoom-out clicked instead of easing.
	// Stay applicable until the pose has fully arrived; ScopeFadeFactor rides the same blend and is what
	// actually walks the share down to zero over alter_zoom_time.
	if (AlterZoomBlend() >= 1.f)							return false;
	// Aiming the launcher's ladder sight is not looking through the optic. IsLensedScope and
	// IsCollimatorScope both read false in grenade mode, so without this a lensed scope counted as a
	// 2D one here -- CWeaponMagazinedWGrenade::UseScopeTexture says the same, but that one is not const.
	if (IsGrenadeMode())									return false;
	// not the lens-off prism mode: the world takes the whole magnification there, the lens adds none
	return m_UIScope && !IsLensedScope() && !IsCollimatorScope() && !IsScopePrismCfg();
}

float CWeapon::Scope2DDigitalZoom() const
{
	if (!Scope2DModeActive())				return 1.f;
	// Exactly when the 2D picture is on screen -- not a moment earlier. The picture appears at the end
	// of the aim rotation (render_item_ui_query), and a circle magnifying the world before it is there
	// has nothing to sit in.
	if (!Scope2DReady())					return 1.f;

	const float t = Scope2DTotalZoom();
	if (t <= 1.001f)						return 1.f;
	// The camera's share is FIXED (see Scope2DCameraFOV), so the eyepiece is left with all the rest --
	// powers multiply, hence a ratio and not a difference. Never below 1: on a step weaker than that
	// share there is nothing left for the glass to do, and a circle showing a WIDER field than the world
	// around it would read as a hole, not as an optic.
	float z = t / Scope2DWorldShare();
	clamp						(z, 1.f, 8.f);	// sanity rail; the resampling gets soft long before it
	return z;
}

// The whole magnification the optic is set to right now, as a LINEAR factor -- a ratio of TANGENTS,
// not of fovs. That is the convention the configs are written in (scope_lens_factor, min/max_lens_factor
// go through fov = 2*atan(tan(base/2)/factor)) and it is also the honest answer to "how many times
// bigger is the target drawn", which is what the eyepiece has to reproduce by resampling.
// A ratio of FOVS is a DIFFERENT number and mixing the two is what made the world move between the
// ELCAN's two settings: at a 67.5 deg base its 1.8x aims at 40.7 deg, i.e. a fov ratio of 1.66 -- below
// the fixed world share, so the low step handed the camera 1.66 and the high step 1.8, and the view
// outside the tube stepped every time the magnification was changed.
// For an optic with a lens config this follows the variable-power step (the ELCAN's 1.8x..10x and its
// travel); everything else uses its plain zoom factor.
float CWeapon::Scope2DTotalZoom() const
{
	float total, world;
	Scope2DPowers(total, world);
	return total;
}

// THE 2D PICTURE'S POWER AND ITS SPLIT -- the lens-off prism mode's scheme (by request: the same zoom in both modes).
// An optic with a lens config gets exactly the prism mode's numbers (ScopePrismPowers: the lens factor x
// scope_prism_zoom_k, the world scope_prism_world_share of it, a variable power followed by half), so switching
// the options' scope mode between fake 3D and 2D changes the picture, not the magnification. A plain 2D optic
// (scope_zoom_factor, no lens config) keeps its own power and is split the same way. The camera renders the world
// share for real; the eyepiece resamples the rest inside the glass (Scope2DDigitalZoom).
void CWeapon::Scope2DPowers(float& total, float& world) const
{
	extern float g_fov;
	if (IsLensedScopeCfg() && GetLensFOV() > 0.f)
	{
		ScopePrismPowers(total, world);
		return;
	}
	total = 1.f;
	const float aim_fov = ZoomFactorFOV(GetZoomFactor(), g_fov);
	if (aim_fov > 0.1f && g_fov > 0.f)
	{
		const float t_aim = tanf(deg2rad(aim_fov) * 0.5f);
		if (t_aim > EPS_S)
			total = (tanf(deg2rad(g_fov) * 0.5f) / t_aim) * Scope2DPipMatch();
	}
	float share = ScopeTuneFloat("scope_prism_world_share", 0.7f);
	clamp(share, 0.3f, 1.f);
	world = ScopeWorldPower(total, share, 0.f);
}

// WHAT THE 3D LENS ACTUALLY PUTS IN FRONT OF THE EYE, as a share of scope_lens_factor.
// The lens is not a window cut into the world: GS renders the whole scene into $user$scope at the
// magnified fov and the ocular mesh samples that capture ACROSS ITS OWN DISC, so the entire frame ends
// up squeezed into the glass. A 8x capture inside a disc covering a fifth of the screen height reads as
// 8 * 0.21 = 1.7x to the eye -- which is exactly what the G36 looks like through its little porthole,
// and why the flat scope (a true 8x on screen) came out several times stronger than the lens beside it.
// The glass diameter in screen HEIGHTS is that share, and we already measure it for the mask and the
// eyepiece (scope_nv_mask_radius, per scope).
float CWeapon::Scope2DPipMatch() const
{
	// The DISC OF THE MESH, not the hole you can see through it. Measured off a side-by-side (aim at one
	// mark with the lens on and off, compare how much of the ocular the target covers): on the G36 the
	// visible window is 0.19 of screen height but the lens behaves as 0.07, because the ocular ring hides
	// the rim of a much larger disc. That cannot be derived from the configs, so it is a key --
	// scope_2d_pip_match on the scope section, then the weapon. Left out, it falls back to the geometric
	// guess (the glass diameter), which is right only for an optic whose mesh disc IS its window.
	shared_str sc = GetCurrentScopeSection();
	float d = (sc.size() && pSettings->line_exist(*sc, "scope_2d_pip_match"))
			? pSettings->r_float(*sc, "scope_2d_pip_match")
			: READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_2d_pip_match", 2.f * Scope2DGlassRadius());
	clamp	(d, 0.02f, 4.f);
	return d;
}

// The magnification of this optic AT ITS STRONGEST SETTING. The camera's share has to be keyed off
// THIS and not off the current power: a variable optic (the ELCAN, 1.8x..10x) would otherwise hand the
// camera 1.8 on its low notch and 4.0 on its high one, and the world outside the tube would jump every
// time the magnification is stepped -- which is the whole thing this split exists to avoid. The price
// is that a notch weaker than the fixed share cannot be shown as weaker: the ELCAN's 1.8x reads as the
// 4x the camera is already rendering, and its wheel becomes 4x <-> 10x.
float CWeapon::Scope2DPeakZoom() const
{
	// x Scope2DPipMatch, because this has to be in the SAME units as Scope2DTotalZoom -- what the eye
	// gets, not what the config says. Handing back the raw max_lens_factor made the camera's share be
	// computed from a number several times too big: the G36's 15.0 asked for half of 15 = 7.5x of world
	// zoom against a total of 3.0, the eyepiece was clamped to 1 (it cannot shrink), and the flat scope
	// came out at 7.5x beside a 3.0x lens.
	if (m_lens_steps > 0 && m_lens_max > 1.01f)		return m_lens_max * Scope2DPipMatch();
	return Scope2DTotalZoom();
}

// HOW MUCH OF THAT THE CAMERA RENDERS FOR REAL, as a linear factor: the world's share of Scope2DPowers. The rest is
// the eyepiece's (Scope2DDigitalZoom).
float CWeapon::Scope2DWorldShare() const
{
	float total, world;
	Scope2DPowers(total, world);
	return world;
}

// The world fov for the camera's share of that magnification (0 = the eyepiece mode is not running,
// leave the fov alone).
// Deliberately keyed on the mode and NOT on Scope2DReady: the camera's share has to ease in with the
// aim rotation, the way the full zoom always did. Waiting for the picture meant it arrived at a moment
// when the ramp was already at 1 -- the whole share in a single frame, i.e. the fov snapping in.
float CWeapon::Scope2DCameraFOV() const
{
	extern float g_fov;
	if (!Scope2DModeActive())						return 0.f;
	if (Scope2DPeakZoom() <= 1.001f)				return 0.f;	// nothing to magnify at all
	const float cam = Scope2DWorldShare();			// fixed per optic, unless scope_2d_fov_follows_lens
	if (cam <= 1.001f)								return 0.f;
	return rad2deg(2.f * atanf(tanf(deg2rad(g_fov) * 0.5f) / cam));
}

// How far the exit pupil may drift, in units of the eyepiece radius, and how soft the crescent's edge
// is. Small numbers on purpose: the shadow should read as the eye shifting, not as a closing iris.
static const float SCOPE_SHADOW_MAX  = 0.25f;	// how far a swing may take the eye off the axis
static const float SCOPE_SHADOW_SOFT = 0.35f;
static const float SCOPE_SHADOW_WALK = 0.12f;	// the wander walking adds, at full speed
static const float SCOPE_SHADOW_SHOT = 0.45f;	// ...and the punch a shot gives it
static const u32   SCOPE_KICK_MS     = 140;		// how long that punch takes to settle
static const float SCOPE_KICK_OFS    = 4.0f;	// how far the picture jumps, in the 1024x768 ui space
static const float SCOPE_WALK_OFS    = 2.5f;	// ...and how far it rides while walking, at full speed
// The optic has mass. Swing the rifle and the sight picture does not arrive with the camera: it drags a
// little and settles back once the turn stops. In units of m_scope_shadow_shift, which is already the
// lag-filtered swing the eye-relief crescent rides -- so the drag and the shadow agree by construction
// instead of being two guesses about the same movement. At the shift's ceiling (0.25) this is ~3 units of
// the 1024x768 ui space, a third of what the overscan allows, so the picture's edge never comes into view.
static const float SCOPE_SWING_OFS   = 12.0f;
// The picture is authored to cover the screen exactly, so ANY shift would drag its edge into view --
// which is the black body ending in mid-air at the top and bottom. It is therefore drawn slightly
// oversized, and the motion is capped at the slack that overscan buys.
static const float SCOPE_UI_OVERSCAN = 1.015f;
// A shot throws the eye off the optic and shoves the whole sight picture: the scope comes back at the
// face, so it reads as bigger for an instant, and never twice the same way. Everything is randomised
// per shot -- direction, and how much closer it jumps -- so a burst does not pulse mechanically.
void CWeapon::OnScopeShotKick()
{
	m_dwScopeKickAt = Device.dwTimeGlobal;
	float a = ::Random.randF(0.f, PI_MUL_2);
	m_scope_kick_dir.set(_cos(a), _sin(a) * 0.7f);		// flatter vertically: the rifle rises, the eye slides
	m_scope_kick_zoom = ::Random.randF(0.02f, 0.05f);	// 2..5% closer
}

float CWeapon::ScopeKickFactor() const
{
	if (!m_dwScopeKickAt)								return 0.f;
	const u32 dt = Device.dwTimeGlobal - m_dwScopeKickAt;
	if (dt >= SCOPE_KICK_MS)							return 0.f;
	const float k = 1.f - float(dt) / float(SCOPE_KICK_MS);
	return k * k;										// snaps out, then eases back
}

// The picture is a UI window whose children sit in its own 1024x768 space, so the motion is applied to
// their rects: scaled about the CENTRE of that space (the optic coming at the eye) and shifted. The
// untouched rects are kept, or the transform would compound frame after frame.
//
// Two things move it. A SHOT throws it a random way and briefly closer; WALKING rides it gently, on
// the same two frequencies the eye's own wander uses, so the picture and the crescent at its rim move
// as one thing rather than two.
void CWeapon::ApplyScopeUIMotion()
{
	if (!m_UIScope)										return;
	auto& lst = m_UIScope->GetChildWndList();
	if (m_scope_ui_base_for != m_UIScope || m_scope_ui_base.size() != lst.size())
	{
		m_scope_ui_base.clear();
		for (auto it = lst.begin(); it != lst.end(); ++it)
			m_scope_ui_base.push_back((*it)->GetWndRect());
		m_scope_ui_base_for = m_UIScope;
	}

	const float k = ScopeKickFactor();
	const float s = SCOPE_UI_OVERSCAN + m_scope_kick_zoom * k;
	float ox = m_scope_kick_dir.x * SCOPE_KICK_OFS * k;
	float oy = m_scope_kick_dir.y * SCOPE_KICK_OFS * k;

	CActor* act = smart_cast<CActor*>(H_Parent());
	if (act && act->character_physics_support() && act->character_physics_support()->movement())
	{
		float sp = act->character_physics_support()->movement()->GetVelocityActual();
		clamp		(sp, 0.f, 4.f);
		sp /= 4.f;
		if (sp > 0.01f)
		{
			const float t = Device.fTimeGlobal;
			ox += SCOPE_WALK_OFS * sp * _sin(t * 6.2f);
			oy += SCOPE_WALK_OFS * sp * _cos(t * 3.1f) * 0.6f;
		}
	}
	// ...and the swing drags it. MINUS because the shift is signed the way the EYE leaves the axis, while
	// the sight itself is what falls behind: turn right and the picture is still a touch to the left of
	// where the camera already is. The lag filter behind m_scope_shadow_shift is what makes it settle
	// rather than snap back the moment the mouse stops.
	ox -= m_scope_shadow_shift.x * SCOPE_SWING_OFS;
	oy -= m_scope_shadow_shift.y * SCOPE_SWING_OFS;

	const float cx = 512.f, cy = 384.f;					// the ui space the scope windows are authored in
	// never past the overscan, or the edge shows again
	const float mx = (s - 1.f) * cx, my = (s - 1.f) * cy;
	clamp	(ox, -mx, mx);
	clamp	(oy, -my, my);

	// ULTRA-WIDE. The 1024x768 canvas is stretched to the display on each axis separately, so the shape
	// of everything drawn IS the display's aspect: past 16:9 -- what this art is cut for -- the eyepiece
	// is pulled into an oval and the body with it. Undo exactly that much width here, in ui units, where
	// a rectangle means one thing: the picture keeps its height and is drawn 1/k as wide about the
	// centre, so it stays centred and round, and the world shows past its sides. 1 at or below 16:9, so
	// nothing on an ordinary display changes by a single pixel.
	// It is NOT done by offsetting the ui->screen transform: CUIStaticItem::Render converts the position
	// and CUICustomItem::Render converts the rect's own corners with the SAME call before adding them
	// together, so an additive term there lands twice and the picture walks sideways.
	const float wide_k = 1.f / ui_core::design_aspect_scale();

	u32 i = 0;
	for (auto it = lst.begin(); it != lst.end() && i < m_scope_ui_base.size(); ++it, ++i)
	{
		const Frect& b = m_scope_ui_base[i];
		Frect r;
		r.x1 = cx + ((b.x1 - cx) * s + ox) * wide_k;
		r.x2 = cx + ((b.x2 - cx) * s + ox) * wide_k;
		r.y1 = cy + (b.y1 - cy) * s + oy;	r.y2 = cy + (b.y2 - cy) * s + oy;
		(*it)->SetWndRect(r);
	}
}


// The radius of the glass, as a fraction of screen HEIGHT: the attached scope's section first, then
// the weapon's.
float CWeapon::Scope2DGlassRadius() const
{
	shared_str sc = GetCurrentScopeSection();
	float r = (sc.size() && pSettings->line_exist(*sc, "scope_nv_mask_radius"))
			? pSettings->r_float(*sc, "scope_nv_mask_radius")
			: READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_nv_mask_radius", 0.40f);
	clamp	(r, 0.02f, 1.f);
	return r;
}

// Publishes both the eyepiece circle and that factor. Same ownership rule as the night-vision mask:
// UpdateCL runs for every weapon, so only the one that published may clear.
void CWeapon::UpdateScopePPZoom()
{
	CActor* act = smart_cast<CActor*>(H_Parent());
	// !IsAlterZoom: the backup 1x sight takes the eye OFF the optic, so everything drawn inside the
	// glass -- the magnification, the distortion, the aberration, the shadow -- has to go with the
	// picture instead of hanging over the backup notch. The eyepiece factor alone was not enough of a
	// guard: it is 1 in that pose, but the circle carries the other three regardless of it, and the
	// distortion stopped being keyed to the factor when the glass was made to bend at every power.
	// ZoomTexture(), not a hand-built "m_UIScope && !lensed && !collimator": UseScopeTexture is virtual and
	// the GL weapon's override is what says "not while aiming the launcher". IsLensedScope/IsCollimatorScope
	// both read false in grenade mode, so the hand-built test took a lensed optic in GL mode for a 2D scope
	// and put the eyepiece mask over the ladder sight.
	const bool on_2d = act && act == Actor() && IsZoomed() && Scope2DReady()
					&& ZoomTexture() && !IsAlterZoom();
	// The flat scope takes the lens DOF too (lens_dof_*: the world around the tube blurs) and the
	// renderer cuts the glass out of it -- dof_scope_hole, fed from the pp_zoom_circle published
	// below. Armed HERE and not in RefreshZoomDOF because the picture arrives late (Scope2DReady):
	// blurring from the keypress would smear the whole view before there is a tube to look through.
	// OnZoomOut restores the DOF on its own; the second restore from here is then a no-op.
	// SNAPPED both ways (SCOPE_2D_DOF_SNAP), not eased like the aim DOF: the flat picture itself
	// cuts in and out in one frame, and a blur that eases in behind it reads as arriving late --
	// while one that eases out after it leaves the whole view soft with no tube on screen.
	if (on_2d != m_bScope2DDofSet)
	{
		if (on_2d)	GamePersistent().SetEffectorDOF		(LensDof(), SCOPE_2D_DOF_SNAP);
		else		GamePersistent().RestoreEffectorDOF	(SCOPE_2D_DOF_SNAP);
		m_bScope2DDofSet						= on_2d;
	}
	// The eye leaves the optic's axis whether the picture is a flat texture or the 3D lens, so the
	// crescent belongs to both. The LENS gets the drift only -- there is no eyepiece circle to publish
	// (the pp pass has nothing to draw inside; model_scope_lense.ps shades the glass itself, in its own
	// uv, where the disc is simply 0..1).
	// ...and it rides the lens's OWN fade rather than a flag. The shader draws the glass with
	// alpha = min(aim factor, LensVisibility) -- the second of which is 1 - AlterZoomBlend -- so the
	// picture dissolves over alter_zoom_time when the backup sight comes up. Killing the drift and the
	// glass curvature on the flag instead meant the image visibly un-bent one frame into a transition
	// that still had a quarter of a second to run. Publish through the fade and scale by it, and the
	// two go out together.
	float lens_fade = 0.f;
	// ...the lens-off prism mode's lens too: it draws the eye-relief crescent and bends by the glass's
	// curvature exactly as the 3D lens does
	if (act && act == Actor() && (IsLensedScope() || IsScopePrismCfg()) && !IsCollimatorScope())
	{
		float rf = GetZoomRotationFactor();
		clamp		(rf, 0.f, 1.f);
		if (IsZoomed() || rf > 0.01f)
			lens_fade = _min(rf, 1.f - AlterZoomBlend());
	}
	const bool on_lens = lens_fade > 0.001f;

	// The camera reference is refreshed FIRST, whatever happens below. It used to live inside the
	// publishing branch, so after a scope change or a save load the first frame with a picture on
	// screen compared against a direction from seconds ago -- the drift started from a bogus value and
	// the lag filter needed a moment to walk it back. That was the "the effect turns up late" report.
	const Fvector prev_dir = m_scope_prev_cam_dir;
	m_scope_prev_cam_dir   = Device.vCameraDirection;

	if (!on_2d && !on_lens)
	{
		if (m_bScope2DZoomSet && g_pGamePersistent)
		{
			g_pGamePersistent->pp_zoom_circle.set(0.f, 0.f, 1.f, 0.f);
			g_pGamePersistent->pp_scope_shadow.set(0.f, 0.f, 0.f, 0.f);
		}
		m_bScope2DZoomSet = false;
		m_scope_shadow_shift.set(0.f, 0.f);
		return;
	}

	if (!on_2d)
	{
		// A lens frame: no flat picture, so the eyepiece circle must stay cleared -- pp_scope_shadow
		// below is read by the lens shader instead of the pp pass, and the pp pass keys off this circle.
		if (m_bScope2DZoomSet && g_pGamePersistent)
			g_pGamePersistent->pp_zoom_circle.set(0.f, 0.f, 1.f, 0.f);
		// ...and the glass curvature goes with it: scope_2d_distortion describes the GLASS, so the lens
		// bends its picture by exactly what the flat scope bends by (model_scope_lense.ps lens_warp_uv).
		shared_str lsc = GetCurrentScopeSection();
		float ldist = (lsc.size() && pSettings->line_exist(*lsc, "scope_2d_distortion"))
					? pSettings->r_float(*lsc, "scope_2d_distortion")
					: READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_2d_distortion", 0.12f);
		clamp	(ldist, 0.f, 0.6f);
		UpdateScopeShadow(act, prev_dir, ldist * lens_fade, lens_fade);
		m_bScope2DZoomSet = true;		// we own the shared slot now -- so we are the one allowed to clear it
		return;
	}

	// The circle goes out for EVERY 2D picture, not only when something wants to magnify or split the
	// colours: the scope shadow needs those radii too, and an optic with no aberration in its config
	// used to get no shadow at all.
	//
	// scope_nv_mask_radius is the GLASS -- the window in the scope picture (~0.35 of screen height for
	// the stock art, 0.085 for the G36's little porthole). Measuring it off the texture's alpha
	// UNDERSHOOTS: on most of this art the window is not fully transparent but a tinted pane, so an
	// alpha threshold finds only its clear core. The figures here are read off the rendered picture. The
	// margins are added where each user wants one: the night-vision mask deliberately overshoots so
	// its soft edge hides under the body, while everything that has to line up with what the player
	// actually sees -- the magnification, the aberration, the shadow -- uses the glass as it is. It
	// used to hold the INFLATED figure, and the shadow's rim then sat outside the glass entirely,
	// which is why a still player saw nothing at all.
	shared_str sc = GetCurrentScopeSection();
	const float r = Scope2DGlassRadius();

	const float z = Scope2DDigitalZoom();
	// the very key the 3D lens uses (CActor feeds it to m_hud_params.z): the attached scope's section
	// first, then the weapon, read live so an upgrade counts
	float ab = (sc.size() && pSettings->line_exist(*sc, "scope_abberation"))
			? pSettings->r_float(*sc, "scope_abberation")
			: READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_abberation", 0.f);
	ab = upgraded_float("scope_abberation", ab);

	const float aspect = (Device.fHeight_2 > 0.f) ? (Device.fWidth_2 / Device.fHeight_2) : 1.f;
	// The radii are fractions of screen HEIGHT, and the picture keeps its height on every display -- an
	// ultra-wide one only takes width away from it (ui_core::push_design_aspect) -- so the glass stays
	// exactly this size and the circle needs no correction of its own. Dividing x by the aspect is
	// already what makes it round on screen.
	if (g_pGamePersistent)	g_pGamePersistent->pp_zoom_circle.set(r / aspect, r, z, ab);
	m_bScope2DZoomSet = true;

	{
		float dist = (sc.size() && pSettings->line_exist(*sc, "scope_2d_distortion"))
					? pSettings->r_float(*sc, "scope_2d_distortion")
					: READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_2d_distortion", 0.12f);
		clamp	(dist, 0.f, 0.6f);
		UpdateScopeShadow(act, prev_dir, dist);
	}
}

// SCOPE SHADOW. Look through a real optic while swinging the rifle and the eye leaves its axis: the
// exit pupil drifts to one side and a dark crescent creeps in from the other. Three things move it
// -- the swing, the walk, and the shot -- and a lag filter eases the result, so a steady hold shows
// no crescent at all. `dist` is the glass distortion that rides in the same constant's .w and means
// nothing to the lens (its own shader bends the image), so that path passes 0.
void CWeapon::UpdateScopeShadow(CActor* act, const Fvector& prev_dir, float dist, float strength)
{
	{
		const float shadow_k = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "scope_2d_shadow_k", 1.f);
		Fvector2 tgt; tgt.set(0.f, 0.f);
		if (!prev_dir.similar(Fvector().set(0.f, 0.f, 0.f)) && Device.fTimeDelta > EPS)
		{
			Fvector dd; dd.sub(Device.vCameraDirection, prev_dir);
			const float inv_dt = 1.f / Device.fTimeDelta;
			// x is NOT negated and y is: the shift is applied in screen uv, where x runs the same way as
			// the camera's right but y runs DOWN, opposite to its up.
			tgt.set( dd.dotproduct(Device.vCameraRight) * inv_dt,
					-dd.dotproduct(Device.vCameraTop)   * inv_dt);
			tgt.mul(SCOPE_SHADOW_MAX * shadow_k / 1.5f);	// full drift at ~1.5 rad/s of swing
			const float len = tgt.magnitude();
			if (len > SCOPE_SHADOW_MAX * shadow_k)	tgt.mul((SCOPE_SHADOW_MAX * shadow_k) / len);
		}

		// Walking adds its own small wander: the head rides up and down against a rifle that does not,
		// so the eye keeps stepping off the axis and back. Amplitude follows how fast the actor really
		// moves, and the two frequencies are deliberately unequal so the drift traces a slow figure
		// rather than a clean circle.
		if (act->character_physics_support() && act->character_physics_support()->movement())
		{
			float sp = act->character_physics_support()->movement()->GetVelocityActual();
			clamp		(sp, 0.f, 4.f);
			sp /= 4.f;
			if (sp > 0.01f)
			{
				const float t = Device.fTimeGlobal;
				tgt.x += SCOPE_SHADOW_WALK * shadow_k * sp * _sin(t * 6.2f);
				tgt.y += SCOPE_SHADOW_WALK * shadow_k * sp * _cos(t * 3.1f) * 0.6f;
			}
		}

		// ...and a shot on top of all that
		const float kick = ScopeKickFactor();
		if (kick > 0.f)
		{
			tgt.x += m_scope_kick_dir.x * SCOPE_SHADOW_SHOT * shadow_k * kick;
			tgt.y += m_scope_kick_dir.y * SCOPE_SHADOW_SHOT * shadow_k * kick;
		}

		// The lens-off prism mode follows at half the pace (user: the ring was too twitchy there): a flick of
		// the mouse barely stirs it, a real turn, the walk and the shot still carry it the whole way.
		const float lag = _min(1.f, Device.fTimeDelta * (IsScopePrismCfg() ? 5.f : 10.f));
		m_scope_shadow_shift.x += (tgt.x - m_scope_shadow_shift.x) * lag;
		m_scope_shadow_shift.y += (tgt.y - m_scope_shadow_shift.y) * lag;
		// .w is the lens distortion: how far the glass pulls the image OUT towards its rim (the middle
		// of the field is left flat -- see pp_zoom_uv). It goes out for every 2D picture, not only when
		// the eyepiece happens to be magnifying: the curvature is a property of the GLASS, so it must
		// not appear and vanish as the optic is stepped between its powers -- at the ELCAN's low
		// setting the eyepiece factor is exactly 1 and the lens used to go dead flat there.
		// `strength` fades the DRIFT (and, at the call site, the curvature) with the picture they belong
		// to: 1 for the flat scope, the lens's own visibility for a 3D one. The softness is deliberately
		// NOT scaled -- shrinking it would sharpen the falloff on the way out instead of easing it away.
		// The drift itself keeps running underneath; only what is published is scaled, so coming back out
		// of the backup sight picks up where it left off.
		if (g_pGamePersistent)
			g_pGamePersistent->pp_scope_shadow.set(m_scope_shadow_shift.x * strength,
													m_scope_shadow_shift.y * strength,
													SCOPE_SHADOW_SOFT, dist);
	}
}

void CWeapon::ClearScopeNVMask()
{
	if (!m_bScopeNVMaskSet)	return;
	m_bScopeNVMaskSet = false;
	if (g_pGamePersistent)	g_pGamePersistent->pp_mask_circle.set(0.5f, 0.5f, 0.f, 0.f);
}

void CWeapon::StopScopeNV()
{
	// A 2D picture was up: its tint was confined to the eyepiece by the mask, which goes away right here.
	// Faded out over a second as before, the effector spent that second on the WHOLE screen -- a green
	// flash dying away after every aim-out (the gauss hid it: its ppe is only noise). The picture leaves
	// at once, so its night vision does too. Without a flat picture (the 3D lens) the fade stays.
	const bool was_2d = m_bScopeNVMaskSet;
	ClearScopeNVMask();
	if (!m_bScopeNVActive)	return;
	m_bScopeNVActive = false;
	CActor* act = Actor();
	if (!act)	return;
	if (was_2d)
		act->Cameras().RemovePPEffector((EEffectorPPType)effScopeNightvision);
	else if (CEffectorPP* pp = act->Cameras().GetPPEffector((EEffectorPPType)effScopeNightvision))
		pp->Stop(1.0f);
}

void CWeapon::ResetScopeIllumToDefault()
{
	// PER-SCOPE brightness: restore THIS scope's remembered step if the player set one before, else the scope's
	// default_brightness_step. (Index by the attached scope; single-scope weapons use slot 0.)
	const int idx = (m_cur_scope < 16) ? (int)m_cur_scope : 0;
	if (m_scope_illum_step_by_scope[idx] >= 0)
		m_scope_illum_step = m_scope_illum_step_by_scope[idx];
	else
	{
		shared_str sc = GetCurrentScopeSection();
		m_scope_illum_step = sc.size() ? (int)READ_IF_EXISTS(pSettings, r_u32, *sc, "default_brightness_step", 0) : 0;
	}
	LoadScopeIllumParams();
	ApplyScopeIllumUI();
}

// GS `switchable_zoom_wnd` (ui\scopes_16.xml): a scope's crosshair window stacks one static per
// BRIGHTNESS LEVEL at the same rect -- level 0 = <tex>_off, then the intermediate levels, last = _on --
// followed by the side fillers at their own rects. Show exactly the static matching the current step, so
// the 2D reticle lights up with the brightness keys (the PGO-7V/PSO reticle is drawn by the crosshair
// texture, not by model geometry). A window with a single level is left alone = unchanged behaviour.
void CWeapon::ApplyScopeIllumUI()
{
	if (!m_UIScope)	return;
	auto& lst = m_UIScope->GetChildWndList();
	if (lst.empty())	return;

	// the leading run of children sharing the first one's rect are the levels
	const Frect first = (*lst.begin())->GetWndRect();
	int levels = 0;
	for (auto it = lst.begin(); it != lst.end(); ++it)
	{
		Frect r = (*it)->GetWndRect();
		if (!fsimilar(r.x1, first.x1) || !fsimilar(r.y1, first.y1)
			|| !fsimilar(r.x2, first.x2) || !fsimilar(r.y2, first.y2))	break;
		++levels;
	}
	if (levels < 2)	return;			// nothing to switch

	// A tritium reticle (ScopeReticleAutoIllum): the first level, unlit, always, and the last, lit, laid over it as
	// much as the light sensor's glow says -- the two differ only where the reticle is, so that is a cross-fade
	// there. Every frame the picture is drawn (render_item_ui), as the glow eases.
	Fvector si;
	if (ScopeReticleAutoIllum(si))
	{
		const float g	= ScopeReticleGlow();
		int i = 0;
		for (auto it = lst.begin(); it != lst.end() && i < levels; ++it, ++i)
		{
			const bool lit	= (i == levels - 1);
			(*it)->Show(i == 0 || (lit && g > 0.002f));
			if (lit)
				if (CUIStatic* s = smart_cast<CUIStatic*>(*it))
					s->SetTextureColor(color_rgba(255, 255, 255, iFloor(_min(g, 1.f) * 255.f + 0.5f)));
		}
		return;
	}

	int step = m_scope_illum_step;
	clamp(step, 0, levels - 1);
	int i = 0;
	for (auto it = lst.begin(); it != lst.end() && i < levels; ++it, ++i)
		(*it)->Show(i == step);
}

void CWeapon::ChangeScopeIllum(int delta)
{
	// a scope, or a collimator built into the gun with shader reticles to step through (CollimatorParamSection)
	if (!IsScopeAttached() && CollimatorMarkCount() <= 0)	return;
	LoadScopeIllumParams();					// pick up the current scope's range (scope may have changed)
	const int prev_step = m_scope_illum_step;
	// delta is the key: +1 = brighter. Marks listed brightest first step the other way (the sound still follows the key)
	m_scope_illum_step += (CollimatorMarkCount() > 0 && CollimatorMarksBrightFirst()) ? -delta : delta;
	clamp(m_scope_illum_step, 0, m_scope_illum_steps);
	// Gunslinger scope-brightness click (snd_scope_brightness_plus/minus) -- only when the step
	// actually moved, so no sound at the min/max ends. Optional: silent if the weapon has no key.
	if (m_scope_illum_step != prev_step)
	{
		LPCSTR snd_alias = (delta > 0) ? "sndScopeBrightPlus" : "sndScopeBrightMinus";
		if (m_sounds.FindSoundItem(snd_alias, false))
			PlaySound(snd_alias, get_LastFP());
	}
	const int denom = (m_scope_illum_steps > 0) ? m_scope_illum_steps : 1;
	m_scope_illum_value = m_scope_illum_min + (m_scope_illum_max - m_scope_illum_min) * (float(m_scope_illum_step) / denom);
	// remember this brightness for THIS scope specifically
	const int idx = (m_cur_scope < 16) ? (int)m_cur_scope : 0;
	m_scope_illum_step_by_scope[idx] = m_scope_illum_step;
	ApplyScopeIllumUI();
}

void CWeapon::SwitchState(u32 S)
{
	if (OnClient()) return;

#ifndef MASTER_GOLD
	if ( bDebug )
	{
		Msg("---Server is going to send GE_WPN_STATE_CHANGE to [%d], weapon_section[%s], parent[%s]",
			S, cNameSect().c_str(), H_Parent() ? H_Parent()->cName().c_str() : "NULL Parent");
	}
#endif // #ifndef MASTER_GOLD

	SetNextState		( S );
	if (CHudItem::object().Local() && !CHudItem::object().getDestroy() && m_pInventory && OnServer())	
	{
		// !!! Just single entry for given state !!!
		NET_Packet		P;
		CHudItem::object().u_EventGen		(P,GE_WPN_STATE_CHANGE,CHudItem::object().ID());
		P.w_u8			(u8(S));
		P.w_u8			(u8(m_sub_state));
		P.w_u8			(u8(m_ammoType& 0xff));
		P.w_u8			(u8(iAmmoElapsed & 0xff));
		P.w_u8			(u8(m_set_next_ammoType_on_reload & 0xff));
		CHudItem::object().u_EventSend		(P, net_flags(TRUE, TRUE, FALSE, TRUE));
	}
}

void CWeapon::OnMagazineEmpty	()
{
	VERIFY((u32)iAmmoElapsed == m_magazine.size());
}


void CWeapon::reinit			()
{
	CShootingObject::reinit		();
	CHudItemObject::reinit			();
}

void CWeapon::reload			(LPCSTR section)
{
	CShootingObject::reload		(section);
	CHudItemObject::reload			(section);
	
	m_can_be_strapped			= true;
	m_strapped_mode				= false;
	
	if (pSettings->line_exist(section,"strap_bone0"))
		m_strap_bone0			= pSettings->r_string(section,"strap_bone0");
	else
		m_can_be_strapped		= false;
	
	if (pSettings->line_exist(section,"strap_bone1"))
		m_strap_bone1			= pSettings->r_string(section,"strap_bone1");
	else
		m_can_be_strapped		= false;

	if (m_eScopeStatus == ALife::eAddonAttachable) {
		m_addon_holder_range_modifier	= READ_IF_EXISTS(pSettings,r_float,m_sScopeName,"holder_range_modifier",m_holder_range_modifier);
		m_addon_holder_fov_modifier		= READ_IF_EXISTS(pSettings,r_float,m_sScopeName,"holder_fov_modifier",m_holder_fov_modifier);
	}
	else {
		m_addon_holder_range_modifier	= m_holder_range_modifier;
		m_addon_holder_fov_modifier		= m_holder_fov_modifier;
	}


	{
		Fvector				pos,ypr;
		pos					= pSettings->r_fvector3		(section,"position");
		ypr					= pSettings->r_fvector3		(section,"orientation");
		m_world_pos			= pos;						// kept for the third-person tuner
		m_world_ypr			= ypr;						// (degrees, exactly as configured)
		ypr.mul				(PI/180.f);

		m_Offset.setHPB			(ypr.x,ypr.y,ypr.z);
		m_Offset.translate_over	(pos);

		// Actor-only override. Same two keys, in a section named `<weapon>_actor`; absent = the base
		// values serve everyone, exactly as before.
		string256			asect;
		strconcat			(sizeof(asect), asect, section, "_actor");
		m_bHasActorOffset	= !!pSettings->section_exist(asect)
							&& pSettings->line_exist(asect, "position")
							&& pSettings->line_exist(asect, "orientation");
		if (m_bHasActorOffset)
		{
			m_world_pos_actor	= pSettings->r_fvector3(asect, "position");
			m_world_ypr_actor	= pSettings->r_fvector3(asect, "orientation");
			Fvector a			= m_world_ypr_actor;
			a.mul				(PI/180.f);
			m_OffsetActor.setHPB			(a.x,a.y,a.z);
			m_OffsetActor.translate_over	(m_world_pos_actor);
		}
		else
		{
			m_world_pos_actor	= m_world_pos;
			m_world_ypr_actor	= m_world_ypr;
			m_OffsetActor		= m_Offset;
		}
	}

	m_StrapOffset			= m_Offset;
	if (pSettings->line_exist(section,"strap_position") && pSettings->line_exist(section,"strap_orientation")) {
		Fvector				pos,ypr;
		pos					= pSettings->r_fvector3		(section,"strap_position");
		ypr					= pSettings->r_fvector3		(section,"strap_orientation");
		ypr.mul				(PI/180.f);

		m_StrapOffset.setHPB			(ypr.x,ypr.y,ypr.z);
		m_StrapOffset.translate_over	(pos);
	}
	else
		m_can_be_strapped	= false;

	m_ef_main_weapon_type	= READ_IF_EXISTS(pSettings,r_u32,section,"ef_main_weapon_type",u32(-1));
	m_ef_weapon_type		= READ_IF_EXISTS(pSettings,r_u32,section,"ef_weapon_type",u32(-1));
}

void CWeapon::create_physic_shell()
{
	CPhysicsShellHolder::create_physic_shell();
}

void CWeapon::activate_physic_shell()
{
	UpdateXForm();
	CPhysicsShellHolder::activate_physic_shell();
}

void CWeapon::setup_physic_shell()
{
	CPhysicsShellHolder::setup_physic_shell();
}

int		g_iWeaponRemove = 1;

bool CWeapon::NeedToDestroyObject()	const
{
	if (GameID() == eGameIDSingle) return false;
	if (Remote()) return false;
	if (H_Parent()) return false;
	if (g_iWeaponRemove == -1) return false;
	if (g_iWeaponRemove == 0) return true;
	if (TimePassedAfterIndependant() > m_dwWeaponRemoveTime)
		return true;

	return false;
}

ALife::_TIME_ID	 CWeapon::TimePassedAfterIndependant()	const
{
	if(!H_Parent() && m_dwWeaponIndependencyTime != 0)
		return Level().timeServer() - m_dwWeaponIndependencyTime;
	else
		return 0;
}

bool CWeapon::can_kill	() const
{
	if (GetSuitableAmmoTotal(true) || m_ammoTypes.empty())
		return				(true);

	return					(false);
}

CInventoryItem *CWeapon::can_kill	(CInventory *inventory) const
{
	if (GetAmmoElapsed() || m_ammoTypes.empty())
		return				(const_cast<CWeapon*>(this));

	TIItemContainer::iterator I = inventory->m_all.begin();
	TIItemContainer::iterator E = inventory->m_all.end();
	for ( ; I != E; ++I) {
		CInventoryItem	*inventory_item = smart_cast<CInventoryItem*>(*I);
		if (!inventory_item)
			continue;
		
		xr_vector<shared_str>::const_iterator	i = std::find(m_ammoTypes.begin(),m_ammoTypes.end(),inventory_item->object().cNameSect());
		if (i != m_ammoTypes.end())
			return			(inventory_item);
	}

	return					(0);
}

const CInventoryItem *CWeapon::can_kill	(const xr_vector<const CGameObject*> &items) const
{
	if (m_ammoTypes.empty())
		return				(this);

	xr_vector<const CGameObject*>::const_iterator I = items.begin();
	xr_vector<const CGameObject*>::const_iterator E = items.end();
	for ( ; I != E; ++I) {
		const CInventoryItem	*inventory_item = smart_cast<const CInventoryItem*>(*I);
		if (!inventory_item)
			continue;

		xr_vector<shared_str>::const_iterator	i = std::find(m_ammoTypes.begin(),m_ammoTypes.end(),inventory_item->object().cNameSect());
		if (i != m_ammoTypes.end())
			return			(inventory_item);
	}

	return					(0);
}

bool CWeapon::ready_to_kill	() const
{
	return					(
		!IsMisfire() && 
		((GetState() == eIdle) || (GetState() == eFire) || (GetState() == eFire2)) && 
		GetAmmoElapsed()
	);
}


// Ease the HUD (weapon-render) FOV from hud_fov toward hud_fov_aim as the weapon
// rotates into aim (m_fZoomRotationFactor 0..1, over zoom_rotate_time) — Gunslinger's
// smooth hud_fov_zoom_factor. hud_fov_aim<hud_fov narrows the HUD FOV = the weapon/sight
// "zooms in" smoothly. When hud_fov_aim is unset (0) nothing changes.
extern float g_pda_hud_fov_aim;			// 3D PDA live tuning; see CHudItem::GetHudFov

float CWeapon::GetHudFov()
{
	float base = inherited::GetHudFov();
	// A lensed scope uses its own scope_hud_fov_aim (brings the sight close to the eye) so the weapon does NOT
	// come closer on plain iron-sight aiming (which has no scope attached) -- that would double up with the
	// iron-sight world-FOV zoom.
	// GS multi-scope: each optic has its own aim FOV (scope_hud_fov_aim). Prefer the active scope section's
	// value, else the HUD-section m_fHudFovAimScope, else the iron-sight aim FOV.
	float scope_fov = m_fHudFovAimScope;
	{
		shared_str sc = GetCurrentScopeSection();
		if (IsScopeAttached() && sc.size() && pSettings->line_exist(*sc, "scope_hud_fov_aim"))
			scope_fov = pSettings->r_float(*sc, "scope_hud_fov_aim");
	}
	// a collimator has no lens but still aims through the optic, so it uses the per-scope aim FOV too
	// IsLensedScopeCfg, not IsLensedScope: how CLOSE the sight is held is a property of the optic, not of
	// the way its image is rendered. Gating this on the option made the weapon fall back to the iron-sight
	// hud fov the moment the 3D lens was switched off, so the same scope sat visibly further away in 2D.
	float aim_cfg = ((IsLensedScopeCfg() || IsCollimatorScope()) && scope_fov > 0.f) ? scope_fov : m_fHudFovAim;
	// GS alter zoom: the second aim pose has its own hud fov -- eased in/out with the same blend as the
	// offset, so the view glides between the two poses instead of jumping. Applied AFTER the pose above is
	// picked, so it works for a built-in optic too (no scope item -> the keys live in the HUD section).
	{
		const float ab = AlterZoomBlend();
		shared_str az = AlterZoomSection();
		if (ab > 0.f && aim_cfg > 0.f && az.size() && pSettings->section_exist(*az)
			&& pSettings->line_exist(*az, "scope_hud_fov_alter_aim"))
		{
			const float alt = pSettings->r_float(*az, "scope_hud_fov_alter_aim");
			aim_cfg = aim_cfg + (alt - aim_cfg) * ab;
		}
	}
	if(m_bPdaCursorAnims && g_pda_hud_fov_aim > 0.f)
		aim_cfg = g_pda_hud_fov_aim;
	if(aim_cfg <= 0.f)
		return base;

	float f = m_zoom_params.m_fZoomRotationFactor;
	clamp(f, 0.f, 1.f);
	if(f <= 0.f)
		return base;

	float aim = aim_cfg;
	clamp(aim, 0.1f, 1.0f);
	return base + (aim - base) * f;
}

// Gunslinger per-scope aim offset (collimator.pas SaveHudOffsets): an attached scope needs its own
// aim_hud_offset -- it sits higher/further back than the iron sights, so aiming with it must not reuse
// the weapon's iron-sight aim offset. Reads scope_aim_hud_offset_pos/rot (+_16x9) from the weapon HUD
// section; the _16x9 variant falls back to the base key, a missing key leaves the normal aim offset intact.
static bool read_scope_aim_offset(LPCSTR scope_sect, LPCSTR hud_sect, bool wide, Fvector& pos, Fvector& rot,
								  bool alter = false)
{
	// GS multi-scope: the attached scope's OWN aim_hud_offset_pos/rot ([+_16x9]) wins -- each optic sits at a
	// different height/depth. Falls back to the weapon HUD section's scope_aim_hud_offset_* (single-scope path).
	// GS alter zoom: while the second aim pose is active, its alter_aim_hud_offset_* replace those (the eye
	// moves to the ELCAN's other optic). Falls through to the normal offsets if the scope defines none.
	if (alter && scope_sect && scope_sect[0])
	{
		if (wide
			&& pSettings->line_exist(scope_sect, "alter_aim_hud_offset_pos_16x9")
			&& pSettings->line_exist(scope_sect, "alter_aim_hud_offset_rot_16x9"))
		{
			pos = pSettings->r_fvector3(scope_sect, "alter_aim_hud_offset_pos_16x9");
			rot = pSettings->r_fvector3(scope_sect, "alter_aim_hud_offset_rot_16x9");
			return true;
		}
		if (pSettings->line_exist(scope_sect, "alter_aim_hud_offset_pos")
			&& pSettings->line_exist(scope_sect, "alter_aim_hud_offset_rot"))
		{
			pos = pSettings->r_fvector3(scope_sect, "alter_aim_hud_offset_pos");
			rot = pSettings->r_fvector3(scope_sect, "alter_aim_hud_offset_rot");
			return true;
		}
	}
	if (scope_sect && scope_sect[0])
	{
		if (wide
			&& pSettings->line_exist(scope_sect, "aim_hud_offset_pos_16x9")
			&& pSettings->line_exist(scope_sect, "aim_hud_offset_rot_16x9"))
		{
			pos = pSettings->r_fvector3(scope_sect, "aim_hud_offset_pos_16x9");
			rot = pSettings->r_fvector3(scope_sect, "aim_hud_offset_rot_16x9");
			return true;
		}
		if (pSettings->line_exist(scope_sect, "aim_hud_offset_pos")
			&& pSettings->line_exist(scope_sect, "aim_hud_offset_rot"))
		{
			pos = pSettings->r_fvector3(scope_sect, "aim_hud_offset_pos");
			rot = pSettings->r_fvector3(scope_sect, "aim_hud_offset_rot");
			return true;
		}
	}
	if (wide
		&& pSettings->line_exist(hud_sect, "scope_aim_hud_offset_pos_16x9")
		&& pSettings->line_exist(hud_sect, "scope_aim_hud_offset_rot_16x9"))
	{
		pos = pSettings->r_fvector3(hud_sect, "scope_aim_hud_offset_pos_16x9");
		rot = pSettings->r_fvector3(hud_sect, "scope_aim_hud_offset_rot_16x9");
		return true;
	}
	if (pSettings->line_exist(hud_sect, "scope_aim_hud_offset_pos")
		&& pSettings->line_exist(hud_sect, "scope_aim_hud_offset_rot"))
	{
		pos = pSettings->r_fvector3(hud_sect, "scope_aim_hud_offset_pos");
		rot = pSettings->r_fvector3(hud_sect, "scope_aim_hud_offset_rot");
		return true;
	}
	return false;
}

// Where the weapon SITS (not aims) while a scope is on it: scoped_hud_offset_pos/rot (+_16x9), same units
// as aim_hud_offset_*. A big optic can fill a third of the screen at the hip; this lowers or pulls the gun
// back for that scope only. Read from the attached scope's section first, then the weapon HUD section
// (applies to every scope on that gun). The aim offset is added to the same base, so this one fades out
// as the weapon comes up -- the aimed pose is exactly what aim_hud_offset_* says, with or without it.
static bool read_scoped_hud_offset(LPCSTR scope_sect, LPCSTR hud_sect, bool wide, Fvector& pos, Fvector& rot)
{
	LPCSTR sects[2] = { scope_sect, hud_sect };
	for (LPCSTR s : sects)
	{
		if (!s || !s[0] || !pSettings->section_exist(s))	continue;
		LPCSTR pk = (wide && pSettings->line_exist(s, "scoped_hud_offset_pos_16x9")) ? "scoped_hud_offset_pos_16x9" : "scoped_hud_offset_pos";
		LPCSTR rk = (wide && pSettings->line_exist(s, "scoped_hud_offset_rot_16x9")) ? "scoped_hud_offset_rot_16x9" : "scoped_hud_offset_rot";
		const bool has_p = pSettings->line_exist(s, pk), has_r = pSettings->line_exist(s, rk);
		if (!has_p && !has_r)	continue;
		pos = has_p ? pSettings->r_fvector3(s, pk) : Fvector().set(0.f, 0.f, 0.f);
		rot = has_r ? pSettings->r_fvector3(s, rk) : Fvector().set(0.f, 0.f, 0.f);
		return true;
	}
	return false;
}

static void apply_hud_offset(Fmatrix& trans, const Fvector& offs, const Fvector& rot)
{
	Fmatrix m, r;
	m.identity();	m.rotateX(rot.x);
	r.identity();	r.rotateY(rot.y);	m.mulA_43(r);
	r.identity();	r.rotateZ(rot.z);	m.mulA_43(r);
	m.translate_over(offs);
	trans.mulB_43(m);
}

// The move as animations: hands-rig OMFs read straight from $game_meshes$ ([weapon_lowered] anim_down /
// anim_up, without .omf), in which only the root bone (bip01, track 0) moves. Per frame the bone's transform
// is kept as a delta from the normal (weapon up) pose in the bone's own frame -- the key the engine itself
// turns into a bone matrix with mk_xform -- frames slerped / lerped, 30 per second (the OMF sample rate).
//   anim_down	going down: frame 0 = up, last frame = down.
//   anim_up		coming back up: frame 0 = down, last frame = up. Without it the way down plays backwards.
// A weapon can have its own in its hud section as lowered_anim_down / lowered_anim_up (lower_anims).
// Without the way down the weapon does not move on the hud (a warning in the log); the mode itself still works.
struct SLowerAnim
{
	float					fps;
	xr_vector<Fvector>		T;
	xr_vector<Fquaternion>	Q;
	bool					valid;
	shared_str				cam;		// its camera animation (anims\camera_effects\weapon\<OMF name>.anm), if there is one

	float	length	() const	{ return float(T.size() - 1) / fps; }
	// the delta at a share of the animation (0 = first frame, 1 = last)
	void	sample	(float u, Fquaternion& q, Fvector& p) const
	{
		const float	fr	= _max(0.f, u) * float(T.size() - 1);
		u32			i0	= (u32)iFloor(fr);
		if (i0 > T.size() - 2)	i0 = T.size() - 2;
		const float	a	= _min(1.f, fr - float(i0));
		q.slerp	(Q[i0], Q[i0 + 1], a);
		p.lerp	(T[i0], T[i0 + 1], a);
	}
};
static const SLowerAnim	s_no_anim = { 0.f, xr_vector<Fvector>(), xr_vector<Fquaternion>(), false };

// quaternions as (x, y, z, w) with the Hamilton product -- the OMF key's own layout; kept apart from
// Fquaternion so the delta is exactly what the key holds, converted only at the end
struct SQ { float x, y, z, w; };
static SQ	sq_mul	(const SQ& a, const SQ& b)
{
	SQ r;
	r.x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y;
	r.y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x;
	r.z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w;
	r.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z;
	return r;
}
static SQ	sq_norm	(const SQ& a)
{
	float l = _sqrt(a.x * a.x + a.y * a.y + a.z * a.z + a.w * a.w);
	if (l <= 0.f)	l = 1.f;
	SQ r = { a.x / l, a.y / l, a.z / l, a.w / l };
	return r;
}
static SQ	sq_conj	(const SQ& a)		{ SQ r = { -a.x, -a.y, -a.z, a.w }; return r; }
static Fvector sq_rot	(const SQ& q, const Fvector& v)
{
	SQ p = { v.x, v.y, v.z, 0.f };
	p = sq_mul(sq_mul(q, p), sq_conj(q));
	Fvector r;	r.set(p.x, p.y, p.z);
	return r;
}

// Track 0 of the first motion of an OMF ($game_meshes$\<name>.omf), as deltas from frame `ref` (the weapon-up
// pose): inverse(M(ref)) * M(i), i.e. rotation q(ref)^-1 q(i), translation q(ref)^-1 (T(i) - T(ref)).
// Key layout as the engine's motion loader reads it: a flags byte (1 = has translation keys, 2 = one constant
// rotation key, 4 = 16-bit translation keys), rotation keys s16 x,y,z,w / 32767 after a crc, translation keys
// s8 / s16 x,y,z times sizeT plus initT after a crc. Both parameter layouts of the motion-params chunk are
// irrelevant here -- only OGF_S_MOTIONS is read.
static void load_anim_omf(SLowerAnim& A, LPCSTR name, bool ref_last)
{
	A.valid		= false;
	// The camera goes with it the way it does with every hud motion (attachable_hud_item::anim_play): an .anm
	// named after the motion -- here the OMF's file name -- in camera_effects\weapon\, started with the move.
	{
		LPCSTR		base	= strrchr(name, '\\');
		base				= base ? base + 1 : name;
		string_path	anm, ce;
		strconcat	(sizeof(anm), anm, "camera_effects\\weapon\\", base, ".anm");
		A.cam				= FS.exist(ce, "$game_anims$", anm) ? shared_str(anm) : shared_str();
	}
	string_path	fn;
	xr_sprintf	(fn, "%s.omf", name);
	if (!FS.exist("$game_meshes$", fn))	{ Msg("! [weapon_lowered] no animation file %s", fn); return; }
	IReader* F	= FS.r_open("$game_meshes$", fn);
	if (!F)		return;
	IReader* MS	= F->open_chunk(14);				// OGF_S_MOTIONS
	IReader* M	= MS ? MS->open_chunk(1) : 0;		// chunk 0 = the motion count, 1 = the first motion
	if (M)
	{
		shared_str	mname;
		M->r_stringZ(mname);
		const u32	n	= M->r_u32();
		const u8	fl	= M->r_u8();
		xr_vector<SQ>		q(n);
		xr_vector<Fvector>	t(n);
		if (!(fl & 2))	M->r_u32();						// crc
		for (u32 i = 0; i < n; ++i)
		{
			if (i && (fl & 2))	{ q[i] = q[0]; continue; }	// one constant key
			q[i].x = M->r_s16() / 32767.f;
			q[i].y = M->r_s16() / 32767.f;
			q[i].z = M->r_s16() / 32767.f;
			q[i].w = M->r_s16() / 32767.f;
		}
		xr_vector<Fvector>	keys;
		Fvector				size;	size.set(0, 0, 0);
		if (fl & 1)
		{
			M->r_u32();									// crc
			keys.resize	(n);
			for (u32 i = 0; i < n; ++i)
			{
				for (int c = 0; c < 3; ++c)				// one read per statement: the order matters
					keys[i][c] = (fl & 4) ? float(M->r_s16()) : float(s8(M->r_u8()));
			}
			M->r_fvector3(size);
		}
		Fvector init;	M->r_fvector3(init);
		for (u32 i = 0; i < n; ++i)
		{
			if (keys.empty())	t[i] = init;
			else				t[i].set(keys[i].x * size.x + init.x, keys[i].y * size.y + init.y, keys[i].z * size.z + init.z);
		}
		if (n >= 2)
		{
			const u32	r	= ref_last ? n - 1 : 0;
			const SQ	q0i	= sq_conj(sq_norm(q[r]));
			A.fps			= 30.f;
			for (u32 i = 0; i < n; ++i)
			{
				const SQ	d	= sq_norm(sq_mul(q0i, q[i]));
				Fvector		dt;	dt.sub(t[i], t[r]);
				A.T.push_back	(sq_rot(q0i, dt));
				Fquaternion	qq;	qq.set(d.w, d.x, d.y, d.z);		// Fquaternion::set takes (w, x, y, z)
				A.Q.push_back	(qq);
			}
			A.valid			= true;
		}
		if (!A.valid)	Msg("! [weapon_lowered] %s: motion \"%s\" has %d frames -- too short, not used", fn, *mname, n);
		M->close();
	}
	else
		Msg("! [weapon_lowered] %s: no motion in it", fn);
	if (MS)		MS->close();
	FS.r_close	(F);
}

// Every OMF once (keyed by path and by which frame is the weapon-up pose); 0 when missing or unusable.
static xr_map<xr_string, SLowerAnim>	s_anim_files;

static const SLowerAnim* get_anim(LPCSTR name, bool ref_last)
{
	xr_string key	= name;
	key				+= ref_last ? "|up" : "|down";
	xr_map<xr_string, SLowerAnim>::iterator it = s_anim_files.find(key);
	if (it == s_anim_files.end())
	{
		it = s_anim_files.insert(std::make_pair(key, s_no_anim)).first;
		load_anim_omf(it->second, name, ref_last);
	}
	return it->second.valid ? &it->second : 0;
}

// The pair a weapon plays, per hud section: its own lowered_anim_down / lowered_anim_up there, each falling
// back to the [weapon_lowered] anim_down / anim_up default. An own way down without an own way up plays
// backwards (the default way up would start from another pose); a file that is not there falls back to
// the default (the log says which).
struct SLowerPair
{
	const SLowerAnim*	down;
	const SLowerAnim*	up;
};
static xr_map<shared_str, SLowerPair>	s_lower_by_hud;

static const SLowerPair& default_lower_anims()
{
	static bool			loaded = false;
	static SLowerPair	P = { 0, 0 };
	if (loaded)			return P;
	loaded				= true;
	if (pSettings->line_exist("weapon_lowered", "anim_down"))
		P.down			= get_anim(pSettings->r_string("weapon_lowered", "anim_down"), false);
	if (!P.down)
	{
		Msg("! [weapon_lowered] no way-down animation ([weapon_lowered] anim_down): a weapon without its own does not move on the hud when lowered");
		return P;										// the way up only goes with a way down
	}
	if (pSettings->line_exist("weapon_lowered", "anim_up"))
		P.up			= get_anim(pSettings->r_string("weapon_lowered", "anim_up"), true);
	return P;
}

static const SLowerPair& lower_anims(const shared_str& hud_sect)
{
	xr_map<shared_str, SLowerPair>::iterator it = s_lower_by_hud.find(hud_sect);
	if (it != s_lower_by_hud.end())	return it->second;
	SLowerPair P	= default_lower_anims();
	if (hud_sect.size())
	{
		const SLowerAnim* own_down	= pSettings->line_exist(hud_sect, "lowered_anim_down") ?
										get_anim(pSettings->r_string(hud_sect, "lowered_anim_down"), false) : 0;
		const SLowerAnim* own_up	= pSettings->line_exist(hud_sect, "lowered_anim_up") ?
										get_anim(pSettings->r_string(hud_sect, "lowered_anim_up"), true) : 0;
		if (own_down)			{ P.down = own_down; P.up = own_up; }
		else if (own_up && P.down)	P.up = own_up;
	}
	return s_lower_by_hud.insert(std::make_pair(hud_sect, P)).first->second;
}

// The weapon-down move's camera animation on the actor's camera, the same way attachable_hud_item::anim_play
// starts a hud motion's: a weapon-action effector, eased in from whatever weapon-action camera is running.
static void play_lower_cam(CActor* pActor, const shared_str& anm)
{
	if (!IsGameTypeSingle() || pActor != Level().CurrentControlEntity())	return;
	CAnimatorCamEffector*	cur	= smart_cast<CAnimatorCamEffector*>(pActor->Cameras().GetCamEffector(eCEWeaponAction));
	Fmatrix					from;
	const bool				has_from = (cur != 0);
	if (cur)				from = cur->OffsetXForm();
	CAnimatorCamEffector*	e	= xr_new<CAnimatorCamEffector>();
	e->SetType				(eCEWeaponAction);
	e->SetHudAffect			(false);
	e->SetCyclic			(false);
	e->Start				(anm.c_str());
	if (has_from)			e->SetBlendFrom(from, 0.15f);
	pActor->Cameras().AddCamEffector(e);
}

// A draw starts the move over: always up, whatever pose it was put away in -- except on a base, where a
// firearm or a grenade comes out already carried low (no lowering move, no camera animation).
void CHudItem::ResetLoweredPose()
{
	m_fLoweredFactor		= 0.f;
	m_bLowerGoingDown		= false;
	m_bLowerModeOn			= false;
	m_fLowerFromBlend		= 0.f;
	m_bLowerAnimUp			= false;
	m_fLowerRate			= 0.f;
	if (CActor* a = smart_cast<CActor*>(object().H_Parent()))
		if (a->InBaseZone() && CActor::IsLowerable(&item()))
		{
			m_fLoweredFactor	= 1.f;
			m_bLowerGoingDown	= true;
			m_bLowerModeOn		= true;	// came out already down: nothing was pressed
		}
}

bool CHudItem::LoweredBlocksWeapon() const
{
	if (m_fLoweredFactor <= 0.f)	return false;
	if (m_bLowerGoingDown)			return true;
	// on the way up: the factor runs linearly in time at the length of the animation driving the move, and the
	// move always starts from the bottom (the key waits for the end), so the time since the raise began is
	// (1 - factor) * length
	const SLowerPair&	P	= lower_anims(HudSection());
	const SLowerAnim&	A	= P.down ? *P.down : s_no_anim;
	const SLowerAnim&	U	= P.up ? *P.up : s_no_anim;
	const float t	= !A.valid ? 0.3f : (m_bLowerAnimUp && U.valid) ? U.length() : A.length();
	const float lt	= READ_IF_EXISTS(pSettings, r_float, HudSection(), "lock_time_lowered_up",
						READ_IF_EXISTS(pSettings, r_float, "weapon_lowered", "lock_time_up", 0.3f));
	return (1.f - m_fLoweredFactor) * t < lt;
}

void CHudItem::UpdateLoweredPose(Fmatrix& trans, CActor* pActor)
{
	const bool down	= pActor->IsWeaponLowered() && pActor->inventory().ActiveItem() == &item() &&
					  !(pActor->MovingState() & mcSprint);
	// The left hand with a detector does what it does when this weapon is put away / drawn: the mode going on
	// plays its anm_wpn_hide, going off its anm_wpn_show (TryPlayDetectorCompanion: only with this weapon in
	// the right hand and a detector in the left). Keyed to the MODE, not to the direction of the move: a
	// sprint lifts the weapon and puts it back down by itself, and the hand must then play its own sprint
	// end, not a holster. Nothing while sprinting (the weapon does not move then), nothing when it is
	// already where the mode puts it.
	{
		const bool	mode	= pActor->IsWeaponLowered() && pActor->inventory().ActiveItem() == &item();
		if (mode != m_bLowerModeOn)
		{
			m_bLowerModeOn		= mode;
			// ...and only from a rest at an end: pressed again halfway (the key spammed), the hand would start
			// its holster or draw over again for a move that only turns back
			const bool	moves	= !(pActor->MovingState() & mcSprint) &&
								  (mode ? m_fLoweredFactor <= 0.f : m_fLoweredFactor >= 1.f);
			if (moves && pActor->inventory().ActiveItem() == &item())
				TryPlayDetectorCompanion(shared_str(mode ? "anm_hide" : "anm_show"));
		}
	}
	const SLowerPair&	P	= lower_anims(HudSection());
	const SLowerAnim&	A	= P.down ? *P.down : s_no_anim;
	const SLowerAnim&	U	= P.up ? *P.up : s_no_anim;
	// the weapon-down factor runs at the length of the animation of the way it is going
	// (no animation: the weapon stays where it is on the hud, the mode itself still works -- a short ramp
	// for what goes by the factor: the crosshair, the blocked actions)
	if (down != m_bLowerGoingDown)
	{
		m_bLowerGoingDown	= down;
		// A move that starts from a rest at an end takes the animation of its way, and its camera animation (the
		// way up only when the weapon is not up already). A change of mind HALFWAY keeps the animation that is
		// playing and runs it back -- the other one does not stand where this one does, and handing over to it
		// (with a fade) dragged the hud across to a pose of its own on every press of a spammed key -- and starts
		// no camera animation: that one would play the whole move from its start for a part of it.
		const bool	from_end	= down ? (m_fLoweredFactor <= 0.f) : (m_fLoweredFactor >= 1.f);
		if (from_end)
		{
			const bool	want_up	= !down && U.valid;
			const SLowerAnim*	C	= down ? (A.valid ? &A : 0) : ((m_fLoweredFactor > 0.f && U.valid) ? &U : 0);
			// The way up is the raise only while this weapon is still in the hands. Put away while lowered, it
			// stays the active item through its hide motion and stops being it once that ends -- which reads
			// here as "not down any more", and the raise's camera played after the holster, with empty hands.
			const bool	in_hands	= pActor->inventory().ActiveItem() == &item();
			if (C && C->cam.size() && in_hands)	play_lower_cam(pActor, C->cam);
			// the two animations should meet at the ends; where they do not, fade over from the pose the hud is in
			if (want_up != m_bLowerAnimUp && m_fLoweredFactor > 0.f && A.valid && U.valid)
			{
				m_lower_from_q	= m_lower_cur_q;
				m_lower_from_p	= m_lower_cur_p;
				m_fLowerFromBlend = 1.f;
			}
			m_bLowerAnimUp		= want_up;
			m_fLowerRate		= down ? 1.f : -1.f;		// from a rest: at the animation's own pace at once
		}
	}
	// the move's speed turns over smoothly ([weapon_lowered] reverse_time): it slows down, stops and comes back,
	// instead of jumping from full speed one way to full speed the other
	{
		const float rt		= READ_IF_EXISTS(pSettings, r_float, "weapon_lowered", "reverse_time", 0.12f);
		const float target	= down ? 1.f : -1.f;
		const float step	= Device.fTimeDelta / _max(rt, 0.01f);
		if (m_fLowerRate < target)	m_fLowerRate = _min(m_fLowerRate + step, target);
		else						m_fLowerRate = _max(m_fLowerRate - step, target);
	}
	// the factor runs at the length of the animation that drives the move
	// (no animation: the weapon stays where it is on the hud, the mode itself still works -- a short ramp
	// for what goes by the factor: the crosshair, the blocked actions)
	const float t	= !A.valid ? 0.3f : (m_bLowerAnimUp && U.valid) ? U.length() : A.length();
	m_fLoweredFactor += m_fLowerRate * Device.fTimeDelta / _max(t, 0.01f);
	clamp(m_fLoweredFactor, 0.f, 1.f);
	if (m_fLoweredFactor <= 0.f && m_fLowerRate < 0.f)	m_fLowerRate = 0.f;		// at rest at an end
	if (m_fLoweredFactor >= 1.f && m_fLowerRate > 0.f)	m_fLowerRate = 0.f;
	if (m_fLowerFromBlend > 0.f)
	{
		const float bt		= READ_IF_EXISTS(pSettings, r_float, "weapon_lowered", "anim_blend", 0.15f);
		m_fLowerFromBlend	-= Device.fTimeDelta / _max(bt, 0.01f);
		if (m_fLowerFromBlend < 0.f)	m_fLowerFromBlend = 0.f;
	}
	if (m_fLoweredFactor <= 0.f)	{ m_fLowerFromBlend = 0.f; return; }

	attachable_hud_item* hi = HudItemData();
	if (!hi)						return;

	if (A.valid)
	{
		// the frame the weapon-down factor stands at, the animation's own timing doing the easing: down =
		// the way down at the factor, up = the way up at 1 - factor (or the way down played backwards)
		Fquaternion	q;
		Fvector		p;
		if (m_bLowerAnimUp && U.valid)	U.sample(1.f - m_fLoweredFactor, q, p);
		else							A.sample(m_fLoweredFactor, q, p);
		if (m_fLowerFromBlend > 0.f)
		{
			const float w	= m_fLowerFromBlend * m_fLowerFromBlend * (3.f - 2.f * m_fLowerFromBlend);	// smoothstep
			Fquaternion	qb;	qb.slerp(q, m_lower_from_q, w);	q = qb;
			Fvector		pb;	pb.lerp(p, m_lower_from_p, w);	p = pb;
		}
		m_lower_cur_q	= q;
		m_lower_cur_p	= p;
		Fmatrix		d;	d.mk_xform(q, p);
		// ADDITIVE on bip01: the delta acts in the bone's own frame -- about where the weapon animation has
		// put the bone this frame, along its axes -- not about the hud origin. With F = the bone's frame
		// (hands attach * bone model matrix) the whole hud gets F * d * F^-1, which leaves bip01 at F * d.
		Fmatrix		F;
		const Fmatrix	before	= trans;
		if (g_player_hud && g_player_hud->hands_bone_frame("bip01", F))
		{
			Fmatrix Fi;	Fi.invert(F);
			Fmatrix m;	m.mul_43(F, d);	m.mulB_43(Fi);
			trans.mulB_43	(m);
		}
		else
			trans.mulB_43	(d);
		// so that a detector in the left hand can stay up (player_hud::update)
		if (g_player_hud)	g_player_hud->set_lowered_delta(before, trans);
	}
}

void CWeapon::UpdateHudAdditonal		(Fmatrix& trans)
{
	CActor* pActor	= smart_cast<CActor*>(H_Parent());
	if(!pActor)		return;

	UpdateLoweredPose(trans, pActor);

	if (IsScopeAttached())
	{
		attachable_hud_item* hi = HudItemData();
		const float k = 1.f - _max(0.f, _min(1.f, m_zoom_params.m_fZoomRotationFactor));
		if (hi && k > 0.f)
		{
			const bool wide = hi->m_measures.m_prop_flags.test(hud_item_measures::e_16x9_mode_now);
			shared_str sc = GetCurrentScopeSection();
			Fvector spos, srot;
			if (read_scoped_hud_offset(sc.size() ? *sc : nullptr, *hi->m_sect_name, wide, spos, srot))
			{
				spos.mul(k);	srot.mul(k);
				apply_hud_offset(trans, spos, srot);
			}
		}
	}

	if(		(IsZoomed() && m_zoom_params.m_fZoomRotationFactor<=1.f) ||
			(!IsZoomed() && m_zoom_params.m_fZoomRotationFactor>0.f))
	{
		u8 idx = GetCurrentHudOffsetIdx();
//		if(idx==0)					return;

		attachable_hud_item*		hi = HudItemData();
		R_ASSERT					(hi);
		Fvector						curr_offs, curr_rot;
		curr_offs					= hi->m_measures.m_hands_offset[0][idx];//pos,aim
		curr_rot					= hi->m_measures.m_hands_offset[1][idx];//rot,aim

		// While the in-game HUD tuner is active (hud_adj_mode, Mixed build: Shift+Num1/2) let it drive the
		// aim offset directly -- otherwise the per-scope override swallows the tuner's changes.
		extern u32 hud_adj_mode;
		// ...but the tuner edits the hud measures' aim offset, which is the WEAPON's (its iron sights'), while
		// with a scope on the scope's own aim_hud_offset_* is what is shown: switching the tuner on jumped the
		// gun to the iron-sight pose (the TOZ-34's -0.006 for the PU's 0.001). So when it comes on with a scope,
		// the scope's values (the alter pose's, if that is the one up) are put into the measures for it to start
		// from -- and its printout is then the scope's keys --, and the weapon's own come back when it goes off.
		if (idx == 1)
		{
			const bool	wide	= hi->m_measures.m_prop_flags.test(hud_item_measures::e_16x9_mode_now);
			if (hud_adj_mode != 0 && !m_hud_adj_scope_seeded && IsScopeAttached())
			{
				Fvector		spos, srot;
				shared_str	sc		= (AlterZoomBlend() >= 0.5f) ? AlterZoomSection() : GetCurrentScopeSection();
				if (read_scope_aim_offset(sc.size() ? *sc : nullptr, *hi->m_sect_name, wide, spos, srot,
										  AlterZoomBlend() >= 0.5f))
				{
					m_hud_adj_saved_pos					= hi->m_measures.m_hands_offset[0][1];
					m_hud_adj_saved_rot					= hi->m_measures.m_hands_offset[1][1];
					hi->m_measures.m_hands_offset[0][1]	= spos;
					hi->m_measures.m_hands_offset[1][1]	= srot;
					m_hud_adj_scope_seeded				= true;
				}
			}
			else if (hud_adj_mode == 0 && m_hud_adj_scope_seeded)
			{
				hi->m_measures.m_hands_offset[0][1]		= m_hud_adj_saved_pos;
				hi->m_measures.m_hands_offset[1][1]		= m_hud_adj_saved_rot;
				m_hud_adj_scope_seeded					= false;
			}
			curr_offs	= hi->m_measures.m_hands_offset[0][1];
			curr_rot	= hi->m_measures.m_hands_offset[1][1];
		}
		if (idx==1 && hud_adj_mode == 0)
		{
			bool	wide = hi->m_measures.m_prop_flags.test(hud_item_measures::e_16x9_mode_now);

			// Gunslinger: aiming through an ATTACHED scope uses the scope's own (higher/further-back) aim
			// offset, not the iron sights'. Without an attached scope, curr_offs already holds the measures'
			// aim pose (from aim_hud_offset_*) -- the right base for an integrated sight.
			if (IsScopeAttached())
			{
				Fvector	spos, srot;
				shared_str sc = GetCurrentScopeSection();
				if (read_scope_aim_offset(sc.size() ? *sc : nullptr, *hi->m_sect_name, wide, spos, srot))
				{
					curr_offs	= spos;
					curr_rot	= srot;
				}
			}

			// GS alter zoom: blend the aim offset smoothly toward the second aim pose (eased, never snap).
			// AlterZoomSection() resolves to the attached scope's section OR, for an integrated sight
			// (scope_status 0, e.g. the P90), the weapon HUD section -- where alter_aim_hud_offset_* live.
			// This blend used to sit INSIDE the IsScopeAttached() branch, so integrated sights toggled their
			// alter FOV/zoom but the aim offset never moved. Now it runs for both.
			const float ab = AlterZoomBlend();
			if (ab > 0.f)
			{
				shared_str asec = AlterZoomSection();
				Fvector apos, arot;
				if (read_scope_aim_offset(asec.size() ? *asec : nullptr, *hi->m_sect_name, wide, apos, arot, true))
				{
					curr_offs.lerp(curr_offs, apos, ab);
					curr_rot.lerp (curr_rot,  arot, ab);
				}
			}
		}

		curr_offs.mul				(m_zoom_params.m_fZoomRotationFactor);
		curr_rot.mul				(m_zoom_params.m_fZoomRotationFactor);

		Fmatrix						hud_rotation;
		hud_rotation.identity		();
		hud_rotation.rotateX		(curr_rot.x);

		Fmatrix						hud_rotation_y;
		hud_rotation_y.identity		();
		hud_rotation_y.rotateY		(curr_rot.y);
		hud_rotation.mulA_43		(hud_rotation_y);

		hud_rotation_y.identity		();
		hud_rotation_y.rotateZ		(curr_rot.z);
		hud_rotation.mulA_43		(hud_rotation_y);

		hud_rotation.translate_over	(curr_offs);
		trans.mulB_43				(hud_rotation);

		if(pActor->IsZoomAimingMode())
			m_zoom_params.m_fZoomRotationFactor += Device.fTimeDelta/m_zoom_params.m_fZoomRotateTime;
		else
			m_zoom_params.m_fZoomRotationFactor -= Device.fTimeDelta/m_zoom_params.m_fZoomRotateTime;

		clamp(m_zoom_params.m_fZoomRotationFactor, 0.f, 1.f);
	}
}

void CWeapon::SetAmmoElapsed(int ammo_count)
{
	iAmmoElapsed				= ammo_count;

	u32 uAmmo					= u32(iAmmoElapsed);

	if (uAmmo != m_magazine.size())
	{
		if (uAmmo > m_magazine.size())
		{
			CCartridge			l_cartridge; 
			l_cartridge.Load	(*m_ammoTypes[m_ammoType], u8(m_ammoType));
			while (uAmmo > m_magazine.size())
				m_magazine.push_back(l_cartridge);
		}
		else
		{
			while (uAmmo < m_magazine.size())
				m_magazine.pop_back();
		};
	};
}

u32	CWeapon::ef_main_weapon_type	() const
{
	VERIFY	(m_ef_main_weapon_type != u32(-1));
	return	(m_ef_main_weapon_type);
}

u32	CWeapon::ef_weapon_type	() const
{
	VERIFY	(m_ef_weapon_type != u32(-1));
	return	(m_ef_weapon_type);
}

bool CWeapon::IsNecessaryItem	    (const shared_str& item_sect)
{
	return (std::find(m_ammoTypes.begin(), m_ammoTypes.end(), item_sect) != m_ammoTypes.end() );
}

void CWeapon::modify_holder_params		(float &range, float &fov) const
{
	if (!IsScopeAttached()) {
		inherited::modify_holder_params	(range,fov);
		return;
	}
	range	*= m_addon_holder_range_modifier;
	fov		*= m_addon_holder_fov_modifier;
}

// The flat scope picture is on screen: the very condition render_item_ui_query draws it under, minus the
// alive-detector frames that share that hook.
bool CWeapon::Scope2DPictureOn()
{
	return m_pInventory && m_pInventory->ActiveItem() == this && !IsAlterZoom()
		&& IsZoomed() && ZoomHideCrosshair() && ZoomTexture() && Scope2DReady();
}

bool CWeapon::render_item_ui_query()
{
	bool b_is_active_item = (m_pInventory->ActiveItem()==this);
	// GS render_item_ui_query_reimpl (collimator.pas:466) bails on `IsAlterZoom` before anything else:
	// in the alter pose the eye is on the BACKUP sight, not behind the optic, so the full-screen scope
	// picture must come off entirely -- you look at the world and the little iron/red-dot sight on top
	// of the scope. Ours kept painting the scope over the alter pose, which is only invisible while the
	// 3D lens is on (a lensed optic has no 2D picture to paint).
	if (IsAlterZoom())	return false;
	// The picture comes off the moment the aim is released, even though the magnification is still
	// easing out behind it (ScopeFadeFactor keeps running): the eye leaves the optic first.
	bool res = b_is_active_item && IsZoomed() && ZoomHideCrosshair() && ZoomTexture() && Scope2DReady();
	// The alive detector draws through this same hook, and it must work on a weapon that has NO 2D scope
	// picture -- a PiP/lensed optic deliberately returns ZoomTexture() == NULL (see UseScopeTexture), which
	// is exactly the gauss's case. On a LENSED optic the frames belong to the LENS frame only: drawn there
	// they land in the magnified capture and appear inside the lens (GS), while the presented normal frames
	// stay clean -- which is why they must not be drawn over the main view.
	if (b_is_active_item && IsZoomed() && !IsRotatingToZoom() && m_pScopeVision)
		res |= (!IsLensedScope() || (g_pGamePersistent && g_pGamePersistent->m_bLensFrameNow));
	return res;
}

void CWeapon::render_item_ui()
{
	// frames first, then the scope picture over them -- the order CWeaponBinoculars uses
	if (m_pScopeVision)
	{
		// A LENSED optic projects them HERE, not in UpdateCL. SBinocVisibleObj::Update builds each rect from
		// Device.mFullTransform, and that matrix is the MAGNIFIED lens one only while the lens frame is being
		// rendered -- during the game update it is still the previous, wide frame's, which is why the frames
		// sat next to the characters instead of on them. This is the ordering GS gets for free: it draws the
		// UI into the second viewport itself (EndSecondVP_OnUIRender -> ForcedRenderUI, LensDoubleRender.pas
		// :382), i.e. with the lens transform live. render_item_ui runs in the UI pass of that same frame, so
		// updating here projects against exactly the image the frames are about to be captured into.
		if (IsLensedScope())	m_pScopeVision->Update();
		m_pScopeVision->Draw();
	}
	if (!ZoomTexture())		return;					// lensed/collimator optic: no 2D picture to draw
	ApplyScopeUIMotion		();						// the shot and the walk shove the sight picture about
	{
		Fvector si;
		if (ScopeReticleAutoIllum(si))	ApplyScopeIllumUI();	// a tritium reticle's glow eases all the time
	}
	ZoomTexture()->Update	();
	ZoomTexture()->Draw		();
}

bool CWeapon::unlimited_ammo() 
{ 
	if (IsGameTypeSingle())
		return psActorFlags.test(AF_UNLIMITEDAMMO) && 
				m_DefaultCartridge.m_flags.test(CCartridge::cfCanBeUnlimited); 

	return ((GameID() != eGameIDArtefactHunt) && 
			(GameID() != eGameIDCaptureTheArtefact) &&
			m_DefaultCartridge.m_flags.test(CCartridge::cfCanBeUnlimited)); 
			
};

LPCSTR	CWeapon::GetCurrentAmmo_ShortName	()
{
	if (m_magazine.empty()) return ("");
	CCartridge &l_cartridge = m_magazine.back();
	return *(l_cartridge.m_InvShortName);
}

float CWeapon::Weight() const
{
	float res = CInventoryItemObject::Weight();
	if(IsGrenadeLauncherAttached()&&GetGrenadeLauncherName().size()){
		res += pSettings->r_float(GetGrenadeLauncherName(),"inv_weight");
	}
	if(IsScopeAttached()&&GetScopeName().size()){
		res += pSettings->r_float(GetScopeName(),"inv_weight");
	}
	if(IsSilencerAttached()&&GetSilencerName().size()){
		res += pSettings->r_float(GetSilencerName(),"inv_weight");
	}
	
	if(iAmmoElapsed)
	{
		float w		= pSettings->r_float(*m_ammoTypes[m_ammoType],"inv_weight");
		float bs	= pSettings->r_float(*m_ammoTypes[m_ammoType],"box_size");

		res			+= w*(iAmmoElapsed/bs);
	}
	return res;
}

u32 CWeapon::Cost() const
{
	u32 res = CInventoryItem::Cost();
	if (IsGrenadeLauncherAttached() && GetGrenadeLauncherName().size())
	{
		res += pSettings->r_u32(GetGrenadeLauncherName(), "cost");
	}
	if (IsScopeAttached() && GetScopeName().size())
	{
		res += pSettings->r_u32(GetScopeName(), "cost");
	}
	if (IsSilencerAttached() && GetSilencerName().size())
	{
		res += pSettings->r_u32(GetSilencerName(), "cost");
	}

	if (iAmmoElapsed)
	{
		float w = pSettings->r_float(m_ammoTypes[m_ammoType].c_str(), "cost");
		float bs = pSettings->r_float(m_ammoTypes[m_ammoType].c_str(), "box_size");

		res += iFloor(w * (iAmmoElapsed / bs));
	}
	return res;
}

bool CWeapon::show_crosshair()
{
	if (LoweredBlocksWeapon())	return false;		// weapon down: no cross until a shot could leave (the actor shows the dot)
	// GS: an enabled laser designator replaces the crosshair -- you aim with the dot, so hide it
	if (m_bLaserInstalled && m_bLaserEnabled)	return false;
	return !IsPending() && ( !IsZoomed() || !ZoomHideCrosshair() );
}

bool CWeapon::show_indicators()
{
	// GS drawingame_conditions (ActorUtils.pas:3262) opens with `if IsLensFrameNow() then result := false`:
	// the ingame HUD is not drawn while the PiP lens is up -- looking through the scope shows the scope,
	// not the indicators. The vanilla rule below only covers the 2D full-screen scope picture, which a
	// lensed scope deliberately does not use (UseScopeTexture -> ZoomTexture() == NULL), so it never fired
	// for a PiP optic. Includes the alter pose (backup 1x sight, lens faded out): the user wants the HUD
	// gone for the whole aim on such a scope, not just while the eye is behind the lens.
	if (IsZoomed() && IsLensedScope())	return false;
	// ...the same for the lens-off prism mode (CWeapon::IsScopePrismCfg, the "fake 3D" scopes): an optic looked
	// through all the same, only drawn differently -- the HUD went only for the 2D picture and the PiP lens
	if (IsZoomed() && IsScopePrismCfg())	return false;
	// ...and GS's own key for the flat-scope case (IsUIForceHiding, collimator.pas:301), which is what
	// the very same optic falls back to once the 3D lens is switched off in the options.
	// NOT for a collimator: a red dot leaves the whole screen visible, so blanking the indicators
	// behind it only throws information away -- the HUD goes only for an optic you actually look
	// THROUGH (the PiP lens above, or the flat 2D scope picture below). Ours inherit zoom_hide_ui
	// from the generic scope addon base, which is how 23 of the 49 collimator scope entries
	// (cobra / pka / rakurs) ended up hiding the HUD like a real scope (user 2026-08-29).
	if (IsZoomed() && ZoomHideUI() && !IsCollimatorScope())	return false;
	return ! ( IsZoomed() && ZoomTexture() );
}

float CWeapon::GetConditionToShow	() const
{
	return	(GetCondition());//powf(GetCondition(),4.0f));
}

BOOL CWeapon::ParentMayHaveAimBullet	()
{
	CObject* O=H_Parent();
	CEntityAlive* EA=smart_cast<CEntityAlive*>(O);
	return EA && EA->cast_actor()!=0;
}

// A weapon lying in the world has no parent, and one in a stash has a parent that is no entity:
// neither is the actor's. The fire state asks this every frame once the magazine is empty, and a
// weapon dropped mid-burst comes back online still in that state (wpn_state is saved).
BOOL CWeapon::ParentIsActor	()
{
	CObject* O=H_Parent();
	CEntityAlive* EA=smart_cast<CEntityAlive*>(O);
	return EA && EA->cast_actor()!=0;
}

extern u32 hud_adj_mode;

void CWeapon::debug_draw_firedeps()
{
#ifdef DEBUG
	if(hud_adj_mode==5||hud_adj_mode==6||hud_adj_mode==7)
	{
		CDebugRenderer			&render = Level().debug_renderer();

		if(hud_adj_mode==5)
		{
			render.draw_aabb(get_LastFP(), 0.005f, 0.005f, 0.005f, color_xrgb(255, 0, 0));
			if(!m_vMuzzleFxOffsetHud.similar(Fvector().set(0.f, 0.f, 0.f)))	// moved muzzle effects point
				render.draw_aabb(get_MuzzleFxPoint(), 0.005f, 0.005f, 0.005f, color_xrgb(255, 255, 0));
		}

		if(hud_adj_mode==6)
			render.draw_aabb(get_LastFP2(), 0.005f, 0.005f, 0.005f, color_xrgb(0, 0, 255));

		if(hud_adj_mode==7)
			render.draw_aabb(get_LastSP(), 0.005f, 0.005f, 0.005f, color_xrgb(0, 255, 0));
	}
#endif // DEBUG
}

const float &CWeapon::hit_probability	() const
{
	VERIFY					((g_SingleGameDifficulty >= egdNovice) && (g_SingleGameDifficulty <= egdMaster)); 
	return					(m_hit_probability[egdNovice]);
}

void CWeapon::OnStateSwitch	(u32 S)
{
	inherited::OnStateSwitch(S);
	m_dwAmmoCurrentCalcFrame = 0;

	// A HOLSTERED weapon (still owned) stops being ticked by UpdateFlashlight/UpdateLaserDot (those run only for
	// the ACTIVE HUD weapon), so its mounted light + laser dot would otherwise FREEZE at the last position and
	// only refresh when drawn again -- kill both when it enters the hidden state. A DROPPED weapon (independent
	// world object, no parent) is the exception: the UpdateCL world-branch keeps ticking its flashlight, so KEEP
	// the flashlight lit if it was on (a dropped weapon with the flashlight on keeps shining). The laser dot is
	// actor-active-only, so always stop it.
	if (S == eHidden)
	{
		const bool dropped = (H_Parent() == nullptr);	// independent world object vs holstered (still owned)
		if (!(dropped && m_bFlashEnabled))	StopFlashlight();
		StopLaserDot	();
	}

	// The vanilla reload DOF lived here: a CEffectorDOF armed on entering eReload that undid itself
	// after a FIXED `reload_dof.w` seconds, so it drifted out of step with the animation it was
	// supposed to follow. GS instead arms the DOF from the animation itself and releases it a set
	// time before that animation ENDS -- see CHudItem::PlayHUDMotion / UpdateCL.
}

void CWeapon::OnAnimationEnd(u32 state) 
{
	inherited::OnAnimationEnd(state);
}

u8 CWeapon::GetCurrentHudOffsetIdx()
{
	CActor* pActor	= smart_cast<CActor*>(H_Parent());
	if(!pActor)		return 0;
	
	bool b_aiming		= 	((IsZoomed() && m_zoom_params.m_fZoomRotationFactor<=1.f) ||
							(!IsZoomed() && m_zoom_params.m_fZoomRotationFactor>0.f));

	if(!b_aiming)
		return		0;
	else
		return		1;
}

void CWeapon::render_hud_mode()
{
	RenderLight();
}

bool CWeapon::MovingAnimAllowedNow()
{
	return !IsZoomed();
}

bool CWeapon::IsHudModeNow()
{
	return (HudItemData()!=NULL);
}
