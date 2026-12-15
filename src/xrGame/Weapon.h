#pragma once

#include "PhysicsShell.h"
#include "weaponammo.h"
#include "PHShellCreator.h"

#include "ShootingObject.h"
#include "hud_item_object.h"
#include "Actor_Flags.h"
#include "../Include/xrRender/KinematicsAnimated.h"
#include "../xrEngine/Render.h"		// ref_light / ref_glow for the weapon flashlight
#include "firedeps.h"
#include "game_cl_single.h"
#include "WeaponLaserBeam.h"
#include "first_bullet_controller.h"

#include "CameraRecoil.h"

class CEntity;
class ENGINE_API CMotionDef;
class CSE_ALifeItemWeapon;
class CSE_ALifeItemWeaponAmmo;
class CWeaponMagazined;
class CParticlesObject;
class CUIWindow;
class CBinocularsVision;

class CWeapon : public CHudItemObject,
				public CShootingObject
{
private:
	typedef CHudItemObject inherited;

public:
							CWeapon				();
	virtual					~CWeapon			();

	// Generic
	virtual void			Load				(LPCSTR section);

	virtual BOOL			net_Spawn			(CSE_Abstract* DC);
	// GS CanAimNow (WeaponAdditionalBuffer.pas:907): the sights may not be raised while the weapon is
	// action-processing, i.e. while a lock is up. The only lock that reaches this base class is the shot's
	// (CWeaponMagazined arms it from lock_time_<shot anim>), so the query lives here and defaults to false.
	virtual bool			AimBlockedByShot	() const { return false; }
	virtual void			net_Destroy			();
	// an object going away must be dropped from the alive-detector's tracked list (dangling pointer
	// otherwise) -- same reason CWeaponBinoculars has always overridden this
	virtual void			net_Relcase			(CObject* O);
	virtual void			net_Export			(NET_Packet& P);
	virtual void			net_Import			(NET_Packet& P);
	
	virtual CWeapon			*cast_weapon			()					{return this;}
	virtual CWeaponMagazined*cast_weapon_magazined	()					{return 0;}


	//serialization
	virtual void			save				(NET_Packet &output_packet);
	virtual void			load				(IReader &input_packet);
	virtual BOOL			net_SaveRelevant	()								{return inherited::net_SaveRelevant();}

	virtual void			UpdateCL			();
	virtual void			shedule_Update		(u32 dt);

	virtual void			renderable_Render	();
	virtual void			render_hud_mode		();
	virtual bool			need_renderable		();

	virtual void			render_item_ui		();
	virtual bool			render_item_ui_query();

	virtual void			OnH_B_Chield		();
	virtual void			OnH_A_Chield		();
	virtual void			OnH_B_Independent	(bool just_before_destroy);
	virtual void			OnH_A_Independent	();
	virtual void			OnEvent				(NET_Packet& P, u16 type);// {inherited::OnEvent(P,type);}

	virtual	void			Hit					(SHit* pHDS);

	virtual void			reinit				();
	virtual void			reload				(LPCSTR section);
	virtual void			create_physic_shell	();
	virtual void			activate_physic_shell();
	virtual void			setup_physic_shell	();

	virtual void			SwitchState			(u32 S);

	virtual void			OnActiveItem		();
	virtual void			OnHiddenItem		();
	virtual void			SendHiddenItem		();	//same as OnHiddenItem but for client... (sends message to a server)...

public:
	virtual bool			can_kill			() const;
	virtual CInventoryItem	*can_kill			(CInventory *inventory) const;
	virtual const CInventoryItem *can_kill		(const xr_vector<const CGameObject*> &items) const;
	virtual bool			ready_to_kill		() const;
	virtual bool			NeedToDestroyObject	() const; 
	virtual ALife::_TIME_ID	TimePassedAfterIndependant() const;
protected:
	//время удаления оружия
	ALife::_TIME_ID			m_dwWeaponRemoveTime;
	ALife::_TIME_ID			m_dwWeaponIndependencyTime;

	virtual bool			IsHudModeNow		();
public:
	void					signal_HideComplete	();
	virtual bool			Action(s32 cmd, u32 flags);

	enum EWeaponStates {
		eFire		= eLastBaseState+1,
		eFire2,
		eReload,
		eMisfire,
		eSwitch,
		eActionAnim,		// one-shot HUD gesture (headlamp / night-vision toggle), fire-locked
		eFireModeSwitch,	// single<->auto fire-selector gesture, fire-locked

	};
	enum EWeaponSubStates{
		eSubstateReloadBegin		=0,
		eSubstateReloadInProcess,
		eSubstateReloadEnd,
	};

	IC BOOL					IsValid				()	const		{	return iAmmoElapsed;						}
	// Does weapon need's update?
	BOOL					IsUpdating			();


	BOOL					IsMisfire			() const;
	BOOL					CheckForMisfire		();


	BOOL					AutoSpawnAmmo		() const		{ return m_bAutoSpawnAmmo; };
	bool					IsTriStateReload	() const		{ return m_bTriStateReload;}
	// see CHudItem::IsReloadingNow -- the requested state counts, not only the current one
	virtual bool			IsReloadingNow		() const		{ return GetState()==eReload || GetNextState()==eReload; }
	EWeaponSubStates		GetReloadState		() const		{ return (EWeaponSubStates)m_sub_state;}
protected:
	bool					m_bTriStateReload;
	bool					m_bZoomKeyHeld;		// aim key held (physical): set on kWPN_ZOOM CMD_START, cleared on CMD_STOP
	// TOGGLE aim (wpn_aim_toggle 1) only: the player asked to aim but the weapon was busy, so the
	// press was dropped. Replaces the physical key as the "resume aiming" signal there -- in toggle
	// mode the key is released immediately and holding it means nothing.
	bool					m_bZoomToggleWanted;
	u8						m_sub_state;
	// a misfire happens, you'll need to rearm weapon
	bool					bMisfire;
	// guarantees at least one clean shot right after a jam is cleared (no back-to-back jams)
	bool					m_bMisfireCooldown;

	BOOL					m_bAutoSpawnAmmo;

public:
			bool IsGrenadeLauncherAttached	() const;
			bool IsScopeAttached			() const;
			bool IsSilencerAttached			() const;

	virtual bool GrenadeLauncherAttachable();
	virtual bool ScopeAttachable();
	virtual bool SilencerAttachable();
			
	ALife::EWeaponAddonStatus	get_GrenadeLauncherStatus	() const { return m_eGrenadeLauncherStatus; }
	ALife::EWeaponAddonStatus	get_ScopeStatus				() const { return m_eScopeStatus; }
	ALife::EWeaponAddonStatus	get_SilencerStatus			() const { return m_eSilencerStatus; }

	virtual bool UseScopeTexture();
	virtual bool IsGrenadeMode() const { return false; }	// CWeaponMagazinedWGrenade overrides -> aiming the GL, not the weapon
	// Gunslinger IsLensedScopeInstalled: an attached scope flagged need_lens_frame uses the 3D PiP lens
	// (weapon stays rendered, no 2D full-screen scope texture) instead of the vanilla 2D scope zoom.
	bool IsLensedScope() const;
	bool IsLensedScopeCfg() const;	// same, but ignoring the AF_LENS_3D option (zoom still follows the lens)
	float AlterZoomFOV() const;		// GS alter_scope_zoom_factor -> world FOV for the backup sight
	float AimBaseFOV() const;		// world FOV an optic aims at with NO magnification of its own (see Weapon.cpp)
	static float ZoomFactorFOV(float zoom_factor, float base_fov);	// config zoom factor -> fov at this base (see Weapon.cpp)
	bool ZoomHideUI() const;		// GS zoom_hide_ui: this optic blanks the indicators while aimed
	// Gunslinger `collimator`: the THIRD scope mode. A red-dot/collimator has its reticle on the MODEL, so
	// it must neither hide the weapon behind a 2D scope texture nor spin up the PiP lens -- and being 1x it
	// must not zoom the world either. Keeps the weapon and the HUD visible, aim FOV from scope_hud_fov_aim.
	bool IsCollimatorScope() const;
	// `collimator_tint = r,g,b` (0..255, 128 = clear glass): the coating on the attached optic's glass.
	// Read from the scope section, then its addon item, then the weapon; (128,128,128) when absent.
	Fvector CollimatorTint() const;
	// The sky mirrored in that glass: rgb = collimator_reflect (0..255 -> 0..1) times the strength for the
	// current aim (collimator_reflect_strength = hip, aim; default 1, 0.3), w = collimator_reflect_f0
	// (share reflected looking straight in, default 0.25). Zero colour when the optic has no collimator_reflect.
	Fvector4 CollimatorReflect() const;
	// ...and the mirror lit by the sky alone, not the sun: collimator_reflect_indirect = r,g,b (0..255), its
	// own colour, the same strength for the aim. Zero when the optic has no such key.
	Fvector4 CollimatorReflectIndirect() const;
	// The dome the glass mirrors by, the sky and the cube of the world alike: collimator_reflect_cube_curve = the tangent
	// of the glass's own tilt off its flat axis times this (1 = the model's, more = rounder: the world wide and small;
	// less = a close-up that pans; default 1). x = curve (hud_collim_cube).
	Fvector4 CollimatorCube() const;
	float	 CollimatorReflectStrength() const;
	bool	 CollimatorReflectColor(LPCSTR key, Fvector& col) const;
	// ...and its shape: y = collimator_reflect_contrast (exponent on the sky's brightness, 1 = as is), z =
	// collimator_reflect_mask (0..1: how much the glass texture's alpha masks the mirror -- the clearer the
	// glass, the stronger; 0 = the whole glass alike), w = collimator_reflect_limit (the most indirect light
	// the mirror takes: past 3/4 of it more light adds less and less; daylight's sky alone is about 1..1.6;
	// the lamps' light on the glass's texture is held under it as well; default 2, 0 = no limit).
	Fvector4 CollimatorReflectShape() const;
	// The glass's highlight from the sun and the lights near the eye (GGX on R3, Blinn on R2), where the specular
	// map (wpn\lenses_spec's rgb) lets it shine: collimator_specular = strength, glossiness (a Blinn exponent:
	// higher = smaller and sharper; default 64), collimator_specular_mask = -1..1 (how the glass texture's
	// alpha picks the glossy parts: +1 the clear ones, -1 the opaque ones, 0 the whole glass alike),
	// collimator_specular_lamps = the lamps' share of it against the sun's, the inner lenses' glints' too (default
	// 0.5: a campfire's few lights, stacked, outshone the sun). x = 0 when the optic has no collimator_specular. It
	// fades for the aim with the glass's texture (collimator_glass_strength).
	Fvector4 CollimatorSpecular() const;
	// ...its tint: collimator_specular_color = r, g, b (0..255; default 255, 255, 255 -- the light's own colour)
	Fvector CollimatorSpecularColor() const;
	// ...and the world round the glass in it (R3): collimator_specular_world = how much of the cube's light -- the
	// sky's where the cube is not drawn -- the same lobe gathers, against the lights' (default 0 = none). It adds to
	// the sun's and the lamps' under the same strength, tint and specular map, so the map's wear shows in the shade
	// too. The highlight's own peak is about (glossiness + 8) / 8 times its light: a share that big shines the world
	// as bright as the sun's highlight would. The inner lenses' glints keep to the lights.
	float	CollimatorSpecularWorld() const;
	// An optic's inner lenses, glinting through its outer glass (R3, model_sniperlens.ps): optic_glint_1 ..
	// optic_glint_4 = curvature, glossiness, strength, r, g, b -- curvature against the outer glass's (1 = its
	// dome, 0 = flat, < 0 = hollow: the glint runs the other way as the gun sways), glossiness as
	// collimator_specular's, colour 0..255; where they show through: wpn\lenses_spec's alpha. All the lines from
	// the first section that has optic_glint_1 (the scope, its addon, the weapon, [optic_glass_reflect]). out: HUD_OPTIC_GLINTS pairs as IGame_Persistent::hud_optic_glints.
	void OpticGlints(Fvector4* out) const;
	// How much of the glass's own texture shows (its pass 0 alpha): collimator_glass_strength = hip, aim,
	// slid by the aim like the reflection; default 1, 1 = as the model has it.
	float CollimatorGlassStrength() const;
	// The reticle drawn by the glass's shader instead of a model, at infinity like a real red dot's:
	// collimator_marks = tex, tex, ... (the brightness keys step through them, each optic keeping its pick),
	// collimator_mark_size = width of the texture in degrees of the world's view, collimator_mark_color =
	// r,g,b (0..255) times collimator_mark_intensity, collimator_mark_offset = right, up in degrees (zeroing).
	int			CollimatorMarkCount() const;		// 0 = no shader reticle on this optic
	shared_str	CollimatorMarkTexture() const;		// the pick for the current brightness step, or empty
	Fvector4	CollimatorMarkColor() const;		// rgb = colour * intensity
	Fvector4	CollimatorMarkShape() const;		// x = size, y/z = offset right/up -- degrees
	// A prism sight (collimator_prism = true): 1x optics, so the glass shows the world with the sight's body
	// cut out behind the eyepiece, inside a field stop -- x = collimator_prism_fov (full angle, degrees; 0 =
	// not a prism), y = collimator_prism_fov_soft (width of its edge), z = collimator_mark_dark (how much the
	// reticle darkens the view: an etched one, 0..1, any optic), w = collimator_prism_veil (the sun shafts' haze
	// over the black of the field stop, a share of their full strength, even across it; default 0.5).
	Fvector4	CollimatorPrism() const;
	// 3D lens switched OFF, R3: a magnifying optic works like the Rakurs prism instead of the stock 2D
	// picture -- the weapon stays, the eyepiece glass cuts the hud out to the (zoomed) world, the lens
	// draws only its reticle. Cfg = this optic would; Now = and it is aimed through right now.
	bool		IsScopePrismCfg() const;
	bool		IsScopePrismNow() const;

	// collimator_mark_auto_illum = bright, dark[, seconds]: the reticle's glow follows the light around, as a
	// light sensor on the sight would -- none at `bright` and above, full at `dark` and below, eased over
	// `seconds` (default 3). The light is the frame's average brightness as the eye has adapted to it
	// (IGame_Persistent::frame_luminance, read every 5 s; r__frame_lum_log 1 logs it for tuning), or, where
	// the renderer has none, the actor's own lighting. With collimator_mark_illum_switch the keys turn it
	// between this and off. false = always lit.
	bool		CollimatorMarkAutoIllum(Fvector& range) const;
	// scope_reticle_auto_illum = bright, dark[, seconds], on an optic's scope section or its addon item: the etched
	// reticle has a tritium glow, the same light sensor as collimator_mark_auto_illum (the Kashtan's, as the
	// Rakurs's). Its lens texture holds the reticle twice side by side, unlit and lit (the ELCAN's layout), and the
	// lens mixes them by the glow (model_scope_lense_lerp, m_zoom_deviation.z); the 2D picture lays its last level
	// (lit) over its first by the glow (ApplyScopeIllumUI). The brightness keys do nothing on it. false = none.
	bool		ScopeReticleAutoIllum(Fvector& range) const;
	// ...the glow the sensor gives it now, 0..1 (CActor works it out every frame)
	float		ScopeReticleGlow() const		{ return m_scope_reticle_glow; }
	void		SetScopeReticleGlow(float g)	{ m_scope_reticle_glow = g; }
	// collimator_mark_illum_switch = true: the brightness keys turn the reticle's glow off (step 0) and on
	// (step 1) instead of stepping through marks -- the first mark only. Off wins; on leaves the glow to
	// collimator_mark_auto_illum where the optic has it.
	bool		CollimatorMarkIllumSwitch() const;
	bool		CollimatorMarksBrightFirst() const;	// its marks go from the brightest down: the keys step the other way
	bool		CollimatorMarkIllumOn() const	{ return m_scope_illum_step > 0; }
	// The reticle's brightness now, 0..~1.3 (UpdateCollimatorGlitch): an emission's electronics trouble x the
	// sight's wear. Multiplies the shader reticle's glow and the model reticle's alpha (CActor).
	float		CollimatorPower() const			{ return m_collim_power; }
	// collimator_wear = start, floor, flicker: below condition `start` the reticle dims with the weapon's
	// condition, down to `floor` of its brightness at condition 0 -- never out; below condition `flicker` it
	// flickers like a failing lamp, the worse the condition the more often and deeper. False = no such key.
	bool		CollimatorWear(Fvector& w) const;
	shared_str CollimatorParamSection(LPCSTR key) const;	// scope section / addon item / weapon holding `key`
	float GetLensFOV() const;	// 3D PiP double-render: magnified world FOV (deg) for the lens frame; 0 = disabled
	float GetWorldLensFOV() const;	// ...the same for the lens switched off (the world's share of the zoom); 0 = disabled
	void  ScopePrismPowers(float& total, float& world) const;
	float ScopeWorldPower(float total, float share, float k) const;
	float ScopeTuneFloat(LPCSTR key, float def) const;	// scope section / addon item / weapon: the optic's zoom tuning
	bool  LensTruePower() const;	// scope_lens_true_power: the 3D lens shows exactly its lens factor (see Weapon.cpp)	// the world's share of a power (prism and 2D)	// the lens-off prism mode: its power, and the world's share
	float ScopePrismDofHole() const;	// ...the circle the aim's DOF leaves sharp round its glass (share of the screen height)
	float ScopePrismLensZoom() const;	// ...and what the eyepiece adds on top of the world, eased in with the aim (1 = nothing)
	bool UseScopeAnims() const;	// Gunslinger use_scope_anims: play the "_scope" anim variants while a scope is attached
	float ZoomMouseSenseKoef() const;	// Gunslinger zoom_mouse_sense_koef: look-sensitivity multiplier while scoped
	float ScaleSenseByLensStep(float k) const;	// ...scaled by the current magnification on a variable-power optic

	// Gunslinger scope reticle / night-vision illumination (scope_brightness_plus/minus). Stepped 0..steps
	// between min/max_night_brightness (config, /3 like GS). cur_value feeds the lens shader (m_zoom_deviation.z,
	// NV scopes) and gates the illuminated-reticle bones (scope_illum_bones, day scopes like the PSO).
	void  ChangeScopeIllum(int delta);				// +/-1 step (reloads params from the current scope, plays sound)
	void  ApplyScopeIllumUI();						// GS switchable_zoom_wnd: pick the crosshair level static
	void  ResetScopeIllumToDefault();				// set the step to the scope's default_brightness_step (on attach)
	float ScopeIllumValue() const	{ return m_scope_illum_value; }
	float ScopeIllumJitter() const	{ return m_scope_illum_jitter; }
private:
	void  LoadScopeIllumParams();					// read min/max/steps/jitter from the attached scope (or weapon) section
	float m_scope_illum_value;						// current brightness 0..max
	float m_scope_illum_jitter;
	float m_scope_reticle_glow;						// a tritium reticle's glow, 0..1 (ScopeReticleAutoIllum)
	int   m_scope_illum_step;						// current (active scope's) step, clamped to steps
	int   m_scope_illum_steps;
	int   m_scope_illum_step_by_scope[16];			// PER-SCOPE saved step (index = m_cur_scope; -1 = never set -> use default_brightness_step). Each scope keeps its own brightness.
	float m_scope_illum_min, m_scope_illum_max;

	// ---- GS variable magnification (min_lens_factor / max_lens_factor / lens_factor_levels_count) ----
	// A dual/variable-power optic (ELCAN 1.8x<->10x) steps its LENS magnification with the mouse wheel
	// while aiming. Runtime only (not saved): re-derived from the scope section on attach.
	int   m_lens_step;								// current step, 0..m_lens_steps
	int   m_lens_steps;								// lens_factor_levels_count (0 = fixed scope_lens_factor)
	float m_lens_min, m_lens_max;
	int   m_lens_step_by_scope[16];					// per-scope remembered step (-1 = not set yet)
	// GS lens_speed: the step is a TARGET, the lens travels to it (position units per second, 0 = instant)
	// and ticks snd_scope_zoom_gyro every lens_gyro_sound_period while it moves (WeaponAdditionalBuffer.pas:747).
	float m_fLensSpeed;
	float m_fLensPos;								// smoothed position 0..1 (m_lens_step/m_lens_steps is the target)
	float m_fLensGyroPeriod;
	u32   m_dwLensGyroSndTm;

	// ---- GS scope electronics (the gauss's nv / detector upgrade nodes) ----
	shared_str m_sScopeNV;							// scope_nightvision -> a PPE section ([scope_nightvision_gauss])
	shared_str m_sScopeDetector;					// scope_alive_detector -> a params section ([scope_detector])
	float m_fScopeNVMinFactor;						// scope_nightvision_min_factor: PPE strength at brightness step 0
	bool  m_bScopeNVActive;
	// the 2D night picture's brightness, from the effector section while the flat scope is up:
	// pp_nv_2d_lens_tint = the gauss's lens formula instead of a plain gain, pp_nv_2d_max_gain = the gain
	// at the top brightness step (step 0 is always x1 -- the picture as the PPE alone leaves it)
	bool  m_scope_nv_2d_lens_tint;
	float m_scope_nv_2d_max_gain;
	// the suit's night vision is on too: the goggles look through the scope. The scope drops its own tint
	// and only amplifies (pp_nv_2d_chain_gain = what its tint's gain was worth), the goggles grade the rest
	bool  m_bScopeNVChain;
	float m_scope_nv_2d_chain_gain;
	// scope_alive_detector = the VANILLA binoculars vision (CBinocularsVision) hung on an optic: a frame
	// crawls onto every living creature the actor can see, with a beep. Lives only while aiming.
	CBinocularsVision* m_pScopeVision;

	// ---- GS alter zoom (alter_zoom_allowed): a SECOND aim pose toggled by a key while aiming -------
	// The ELCAN's magnifier: the eye moves to the other optic, so the aim offset (and hud fov) swap.
	bool  m_bAlterZoom;
	// GS _is_alter_zoom_last: which of the two aim poses the last aim ENDED in, so the next aim resumes
	// it (GS IsLastZoomAlter). Runtime only, like the lens step -- not in the save stream.
	bool  m_bAlterZoomLast;
	float m_fAlterZoomFactor;						// 0 = normal pose, 1 = alter pose; ramps over alter_zoom_time
public:
	// GS variable magnification: step the lens power; true if this scope actually has steps (so the
	// caller can consume the mouse wheel instead of letting it switch weapons).
	bool			ChangeLensStep		(int delta);
	void			LoadLensFactorParams();
	void			ResetLensStepToDefault();
	bool			HasLensSteps		() const { return m_lens_steps > 0; }
	// GS lens_speed: walk the magnification toward the step the player picked (per-frame, UpdateCL)
	void			UpdateLensTravel	(float dt);
	// GS scope nightvision (collimator.pas:523 UpdateWeaponZoomPpe): `scope_nightvision` names an
	// effector section whose PPE runs while aiming through the optic, at a strength set by the
	// reticle-brightness step. The gauss buys it with its `nv` node.
	shared_str		ScopeNVSectionKey	(LPCSTR key) const;
	shared_str		ScopeNVSection		() const;	// scope_nightvision: runs whenever the optic is aimed
	shared_str		ScopeNV2DSection	() const;	// scope_nightvision_2d: only while the 2D scope image is up
	float			ScopeNVFactor		() const;
	void			UpdateScopeNV		();
	void			StopScopeNV			();
	void			ClearScopeNVMask	();
	// the 2D night scope is up and owns the pp eyepiece mask: the pp pass multiplies the picture inside it
	// by ScopeNV2DGain / tints it by ScopeNV2DLensTint (CActor feeds both to hud_zoom_deviation.zw)
	bool			ScopeNV2DOn		() const	{ return m_bScopeNVMaskSet; }
	bool			ScopeNVChain		() const	{ return m_bScopeNVChain; }	// the suit's NV grades, the scope only amplifies
	bool			ScopeNV2DIsLensTint	() const	{ return m_scope_nv_2d_lens_tint; }	// the gauss: its lens lift, not the NV lens
	float			ScopeNV2DGain		() const;	// multiplier for the picture inside the eyepiece (>= 1)
	float			ScopeNV2DLensTint	() const;	// the gauss lens tint strength (m_zoom_deviation.z there), 0 = none
	bool			Scope2DPictureOn	();			// the flat scope picture is on screen this frame (render_item_ui draws it)
	void			UpdateScopePPZoom	();
	// The eye-relief crescent: drift from the swing/walk/shot, lag-filtered, into pp_scope_shadow.
	// Shared by the flat picture (read by the pp pass) and the 3D lens (read by model_scope_lense.ps).
	void			UpdateScopeShadow	(CActor* act, const Fvector& prev_dir, float dist, float strength = 1.f);
	float		Scope2DDigitalZoom	() const;	// the share the eyepiece resamples
	float		Scope2DTotalZoom	() const;
	void		Scope2DPowers		(float& total, float& world) const;	// the prism mode's scheme for the 2D picture
	float		Scope2DPeakZoom		() const;	// ...at its STRONGEST setting: what fixes the camera's share
	float		Scope2DPipMatch		() const;	// what the 3D lens ACTUALLY shows, as a share of scope_lens_factor
	float		Scope2DWorldShare	() const;	// how much of it the CAMERA renders for real (linear factor)	// what the optic magnifies altogether
	float		Scope2DCameraFOV	() const;	// ...and the world fov the camera takes for its share
	bool		Scope2DModeActive	() const;	// the eyepiece mode applies to this optic right now
	// Whether this sight's magnification may live in the EYEPIECE at all. Binoculars say no: they have
	// no body to hide a narrowed world behind and their own zoom is stepped, so the world fov is theirs
	// to move. Everything else splits camera and eyepiece as usual.
	virtual bool	Scope2DEyepieceAllowed	() const	{ return true; }
	float		Scope2DGlassRadius	() const;	// the glass, as a share of screen height
	// scope_alive_detector: the vanilla binoculars vision on an optic (the gauss's `detector` node)
	shared_str		ScopeDetectorSection() const;
	void			UpdateScopeDetector	();
	void			StopScopeDetector	();
	// GS alter zoom
	// Section the alter-pose keys (alter_zoom_allowed / alter_aim_hud_offset_* / scope_hud_fov_alter_aim /
	// alter_zoom_time) are read from: the ACTIVE scope when one is attached, else the HUD section -- a
	// weapon with a BUILT-IN optic (the P90's collimator) has no scope item, and GS keeps its alter keys
	// in huds.ltx for exactly that case.
	shared_str		AlterZoomSection	() const;
	bool			IsAlterZoomAllowed	() const;
	bool			IsAlterZoom			() const { return m_bAlterZoom; }
	void			ToggleAlterZoom		();
	// GS RefreshZoomDOF: pick the DOF that matches WHAT is being aimed through (PiP lens / iron
	// sights / plain 2D scope) and apply it. Re-run whenever that answer can change mid-aim.
	void			RefreshZoomDOF		();
	Fvector			LensDof				() const;	// hud lens_dof_*, overridden by the ATTACHED scope's section
	// eased 0..1 blend toward the alter pose (cubic ease-in-out, i.e. cubic-bezier(.42,0,.58,1)); the
	// aim offset and hud fov interpolate with it instead of snapping.
	float			AlterZoomBlend		() const;
	// GS GetZoomLensVisibilityFactor: 1 = PiP lens fully visible, 0 = off (alter pose / no lensed scope);
	// cross-fades with the alter-pose ramp. Drives the lens shader alpha and the $user$scope capture.
	float			LensVisibility		() const;
	void			UpdateAlterZoomBlend(float dt);

	//обновление видимости для косточек аддонов
			void UpdateAddonsVisibility();
			void UpdateHUDAddonsVisibility();
	//инициализация свойств присоединенных аддонов
	virtual void InitAddons();

	// ---- Gunslinger world-model bone visibility (xr_BoneUtils.pas) -------------------------------
	// GS's SetWeaponModelBoneStatus applies EVERY bone change to the world model unconditionally, and
	// to the hud model only while the weapon is the actor's active item -- so the same show_bones/
	// hide_bones lists drive both. Silent on a missing bone: the world .ogf need not carry every bone
	// the hud model has. gwr_UpdateWorldBones re-applies the static + per-upgrade lists to the world
	// visual, so a holstered/dropped/NPC weapon still shows its upgrade meshes.
	static	void gwr_SetWorldBone		(IKinematics* K, LPCSTR bone, BOOL show);
			void gwr_SetWorldBonesCSV	(IKinematics* K, LPCSTR csv,  BOOL show);
	// force=true for the event-driven calls (spawn / addon / upgrade change), which must always re-apply.
	// force=false is the per-frame call: it early-outs unless the attachment state actually changed, so
	// runtime toggles (scope on/off, laser, flashlight, bayonet) reach the world model without re-reading
	// the whole config every frame for every weapon in the level.
			void gwr_UpdateWorldBones	(IKinematics* K, bool force = true);
	// Re-apply the world model an installed upgrade asks for (`visual` in the upgrade's effect
	// section). install_upgrade_impl does it when the upgrade is bought; this is for every respawn
	// after that, where the object's own spawn sets the stock visual back -- see net_Spawn.
			void gwr_ApplyUpgradeVisual	();
			// parse a comma-separated bone list without touching any model (so callers can tell which bones
			// an upgrade explicitly named and undo the recursive show_bones collateral)
	static	void gwr_CollectBoneNames	(LPCSTR csv, xr_vector<shared_str>& out);
	// ---- real cartridge cases thrown out on a shot (WeaponShellCasing.cpp) ----
public:
	// Called on a shot. true = this weapon throws real cases, so the old shell particle must not be
	// started on top of them.
			// ammo: the round whose case is thrown (NULL = the one being fired, still on top of the magazine)
			bool gwr_ShellCasingOnShot	(const Fvector& owner_vel, LPCSTR ammo = NULL);
			bool gwr_ShellParticlesWithCase	() const;	// first person: the shell particle waits for the case (a pump)
			void gwr_ShellCasingOnUnjam	(LPCSTR ammo);	// the jam-clear animation has just been started
			void gwr_ShellCasingOnReloadAnim	();	// a reload animation has just been started
			void gwr_ShellCasingArmReloadBones	();	// break-action guns: the shells the full reload throws
			void gwr_ShellCasingArmReloadDrop	(bool gl = false);	// a full reload: the old magazine falls
			void gwr_ShellCasingCancel	();				// the shot jammed: its case stays in the port
			void gwr_ShellCasingUpdate	(bool force = false);
			bool gwr_ShellCasingHidesBone	(IKinematics* K, u16 bone) const;	// K: the hud model the bone is of
	// the ammo-bones pass, re-run when a case is about to pick the hud shell it follows (CWeaponMagazined)
	virtual	void gwr_ShellCasingRefreshBones	() {}
			void gwr_ShellCasingKeepHidden	();	// after the ammo-bones pass: it would show the animated shell again
			// idx: 0 = the cartridge case, 1 = the extra thing a belt-fed gun throws (the link)
			// hud_bone: the animated shell to follow (idx 0), as gwr_ShellCasingSettle picked it
			void gwr_ShellCasingArm		(u32 idx, const shared_str& sect, const Fvector& owner_vel, u16 hud_bone = BI_NONE);
			u16  gwr_ShellCasingSettle	();	// settle the previous case, re-run the ammo-bones pass; the hud shell the new one is to follow
			void gwr_ShellCasingFollow	(u32 idx, bool force);
			void gwr_ShellCasingThrow	(u32 idx, const Fvector& pos, const Fmatrix& basis, const Fvector* dir, float speed, bool hud);
	// first person: the shot being followed until the hud model's animated shell leaves the port
	struct SShellCasingTrack
	{
		bool		active;
		u8			stage;			// 0 = no sample of the bone yet, 1 = last sample was parked far away, 2 = was at the gun
		u16			bone;			// hud model bone of the animated shell (kept after the throw: it is the hidden one)
		u32			frame;
		u32			deadline;		// Device.dwTimeGlobal to stop waiting at
		u32			reshow_time;	// !=0: the hud shell is hidden...
		u32			motion;			// ...until the hud animation that started at this time is replaced
		u32			shot_time;
		float		speed_scale;	// of the throw: a case racked out by hand leaves slower than a fired one
		bool		by_hand;		// ...and this is one (clearing a jam, the open of a shotgun's reload)
		bool		ammo_bone;		// ...a reload's spent shell: any direction counts, and its visibility is the ammo-bones pass's
		bool		drop;			// ...a magazine let fall in a full reload: shown again when the bone comes back
		bool		gl;				// ...or the launcher's spent case in its reload (gl_drop_* keys, not reload_drop_*)
		float		far_max;		// (how far from its rest the dropped bone has got so far)
		Fvector		vA;				// the last step (parent-bone space), its speed, and the bone's model transform
		float		sA;				// a frame ago: a dropped magazine leaves with these
		Fmatrix		mA;
		Fvector		wA;				// ...and how fast it was turning then (model space; a dropped magazine keeps it)
		u32			pose_time;	// game time of the last sampled HUD animation pose
		u32			launch_time;	// the time that pose was the bone's (a dropped magazine's spawn catches up from it)
		u32			hold_mark;		// CShellCasing::Spawned() at the throw: the bone stays on until that changes
		u32			hold_until;		// ...or until then; 0 = not held
		Fvector		p0, pA;			// parent-bone space: p0 where the shell rests (the chamber), pA a frame ago
		Fvector		owner_vel;		// of whoever holds the gun, added to the throw
		shared_str	section;		// the case to spawn
		u32			world_due;		// third person: throw at this Device.dwTimeGlobal (shell_casing_world_delay); 0 = none
	};
	SShellCasingTrack	m_shell_track[2];
	void		gwr_ShellCasingThrowWorld	(u32 idx);	// third person: the case out of the world model's port

	// Break-action guns: a reload soon after a shot lets the smoke out of the opened barrels -- a particle
	// that rides a bone of the hud model (reload_smoke_* keys, see WeaponShellCasing.cpp).
			void gwr_ReloadSmokeStart	();		// a reload animation has just been started
			void gwr_ReloadSmokeUpdate	();		// every frame: keeps it on its bone
			void gwr_ReloadSmokeStop	();
	u32					m_reload_smoke_until;	// Device.dwTimeGlobal: a reload smokes until then (0 = no shot to smoke)
	CParticlesObject*	m_reload_smoke;
	u16					m_reload_smoke_bone;
	u32					m_reload_smoke_motion;	// MotionStartTm() of the reload it plays with
	Fvector				m_reload_smoke_pos;		// a frame ago: its velocity, for the smoke to drift with the barrels

	u32			 m_gwr_world_bones_sig;	// last applied attachment-state signature (u32(-1) = never)

	// ---- laser designator (Gunslinger LAM port) --------------------------------------------------
	// laser_params_section on the weapon -> a [<section>] with laserdot_attach_bone, laserdot_particle_0,
	// laserdot_attach_offset_*. Installed via an upgrade (laser_installed=true in its property section);
	// each frame the dot is ray-cast from the laser bone and a particle placed at the hit point.
public:
			bool			IsLaserInstalled	() const { return m_bLaserInstalled; }
			bool			IsLaserEnabled		() const { return m_bLaserEnabled; }
			void			SetLaserEnabled		(bool e) { m_bLaserEnabled = e; }
			void			ScheduleLaserToggle	(bool e, u32 delay_ms);	// GS anm_laser_on/off: the beam flips mid-gesture (lock_time_start)
			void			UpdateLaserDot		();		// per RENDER frame (from CActor::UpdateCL, after the HUD transform is fresh)
			void			PlaceLaserDot		(const Fvector& dot, int idx);	// create/move the dot particle
			void			UpdateCollimatorGlitch();			// the reticle's brightness: the emission glitch and the wear (per render frame)
protected:
			// the collimator reticle's state (UpdateCollimatorGlitch)
			float			m_collim_power;			// the brightness it ends at, 1 = as configured
			bool			m_collim_emis_on;		// lit or out in the emission's flicker, held for a moment
			float			m_collim_emis_hold;		// ...for this long yet, seconds
			float			m_collim_flk_base;		// the failing lamp's level it settles at between its jumps
			int				m_collim_flk_kind;		// the jump in progress: 0 none, 1 a dip, 2 a flare
			float			m_collim_flk_t;			// how far into it, seconds
			float			m_collim_flk_len;		// how long it lasts
			float			m_collim_flk_amp;		// how deep / high it goes
			float			m_collim_flk_next;		// seconds to the next jump
			float			m_collim_flk_noise;		// the stutter on a dip, held a few ms
			float			m_collim_flk_noise_t;
			float			CollimatorWearFlicker	(float dt, float severity);
			void			LoadLaserParams		();		// from cNameSect() at Load
			void			StopLaserDot		();
			float			TraceLaserAsView	(const Fvector& pos, const Fvector& dir, float range, CObject* ignore);	// GS TraceAsView: ray passes vision-transparent statics (alpha)
			bool			m_bLaserInstalled;
			bool			m_bLaserEnabled;
			bool			m_bBayonetInstalled;		// GS bayonet upgrade -> quick-kick stabs with the weapon's own anm_kick (ak74_bayonet)
			// Whether an attached silencer / GL takes the blade away. Per weapon, because it is a
			// question of geometry, not a rule: on the AK the bayonet and the GP-25 share the barrel,
			// but the AN-94's knife sits clear of the launcher and Gunslinger keeps it mounted.
			// Config (weapon section), both default TRUE = the old hardcoded behaviour.
			bool			m_bBayonetBlockedBySilencer;
			bool			m_bBayonetBlockedByGL;
			shared_str		m_sBayonetBone;		// `bayonet_bone`, default "knife" (the AK family's blade)
	public:
			bool			IsBayonetInstalled() const	{ return m_bBayonetInstalled; }
			// A silencer or GL on the barrel removes the bayonet blade + disables its unique stab (falls
			// back to the generic knife kick). So the bayonet is "active" only when installed AND unobstructed.
			bool			IsBayonetActive() const
			{
				return m_bBayonetInstalled
					&& !(m_bBayonetBlockedBySilencer && IsSilencerAttached())
					&& !(m_bBayonetBlockedByGL       && IsGrenadeLauncherAttached());
			}
	protected:
			u32				m_dwLaserToggleAt;			// Device time to apply the pending toggle (0 = none)
			bool			m_bLaserPendingState;
			// GL-mode switch window (set by CWeaponMagazinedWGrenade::PlayAnimModeSwitch) so the laser dot can
			// fade out/in relative to the raise/lower anim like GS (laser_switch_time_to_gl/from_gl), not instantly.
			// R1/R2 only, as is disable_laserdot_when_gl_enabled: the volumetric beam uses laser_stop_bones.
			u32				m_dwGLSwitchStartTm;
			u32				m_dwGLSwitchEndTm;
			// read once at Load (LoadLaserParams) -- UpdateLaserDot / gwr_UpdateBones run every render frame
			float			m_fLaserDisablingLevel;		// [gwr_blowout] laser_disabling_level: electronics-problems level that hides the dot + beam (0 = never)
			bool			m_bLaserDotOffInGL;			// disable_laserdot_when_gl_enabled (weapon section)
			u32				m_dwLaserSwitchTimeToGL;	// laser_switch_time_to_gl, ms
			u32				m_dwLaserSwitchTimeFromGL;	// laser_switch_time_from_gl, ms
			// emission flicker (LaserSurgeOff): decided once a frame, held for a random 30..90 ms like the collimator's
			mutable bool	m_bLaserEmisOn;
			mutable float	m_fLaserEmisHold;
			mutable u32		m_dwLaserEmisFrame;
			shared_str		m_sLaserBone;				// laserdot_attach_bone
			shared_str		m_sLaserRayBones;			// laser_ray_bones (the visible beam bones, e.g. "line, line2")
			shared_str		m_sLaserStopBones;			// laser_stop_bones: bones of the gun the volumetric beam stops on when they cross it (the raised GL sight)
			xr_vector<shared_str>	m_LaserParticles;	// laserdot_particle_0..N (distance-switched dot)
			xr_vector<float>		m_LaserSwitchDist;	// laserdot_dist_1..N: switch to particle j+1 at >= [j]
			xr_vector<float>		m_LaserScaleDist;	// laserdot_dist_treshold_N (camera-pull remap segments)
			xr_vector<float>		m_LaserScaleMul;	// laserdot_dist_scale_N (per-segment multiplier)
			int				m_iLaserParticleIdx;		// currently-created particle index (-1 = none)
			Fvector			m_vLaserOffset;				// laserdot_attach_offset_*
			Fvector			m_vLaserWorldOffset;		// laserdot_world_attach_offset_*: origin in the WEAPON's own
													// space, used when the dot is placed off the world model
													// (no HUD item) instead of the hud bone -- GS WeaponUpdate.pas:200
			float			m_fLaserCosHudTreshold;		// cos(laserdot_hud_treshold): dot hidden when the laser deviates from the view by more
			BOOL			m_bLaserCorrection;			// laserdot_correction: on = GS camera-pull constant-size dot; off = real-depth dot + distance-switched particles
			float			m_fLaserHudRecalcKoef;		// hud_recalc_koef (hud section): hip-mode dir widening, m = koef/psHUD_FOV (GS CorrectDirFromWorldToHud)
			float			m_fLaserZeroDist;			// laserdot_zero_dist: >0 = boresight the hip ray so the dot hits screen center at this range (aiming); near dot still converges to the device
			float			m_fLaserHudPointKoef;		// laserdot_hud_point_koef: strength of the world->hud POSITION reprojection so the
													// real-depth dot converges onto the `line` bone on screen (0 = off, 1 = full cos ratio). Live-tunable.
			float			m_fLaserSurfacePull;		// laserdot_surface_pull: real-depth dot distance factor off the surface (GS 0.85; 1.0 = on the object)
			CParticlesObject* m_pLaserDot;
			// volumetric beam (laser_beam_section in laser_params_section) -- drawn by the renderer, next to the
			// model's own mesh beam; see WeaponLaserBeam.h
			SLaserBeamParams m_LaserBeam;
			Fvector			m_vLaserBeamOffset;			// laser_beam_attach_offset: where on the laserdot_attach_bone the beam leaves (hud)
public:
			bool			LaserBeamHidesMesh	() const { return m_LaserBeam.beam && m_LaserBeam.hide_mesh; }
			// an emission's electronics problems are past [gwr_blowout] laser_disabling_level: the dot, the beam
			// (volumetric and mesh, hud and world model) and the dot's light are all out until they drop again
			bool			LaserSurgeOff		() const;
protected:

	// ---- weapon-mounted flashlight (Gunslinger LightUtils port) ----------------------------------
	// flash_params_section on the weapon -> spot + omni + optional glow attached to the `flash` bone;
	// installed by the same upgrade as the laser (flashlight_installed=true), toggled by kWPN_FLASHLIGHT.
public:
			bool			IsFlashlightInstalled	() const { return m_bFlashInstalled; }
			bool			IsFlashlightEnabled		() const { return m_bFlashEnabled; }
			void			SetFlashlightInstalled	(bool i) { m_bFlashInstalled = i; }
			void			ScheduleFlashlightToggle(bool e, u32 delay_ms);	// GS anm_torch_on/off: light flips at lock_time_start
			void			UpdateFlashlight		();		// per RENDER frame (from CActor::UpdateCL, after the HUD transform is fresh)
protected:
			void			LoadFlashlightParams	();		// from cNameSect() at Load
			void			StopFlashlight			();
			bool			m_bFlashInstalled;
			bool			m_bFlashEnabled;
			u32				m_dwFlashToggleAt;			// Device time to apply the pending toggle (0 = none)
			bool			m_bFlashPendingState;
			shared_str		m_sFlashBone;				// torch_light_bone (attach bone on the HUD model)
			Fvector			m_vFlashOffset;				// torch_attach_offset_*
			Fvector			m_vFlashWorldOffset;		// torch_world_attach_offset_*: spot origin in the WEAPON's
													// own space for the world model (NPC-held / dropped / no HUD)
			Fvector			m_vFlashOmniWorldOffset;	// torch_omni_world_attach_offset_* (defaults to the above)
			bool			m_bFlashHudModeNow;			// which mode the lights were last created//set for
			Fcolor			m_FlashColor;				// spot colour (r2 set)
			float			m_fFlashRange;				// torch_r2_range
			float			m_fFlashCone;				// torch_spot_angle (radians)
			shared_str		m_sFlashSpotTex;			// torch_spot_texture
			Fcolor			m_FlashOmniColor;			// torch_r2_omni_color
			float			m_fFlashOmniRange;			// torch_r2_omni_range
			bool			m_bFlashGlow;				// create_glow
			shared_str		m_sFlashGlowTex;			// torch_glow_texture
			float			m_fFlashGlowRadius;			// torch_glow_radius
			ref_light		m_pFlashSpot;
			ref_light		m_pFlashOmni;
			ref_glow		m_pFlashGlowObj;
			// draw/holster fade (task): the mounted light ramps in over the show anim and out over the hide
			// anim instead of popping on/off. 0=dark, 1=full; scales the spot/omni/glow colour each frame.
			float			m_fFlashFade;
public:

	//для отоброажения иконок апгрейдов в интерфейсе
	// Inventory-icon offset of the mounted optic. GS keeps this in the SCOPE's own section, because each
	// optic sits in a different place on the weapon's icon; the weapon-level scope_x/scope_y is only the
	// fallback for the legacy single-scope path. (Used solely by CUIWeaponCellItem.)
	int	GetScopeX();
	int	GetScopeY();
	int	GetSilencerX() {return m_iSilencerX;}
	int	GetSilencerY() {return m_iSilencerY;}
	int	GetGrenadeLauncherX() {return m_iGrenadeLauncherX;}
	int	GetGrenadeLauncherY() {return m_iGrenadeLauncherY;}

	const shared_str& GetGrenadeLauncherName	()		const {return m_sGrenadeLauncherName;}
	const shared_str& GetScopeName				()		const {return m_sScopeName;}
	const shared_str& GetSilencerName			()		const {return m_sSilencerName;}

	// ---- Gunslinger multi-scope: the weapon lists compatible per-weapon scope SECTIONS via `scopes_sect`;
	// each section's `scope_name` names the addon item that selects it. GetCurrentScopeSection() returns the
	// section of the scope currently attached (its `bones`/offsets/zoom/lens), or the single scope_name /
	// weapon section as a fallback for the legacy single-scope path. ----
	shared_str		GetCurrentScopeSection		()		const;
	shared_str		GetAttachedScopeName		()		const;	// item section of the ATTACHED scope (for detach/icon), not the default scope_name
	int				ScopeIndexByItem			(LPCSTR item_sect)	const;	// index into m_scopes whose scope_name==item_sect, else -1
	bool			IsScopeItem					(LPCSTR item_sect)	const	{ return ScopeIndexByItem(item_sect) >= 0; }

	IC void	ForceUpdateAmmo						()		{ m_dwAmmoCurrentCalcFrame = 0; }

	u8		GetAddonsState						()		const		{return m_flagsAddOnState;};
	void	SetAddonsState						(u8 st)	{m_flagsAddOnState=st;}//dont use!!! for buy menu only!!!

	// ---- WHICH scope is attached, carried in the spare bits of the addon byte ----------------------
	// The addon byte uses three bits (scope 0x01, launcher 0x02, silencer 0x04) and travels everywhere
	// state has to survive: the spawn packet, the update packet, the savegame and all.spawn. m_cur_scope
	// travelled in none of them -- it was only ever written into the client blob (CWeapon::save ->
	// CSE_Abstract::client_data), and that blob is DROPPED the moment an object goes offline
	// (CSE_ALifeDynamicObject::switch_offline). So a weapon left in a stash and revisited after a level
	// change came back wearing whatever GetCurrentScopeSection's fallback picked, not the fitted scope.
	// Four of the five spare bits carry the index instead: no format change anywhere.
	// The field is index+1, so a ZERO (every old save, every all.spawn weapon) still means "unknown" and
	// keeps the legacy fallback -- only weapons whose scope we actually saw attached carry a number.
	// The silencer and the launcher need nothing of the sort -- a weapon has exactly one of each
	// (silencer_name / grenade_launcher_name), so their flag bit already says all there is to know.
	enum { eScopeIdxShift = 3, eScopeIdxMask = 0x78 };	// bits 3..6, holds 1..15 -> scopes 0..14
	IC u8	ScopeIndexFromFlags					()		const
	{
		const u8 v = u8((m_flagsAddOnState & eScopeIdxMask) >> eScopeIdxShift);
		return v ? u8(v - 1) : u8(0xFF);				// 0 = not recorded
	}
	IC void	StoreScopeIndexInFlags				(u8 idx)	// 0xFF clears the field
	{
		const u8 v = (idx < 15) ? u8(idx + 1) : u8(0);
		m_flagsAddOnState = u8((m_flagsAddOnState & ~eScopeIdxMask) | (v << eScopeIdxShift));
	}

	bool bReloadKeyPressed;
	bool bAmmotypeKeyPressed;

protected:
	//состояние подключенных аддонов
	u8 m_flagsAddOnState;

	//возможность подключения различных аддонов
	ALife::EWeaponAddonStatus	m_eScopeStatus;
	ALife::EWeaponAddonStatus	m_eSilencerStatus;
	ALife::EWeaponAddonStatus	m_eGrenadeLauncherStatus;

	//названия секций подключаемых аддонов
	shared_str		m_sScopeName;
	shared_str		m_sSilencerName;
	shared_str		m_sGrenadeLauncherName;

	// GS multi-scope: per-weapon scope sections from `scopes_sect`, and the index of the attached one
	// (0xFF = none / fall back to m_sScopeName). Persisted in save_data/load_data.
	xr_vector<shared_str>	m_scopes;
	u8						m_cur_scope;

	//смещение иконов апгрейдов в инвентаре
	int	m_iScopeX, m_iScopeY;
	int	m_iSilencerX, m_iSilencerY;
	int	m_iGrenadeLauncherX, m_iGrenadeLauncherY;

protected:

	struct SZoomParams
	{
		bool			m_bZoomEnabled;			//разрешение режима приближения
		bool			m_bHideCrosshairInZoom;
		bool			m_bZoomDofEnabled;

		bool			m_bIsZoomModeNow;		//когда режим приближения включен
		float			m_fCurrentZoomFactor;	//текущий фактор приближения
		float			m_fZoomRotateTime;		//время приближения
	
		float			m_fIronSightZoomFactor;	//коэффициент увеличения прицеливания
		float			m_fScopeZoomFactor;		//коэффициент увеличения прицела

		float			m_fZoomRotationFactor;
		
		Fvector			m_ZoomDof;
		Fvector			m_LensDof;				// GS lens_dof_*: aiming through a PiP scope (hud section)
		float			m_fZoomInDofSpeed;		// GS zoom_in_dof_speed  (default 3 -> ~0.33s)
		float			m_fZoomOutDofSpeed;		// GS zoom_out_dof_speed (default 1 -> ~1.0s)
		Fvector4		m_ReloadDof;

	} m_zoom_params;
	
	CUIWindow*				m_UIScope;
	bool					m_bScopeFadeActive;	// the optic is (or was, until the aim was released) being looked through
	bool					m_bScopeNVMaskSet;	// ...and this one published the pp eyepiece mask
	u32						m_dwScope2DReadyAt;	// when the 2D picture may come up (0 = not aiming)
	Fvector					m_scope_prev_cam_dir;	// camera aim last frame, for the scope-shadow drift
	Fvector2				m_scope_shadow_shift;	// ...and the smoothed drift itself
	// The hud tuner (hud_adj_mode) with a scope on: the weapon's own aim offset, put aside while the tuner edits
	// the scope's in its place (CWeapon::UpdateHudAdditonal)
	bool					m_hud_adj_scope_seeded;
	Fvector					m_hud_adj_saved_pos;
	Fvector					m_hud_adj_saved_rot;
	u32						m_dwScopeKickAt;		// when the last shot jolted the optic
	Fvector2				m_scope_kick_dir;		// which way it threw the eye (random per shot)
	float					m_scope_kick_zoom;		// ...and how much closer the picture jumped
	xr_vector<Frect>		m_scope_ui_base;		// the picture's rects before any jolt
	CUIWindow*				m_scope_ui_base_for;	// which window those rects belong to
	bool					m_bScope2DZoomSet;	// ...and the digital-zoom circle
	bool					m_bScope2DDofSet;	// the lens DOF is armed for a flat scope picture

public:

	// GS CanStartAimNow (WeaponAdditionalBuffer.pas:919): with the LAUNCHER RAISED, aiming is refused when
	// `prohibit_aim_for_grenade_mode` is set -- read from the ATTACHED SCOPE's section when there is one,
	// else from the hud section. That is how the Groza stops you sighting a mounted optic through a
	// raised GP-25. Opt-in per scope/weapon, so nothing else changes.
			bool			AimProhibitedByGrenadeMode	()	const;
	IC bool					IsZoomEnabled		()	const		{return m_zoom_params.m_bZoomEnabled && !AimProhibitedByGrenadeMode();}
	virtual	void			ZoomInc				(){};
	virtual	void			ZoomDec				(){};
	virtual void			OnZoomIn			();
	virtual void			OnZoomOut			();
	IC		bool			IsZoomed			()	const		{return m_zoom_params.m_bIsZoomModeNow;};
	// GS inertion: blend hip->aim params by the zoom transition factor; zoom_inertion kills sway in ADS
	virtual	float			GetInertionAimFactor() const		{ float f = GetZoomRotationFactor(); clamp(f, 0.f, 1.f); return f; }
	virtual	bool			InertionZoomedNow	() const		{ return IsZoomed(); }
	virtual const HudRecoilData*	CurrentHudRecoilData();		// hip<->aim blend by the zoom factor (LoadHudRecoil)
	virtual bool			HudRecoilFiringNow	() const		{ return !!IsWorking(); }
	virtual float			HudOpticAimFactor	() const;
	IC		bool			IsZoomKeyHeld		()	const		{return m_bZoomKeyHeld;}	// aim key physically held (CMD_START..CMD_STOP)
	virtual bool			IsHudItemZoomed		()				{return IsZoomed();}	// see CHudItem
	CUIWindow*				ZoomTexture			();	
	// 0..1 over the TAIL of the aim-in rotation: the 2D scope picture used to appear -- and its
	// magnification to arrive -- in a single frame, the instant the rotation ended. Both now ride
	// this ramp instead. Reads 0 the moment aim is released (the way out is unchanged).
			float			ScopeFadeFactor		() const;
public:
	// One-shot fire-locked HUD gesture (the headlamp / night-vision toggles). Every weapon inherits the
	// eActionAnim state, but the machinery behind it lives in the subclasses -- CWeaponMagazined has its
	// own, CWeaponKnife has a three-line version. Anything else says "not mine" and the caller falls
	// back to the generic left-hand animator.
	virtual bool	PlayHudActionAnim	(LPCSTR base)	{ return false; }
	// The 2D scope picture is on screen (and the weapon behind it hidden). The aim rotation factor
	// hits 1 before the hands have finished coming up, so this waits scope_2d_show_delay past it.
	bool			Scope2DReady		() const;
	// A shot knocks the eye off the optic and jolts the picture. Called from the fire code.
	void			OnScopeShotKick		();
	float			ScopeKickFactor		() const;	// 1 right after the shot, 0 once it has settled
	void			ApplyScopeUIMotion	();			// moves/scales the 2D picture: the shot, and the walk
		void			UpdateScopeFade		();
	// Look-sensitivity multiplier for the optic being aimed (1.0 = leave the look alone).
		float			AimSenseScale		() const;


			bool			ZoomHideCrosshair	()				{
				extern int g_dbg_zoom_hide_crosshair;	// debug console override: -1 = per-weapon config, 0 = force show, 1 = force hide (not saved)
				if (g_dbg_zoom_hide_crosshair >= 0)		return g_dbg_zoom_hide_crosshair != 0;
				return m_zoom_params.m_bHideCrosshairInZoom || ZoomTexture();
			}

	IC float				GetZoomFactor		() const		{return m_zoom_params.m_fCurrentZoomFactor;}
	IC void					SetZoomFactor		(float f) 		{m_zoom_params.m_fCurrentZoomFactor = f;}

	virtual	float			CurrentZoomFactor	();
	//показывает, что оружие находится в соостоянии поворота для приближенного прицеливания
			bool			IsRotatingToZoom	() const		{	return (m_zoom_params.m_fZoomRotationFactor<1.f);}
	// 0..1 aim-in/out rotation progress (ramps over zoom_rotate_time); used to ease the
	// iron-sight FOV in sync with the weapon rotating into aim (no instant FOV snap).
	IC		float			GetZoomRotationFactor() const		{	return m_zoom_params.m_fZoomRotationFactor;}

	virtual	u8				GetCurrentHudOffsetIdx ();

	virtual float			Weight				() const;
	virtual u32				Cost				() const;

public:
    virtual EHandDependence		HandDependence		()	const		{	return eHandDependence;}
			bool				IsSingleHanded		()	const		{	return m_bIsSingleHanded; }

public:
	// Draw this weapon on its owner's BACK instead of in his hands (see Weapon.cpp). Used for the
	// weapon that sits in a slot while something else is being held; NPCs reach the same pose through
	// CObjectHandler::weapon_bones, which swaps the bone pair under the ordinary render path.
	// mirrored = seat it on the OTHER side of the back, for the second weapon slot.
	bool					render_strapped		(bool mirrored = false);
	IC		LPCSTR			strap_bone0			() const {return m_strap_bone0;}
	IC		LPCSTR			strap_bone1			() const {return m_strap_bone1;}
	IC		void			strapped_mode		(bool value) {m_strapped_mode = value;}
	IC		bool			strapped_mode		() const {return m_strapped_mode;}

protected:
	LPCSTR					m_strap_bone0;
	LPCSTR					m_strap_bone1;
	Fmatrix					m_StrapOffset;
	bool					m_strapped_mode;
	bool					m_can_be_strapped;

	Fmatrix					m_Offset;
	// The raw `position` / `orientation` m_Offset was built from, kept so the in-game tuner can nudge
	// them and rebuild the matrix (Load only ever had them as locals). See TuneWorldOffset.
	Fvector					m_world_pos;
	Fvector					m_world_ypr;	// degrees, as written in the config
	// Actor-only override, read from the `<section>_actor` section (configs\weapons\actor_wpn_pos.ltx).
	// The player animates on the xrMPE pack and the NPCs do not, so the hand seat differs; the base
	// position/orientation stay vanilla and keep serving everybody else.
	Fmatrix					m_OffsetActor;
	Fvector					m_world_pos_actor;
	Fvector					m_world_ypr_actor;
	bool					m_bHasActorOffset;
public:
	// Third-person tuner: shift the world model's seat in the owner's hands and log the two config
	// lines. dpos is in metres, dypr in degrees; either may be zero.
	void					TuneWorldOffset		(const Fvector& dpos, const Fvector& dypr);
protected:
	// 0-используется без участия рук, 1-одна рука, 2-две руки
	EHandDependence			eHandDependence;
	shared_str				m_actor_hand_bone;	// optional: seat the world model on this one bone (third person)
	float					m_actor_hand_scale;	// ...and an optional uniform scale for it (1 = as authored)
	bool					m_bIsSingleHanded;

public:
	//загружаемые параметры
	Fvector					vLoadedFirePoint;
	Fvector					vLoadedFirePoint2;
	// how far the muzzle effects start past the fire point (see get_MuzzleFxPoint): added to the world
	// fire_point / to the hud fire_point in its fire_bone's space. Two values, because the hud models are
	// not to the world models' scale. Set by CWeaponMagazined::UpdateMuzzleFx.
	Fvector					m_vMuzzleFxOffset;
	Fvector					m_vMuzzleFxOffsetHud;

private:
	firedeps				m_current_firedeps;

protected:
	virtual void			UpdateFireDependencies_internal	();
	virtual void			UpdatePosition			(const Fmatrix& transform);	//.
	virtual void			UpdateXForm				();
	virtual void			UpdateHudAdditonal		(Fmatrix&);
	virtual float			GetHudFov				();	// eases hud_fov -> hud_fov_aim while aiming
	IC		void			UpdateFireDependencies	()			{ if (dwFP_Frame==Device.dwFrame) return; UpdateFireDependencies_internal(); };

	virtual void			LoadFireParams		(LPCSTR section);
public:	
	IC		const Fvector&	get_LastFP				()			{ UpdateFireDependencies(); return m_current_firedeps.vLastFP;	}
	IC		const Fvector&	get_LastFP2				()			{ UpdateFireDependencies(); return m_current_firedeps.vLastFP2;	}
	IC		const Fvector&	get_LastFD				()			{ UpdateFireDependencies(); return m_current_firedeps.vLastFD;	}
	IC		const Fvector&	get_LastSP				()			{ UpdateFireDependencies(); return m_current_firedeps.vLastSP;	}

	virtual const Fvector&	get_CurrentFirePoint	()			{ return get_LastFP();				}
	virtual const Fvector&	get_CurrentFirePoint2	()			{ return get_LastFP2();				}
	virtual const Fvector&	get_MuzzleFxPoint		()			{ UpdateFireDependencies(); return m_current_firedeps.vLastFXP;	}
	virtual const Fmatrix&	get_ParticlesXFORM		()			{ UpdateFireDependencies(); return m_current_firedeps.m_FireParticlesXForm;	}
	virtual void			ForceUpdateFireParticles();
	virtual void			debug_draw_firedeps		();

protected:
	virtual void			SetDefaults				();
	
	virtual bool			MovingAnimAllowedNow	();
	virtual void			OnStateSwitch			(u32 S);
	virtual void			OnAnimationEnd			(u32 state);

	//трассирование полета пули
	virtual	void			FireTrace			(const Fvector& P, const Fvector& D);
	virtual float			GetWeaponDeterioration	();

	// GS OnShoot_CanShootNow (WeaponAdditionalBuffer.pas:1006): while a controller has the actor in a
	// suicide scene the trigger is dead for HIM -- `result := IsSuicideInreversible()`, i.e. the only
	// shot that gets through is the scene's own, which marks itself irreversible before firing.
public:
			bool			SuicideHoldsPose	() const;	// the scene owns the pose: no idle over it
protected:
	virtual void			FireStart			() { if (SuicideBlocksFire()) return; CShootingObject::FireStart(); }
			bool			SuicideBlocksFire	() const;
			bool			SuicideBlocksAim	() const;	// + the psi-attack windup (GS CanAimNow)

	virtual void			FireEnd				();

	virtual void			Reload				();
			void			StopShooting		();
    

	// обработка визуализации выстрела
	virtual void			OnShot				(){};
	virtual void			AddShotEffector		();
	virtual void			RemoveShotEffector	();
	virtual	void			ClearShotEffector	();
	virtual	void			StopShotEffector	();

public:
	float					GetFireDispersion	(bool with_cartridge)			;
	float					GetFireDispersion	(float cartridge_k)				;
	// dispersion of the weapon ITSELF, without the shooter's accuracy term -- vanilla SoC's
	// GetBaseDispersion, used by the AN-94 hyperburst for the rounds it fires "into one hole"
	float					GetBaseDispersion	(float cartridge_k)				;
	// while true, FireTrace uses GetBaseDispersion instead of the shooter's accumulated
	// dispersion (see CWeaponMagazined's base_dispersioned_bullets_* block)
	virtual bool			UseBaseFireDispersion() const						{ return false; }
	virtual	int				ShotsFired			() { return 0; }
	virtual	int				GetCurrentFireMode	() { return 1; }

	// GS `detector_disp_factor` (DetectorUtils.pas ReadDispersionMultiplier): shooting one-handed
	// with a detector in the other hand widens the weapon's own cone by this much. 1 = no effect,
	// which is what every section without the key gets.
	float					DetectorDispersionFactor		() const;

	//параметы оружия в зависимоти от его состояния исправности
	float					GetConditionDispersionFactor	() const;
	float					GetConditionMisfireProbability	() const;
	virtual	float			GetConditionToShow				() const;

public:
	CameraRecoil			cam_recoil;			// simple mode (walk, run)
	CameraRecoil			zoom_cam_recoil;	// using zoom =(ironsight or scope)

protected:
	// the weapon's own recoil on the hud (HudRecoilData.h), hip and aim, and this frame's blend
	HudRecoilData			m_hud_recoil;
	HudRecoilData			m_hud_recoil_aim;
	HudRecoilData			m_hud_recoil_blend;
	void					LoadHudRecoil		(LPCSTR section);

protected:
	//фактор увеличения дисперсии при максимальной изношености
	//(на сколько процентов увеличится дисперсия)
	float					fireDispersionConditionFactor;
	float					m_fDetectorDispFactor;		// GS detector_disp_factor (1 = key absent)
	//вероятность осечки при максимальной изношености
	float					misfireProbability;
	float					misfireConditionK;
	// Gunslinger misfire model: linear jam probability between two condition points. Above misfireStartCondition
	// -> no jams; at start -> misfireStartProb; at (and below) misfireEndCondition -> misfireEndProb. Active only
	// when misfireStartCondition > 0 (config has misfire_start_condition); otherwise the legacy K-model is used.
	float					misfireStartCondition;
	float					misfireEndCondition;
	float					misfireStartProb;
	float					misfireEndProb;
	// GS misfire_after_problems_level: jam while the emission's electronics interference is at or above
	// this level. 0 / key absent = the weapon is immune (GS defaults it to 10 for everything, we don't --
	// see CheckForMisfire). Upgradeable: the gauss's magnetic shield adds +10.
	float					m_fMisfireProblemsLevel;
	//увеличение изношености при выстреле
	float					conditionDecreasePerShot;
	float					conditionDecreasePerShotQueue;	// GS condition_queue_shot_dec: wear per shot while firing an auto/burst queue (0 = same as single)
	
	struct SPDM
	{
		float					m_fPDM_disp_base			;
		float					m_fPDM_disp_vel_factor		;
		float					m_fPDM_disp_accel_factor	;
		float					m_fPDM_disp_crouch			;
		float					m_fPDM_disp_crouch_no_acc	;
	};
	SPDM					m_pdm;
	
	float					m_crosshair_inertion;
	first_bullet_controller	m_first_bullet_controller;
protected:
	//для отдачи оружия
	Fvector					m_vRecoilDeltaAngle;

	//для сталкеров, чтоб они знали эффективные границы использования 
	//оружия
	float					m_fMinRadius;
	float					m_fMaxRadius;

protected:	
	//для второго ствола
			void			StartFlameParticles2();
			void			StopFlameParticles2	();
			void			UpdateFlameParticles2();
protected:
	shared_str				m_sFlameParticles2;
	//объект партиклов для стрельбы из 2-го ствола
	CParticlesObject*		m_pFlameParticles2;

public:
	IC int					GetAmmoElapsed		()	const		{	return /*int(m_magazine.size())*/iAmmoElapsed;}
	int						GetAmmoMagSize		()	const;	// capacity for the LOADED ammo type (ammo_mag_size_for_type_N)
	int						GetMagSizeForType	(u32 type) const;	// GS GetMagCapacity: ammo_mag_size, or that type's own count
	int						GetSuitableAmmoTotal		(bool use_item_to_spawn = false)  const;
	int						GetCurrentTypeAmmoTotal		()  const;
	int						GetAmmoCountByType			(u32 type) const;	// rounds of a SPECIFIC ammo-type index available in the inventory (belt+ruck), excluding the magazine

	void					SetAmmoElapsed		(int ammo_count);

	virtual void			OnMagazineEmpty		();
			void			SpawnAmmo			(u32 boxCurr = 0xffffffff, 
													LPCSTR ammoSect = NULL, 
													u32 ParentID = 0xffffffff);
	virtual bool			SwitchAmmoType		(u32 flags);

	virtual	float			Get_PDM_Base		()	const	{ return m_pdm.m_fPDM_disp_base			; };
	virtual	float			Get_PDM_Vel_F		()	const	{ return m_pdm.m_fPDM_disp_vel_factor		; };
	virtual	float			Get_PDM_Accel_F		()	const	{ return m_pdm.m_fPDM_disp_accel_factor	; };
	virtual	float			Get_PDM_Crouch		()	const	{ return m_pdm.m_fPDM_disp_crouch			; };
	virtual	float			Get_PDM_Crouch_NA	()	const	{ return m_pdm.m_fPDM_disp_crouch_no_acc	; };
	virtual	float			GetCrosshairInertion()	const	{ return m_crosshair_inertion; };
			float			GetFirstBulletDisp	()	const	{ return m_first_bullet_controller.get_fire_dispertion(); };
protected:
	int						iAmmoElapsed;		// ammo in magazine, currently
	int						iMagazineSize;		// size (in bullets) of magazine

	//для подсчета в GetSuitableAmmoTotal
	mutable shared_str		m_cachedAmmoSection; // empty for the all-types reserve count
	mutable int				iAmmoCurrent;
	mutable u32				m_dwAmmoCurrentCalcFrame;	//кадр на котором просчитали кол-во патронов
	bool					m_bAmmoWasSpawned;

	virtual bool			IsNecessaryItem	    (const shared_str& item_sect);

public:
	xr_vector<shared_str>	m_ammoTypes;

	CWeaponAmmo*			m_pAmmo;
	u32						m_ammoType;
	shared_str				m_ammoName;
	BOOL					m_bHasTracers;
	u8						m_u8TracerColorID;
	u32						m_set_next_ammoType_on_reload;
	// Multitype ammo support
	xr_vector<CCartridge>	m_magazine;
	CCartridge				m_DefaultCartridge;
	float					m_fCurrentCartirdgeDisp;

		bool				unlimited_ammo				();
	IC	bool				can_be_strapped				() const {return m_can_be_strapped;};

	LPCSTR					GetCurrentAmmo_ShortName	();

protected:
	u32						m_ef_main_weapon_type;
	u32						m_ef_weapon_type;

public:
	virtual u32				ef_main_weapon_type	() const;
	virtual u32				ef_weapon_type		() const;

protected:
	// This is because when scope is attached we can't ask scope for these params
	// therefore we should hold them by ourself :-((
	float					m_addon_holder_range_modifier;
	float					m_addon_holder_fov_modifier;

public:
	virtual	void			modify_holder_params		(float &range, float &fov) const;
	virtual bool			use_crosshair				()	const {return true;}
			bool			show_crosshair				();
			bool			show_indicators				();
	virtual BOOL			ParentMayHaveAimBullet		();
	virtual BOOL			ParentIsActor				();
	
private:
	virtual	bool			install_upgrade_ammo_class	( LPCSTR section, bool test );
			bool			install_upgrade_disp		( LPCSTR section, bool test );
			bool			install_upgrade_hit			( LPCSTR section, bool test );
			bool			install_upgrade_addon		( LPCSTR section, bool test );
protected:
	virtual bool			install_upgrade_impl		( LPCSTR section, bool test );

private:
	float					m_hit_probability[egdCount];

public:
	const float				&hit_probability			() const;
	
	virtual void				DumpActiveParams			(shared_str const & section_name, CInifile & dst_ini) const;
	virtual shared_str const	GetAnticheatSectionName		() const { return cNameSect(); };
};
