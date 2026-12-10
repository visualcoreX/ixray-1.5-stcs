#include "stdafx.h"
#include "weaponmagazinedwgrenade.h"
#include "HUDManager.h"
#include "entity.h"
#include "ParticlesObject.h"
#include "GrenadeLauncher.h"
#include "xrserver_objects_alife_items.h"
#include "ExplosiveRocket.h"
#include "Actor.h"
#include "xr_level_controller.h"
#include "object_broker.h"		// READ_IF_EXISTS
#include "level.h"
#include "object_broker.h"
#include "game_base_space.h"
#include "MathUtils.h"
#include "player_hud.h"
#include "Actor_Flags.h"

#ifdef DEBUG
#	include "phdebug.h"
#endif

CWeaponMagazinedWGrenade::CWeaponMagazinedWGrenade(ESoundTypes eSoundType) : CWeaponMagazined(eSoundType)
{
	m_ammoType2 = 0;
	iAmmoElapsed2 = 0;
	m_bGrenadeMode = false;
	m_fGLZoomFactor = 50.0f;
}

CWeaponMagazinedWGrenade::~CWeaponMagazinedWGrenade()
{
}

// gwr: fold the loaded-grenade state into the base's change detection so the GL bone updates when the
// grenade is loaded/fired or its type changes. Packed: count(0/1) | ammoType<<1 | attached<<8.
int CWeaponMagazinedWGrenade::gwr_GLBonesState()
{
	int attached = IsGrenadeLauncherAttached() ? 1 : 0;
	return iAmmoElapsed2 | (int(m_ammoType2) << 1) | (attached << 8);
}

// Show the bone for the grenade currently in the launcher (like GS's ProcessAmmoGL): pick the param
// section by GL ammo type, hide all_bones, show configuration_<grenades loaded>.
void CWeaponMagazinedWGrenade::gwr_UpdateBonesGL()
{
	if (!GetHUDmode() || !HudItemData())		return;
	if (!IsGrenadeLauncherAttached())			return;

	// The loaded grenade's count/type live in the ACTIVE ammo slot while in grenade mode and in the
	// stored "2" slot while in bullet mode -- PerformSwitchGL swaps m_ammoType<->m_ammoType2 and the
	// magazines on every mode toggle. Reading the "2" fields unconditionally meant that in grenade mode
	// (where GL reloads actually happen) we read the *bullet* count/type, so the grenade bone never
	// showed during a GL reload. Pick the grenade slot by the current mode.
	const shared_str& sect = HudSection();
	u32 gren_count = m_bGrenadeMode ? (u32)iAmmoElapsed : (u32)iAmmoElapsed2;
	u32 gren_type  = m_bGrenadeMode ? m_ammoType        : m_ammoType2;

	// What to DISPLAY, with reload phasing. The grenade is only actually loaded at OnAnimationEnd, and on a
	// grenade-type change m_ammoType is still the OLD type until then -- so during the reload we must drive
	// the shown bone from the type being LOADED (m_set_next_ammoType_on_reload), not the stale current one,
	// or the launcher shows one grenade while you chamber another. The bone seats at gl_reload_insert_mark
	// (fraction of the reload anim, default 0.5), like the per-barrel ammo insert mark.
	int shown     = (int)gren_count;
	u32 show_type = gren_type;
	if (m_bGrenadeMode && GetState() == eReload)
	{
		u32 s = m_dwMotionStartTm, e = m_dwMotionEndTm, now = Device.dwTimeGlobal;
		float progress = (e > s) ? float(now - s) / float(e - s) : 1.0f;
		clamp(progress, 0.0f, 1.0f);
		float mark = READ_IF_EXISTS(pSettings, r_float, sect, "gl_reload_insert_mark", 0.5f);

		bool have_next  = (m_set_next_ammoType_on_reload != u32(-1));
		u32  next_type  = have_next ? m_set_next_ammoType_on_reload : gren_type;
		bool ammochange = have_next && (next_type != gren_type) && (gren_count > 0);

		// When the animation has a GS lock_time_start (the grenade-change one does), the round really goes
		// in at that instant -- show the bone exactly THEN, so the visual and the load can't drift apart.
		// Without one (the plain GL reload, which GS also leaves unlocked and loads at the animation's
		// end) fall back to the configured fraction, which is what gl_reload_insert_mark was tuned for.
		// ...but only a HAND-TIMED insert may override the mark. Since the generic fallback landed
		// ([gunslinger_base] default_reload_insert, 0.55 of the animation) EVERY reload arms a timer,
		// including the plain GL one that has no lock_time_start_ of its own -- and the grenade bone,
		// tuned by gl_reload_insert_mark to 0.2, started appearing past the middle of the animation.
		bool seated     = m_bReloadInsertDone ? true
						: ((m_dwReloadInsertTm && m_bReloadInsertHandTimed)
											  ? (Device.dwTimeGlobal >= m_dwReloadInsertTm)
											  : (progress >= mark));

		if (ammochange)
		{
			// swap: the OLD grenade stays until the hand pulls it (mark), then the NEW one seats
			shown     = 1;
			show_type = seated ? next_type : gren_type;
		}
		else
		{
			// fresh load into an empty launcher: the grenade appears at the mark, of the loaded type
			shown     = seated ? 1 : 0;
			show_type = next_type;
		}
	}

	string128 key;  xr_sprintf(key, "gl_ammo_params_section_%d", show_type);
	LPCSTR bsect = NULL;
	if (pSettings->line_exist(sect, key))				bsect = pSettings->r_string(sect, key);
	else if (pSettings->line_exist(sect, "gl_ammo_params_section"))	bsect = pSettings->r_string(sect, "gl_ammo_params_section");

	if (!bsect)									return;

	if (pSettings->line_exist(bsect, "all_bones"))	gwr_SetBones(pSettings->r_string(bsect, "all_bones"), FALSE);
	xr_sprintf(key, "configuration_%d", shown);
	if (pSettings->line_exist(bsect, key))			gwr_SetBones(pSettings->r_string(bsect, key), TRUE);
}

// The launcher changes how the actor holds the rifle, so xrMPE gives it two extra torso sets. THREE
// states, not two -- BOTH `_gloff` and `_glon` sets are the rifle WITH the launcher bolted on, and
// the off/on in their names is the same fire-mode distinction the weapon's own world motions draw
// (`idle_gl_off` vs `idle_gl_on`), not whether the launcher is there. With nothing attached the
// plain set is the right one; picking `_gl_off` there put a launcher in the actor's hands that the
// weapon did not have. Either key may be absent, in which case we fall through to the weapon's plain
// actor_anim_group (and, if that is empty too, to the numbered animation_slot).
const shared_str& CWeaponMagazinedWGrenade::ActorAnimGroup() const
{
	if (IsGrenadeLauncherAttached())
	{
		const shared_str& gl = m_bGrenadeMode ? m_actor_anim_group_gl_on : m_actor_anim_group_gl_off;
		if (gl.size())	return gl;
	}
	return inherited::ActorAnimGroup();
}

void CWeaponMagazinedWGrenade::Load	(LPCSTR section)
{
	inherited::Load			(section);
	CRocketLauncher::Load	(section);

	// xrMPE ships the actor's third-person set in two flavours for a launcher rifle -- the launcher
	// changes how the weapon is held, so `norm_torso_ar_gloff_*` and `norm_torso_ar_glon_*`. Both are
	// optional; whichever is missing falls back to the plain actor_anim_group read by CHudItem.
	m_actor_anim_group_gl_off = READ_IF_EXISTS(pSettings, r_string, section, "actor_anim_group_gl_off", "");
	m_actor_anim_group_gl_on  = READ_IF_EXISTS(pSettings, r_string, section, "actor_anim_group_gl_on",  "");


	//// Sounds
	m_sounds.LoadSound(section,"snd_shoot_grenade"	, "sndShotG"		, false, m_eSoundShot);
	// the launcher's shot as its own shooter hears it, same deal as the rifle's (see CHudItem::PlaySound)
	if (pSettings->line_exist(section, "snd_shoot_grenade_1p"))
		m_sounds.LoadSound(section,"snd_shoot_grenade_1p", "sndShotG1P"	, false, m_eSoundShot);
	m_sounds.LoadSound(section,"snd_reload_grenade"	, "sndReloadG"	, true, m_eSoundReload);
	// dedicated grenade-type-change sound (GS snd_change_grenade); falls back to sndReloadG if absent
	if (pSettings->line_exist(section, "snd_change_grenade"))
		m_sounds.LoadSound(section,"snd_change_grenade", "sndChangeGrenade", true, m_eSoundReload);
	m_sounds.LoadSound(section,"snd_switch"			, "sndSwitch"		, true, m_eSoundReload);
	// raising the launcher has its own sound in GS (gl_activate vs gl_deactivate); optional, the
	// weapons that do not define it keep playing snd_switch both ways
	if (pSettings->line_exist(section, "snd_switch_g"))
		m_sounds.LoadSound(section,"snd_switch_g"	, "sndSwitchG"		, true, m_eSoundReload);

	// GS per-anim switch sounds (assault/oc14 huds.ltx `snd_anm_switch*`): raising/lowering the launcher
	// sounds different with an optic mounted, so the sound is keyed to the ANIMATION that plays rather
	// than to the direction. Key = "snd_" + the alias, i.e. exactly GS's own `snd_anm_<x>` spelling, and
	// they live in the HUD section like the aliases themselves. Same contract as the shotgun's
	// per-phase reload sounds; switch2_SwitchMode falls back to sndSwitch/sndSwitchG when absent.
	{
		static const char* s_base[] = { "anm_switch", "anm_switch_w_gl", "anm_switch_empty_w_gl",
			"anm_switch_jammed_w_gl", "anm_switch_g", "anm_switch_empty_g", "anm_switch_jammed_g" };
		const shared_str& hs = HudSection();
		if (hs.size() && pSettings->section_exist(hs))
			for (auto b : s_base)
				for (int ns = 0; ns < 2; ++ns)
				{
					string_path key;
					strconcat(sizeof(key), key, "snd_", b, ns ? "_noscope" : "");
					if (!pSettings->line_exist(hs, key))	continue;
					// CWeaponMagazined::LoadSounds (run from inherited::Load above) already loads
					// EVERY snd_anm_* key of this hud section through LoadAnmSounds, keyed by the same
					// name -- loading it again asserts (NULL==FindSoundItem). The only thing this loop
					// still adds is the exclusive flag, so set it on the existing item instead.
					// (Trigger: the groza, the one weapon whose hud defines snd_anm_switch*.)
					if (HUD_SOUND_ITEM* si = m_sounds.FindSoundItem(key, false))
						si->m_b_exclusive = true;
					else
						m_sounds.LoadSound(*hs, key, key, true, m_eSoundReload);
				}
	}
	

	m_sFlameParticles2 = pSettings->r_string(section, "grenade_flame_particles");

	
	if(m_eGrenadeLauncherStatus == ALife::eAddonPermanent)
	{
		CRocketLauncher::m_fLaunchSpeed = pSettings->r_float(section, "grenade_vel");
	}

	// load ammo classes SECOND (grenade_class)
	m_ammoTypes2.clear	(); 
	LPCSTR				S = pSettings->r_string(section,"grenade_class");
	if (S && S[0]) 
	{
		string128		_ammoItem;
		int				count		= _GetItemCount	(S);
		for (int it=0; it<count; ++it)	
		{
			_GetItem				(S,it,_ammoItem);
			m_ammoTypes2.push_back	(_ammoItem);
		}
		m_ammoName2 = pSettings->r_string(*m_ammoTypes2[0],"inv_name_short");
	}
	else
		m_ammoName2 = 0;

	iMagazineSize2 = iMagazineSize;
}

void CWeaponMagazinedWGrenade::net_Destroy()
{
	inherited::net_Destroy();
}


BOOL CWeaponMagazinedWGrenade::net_Spawn(CSE_Abstract* DC) 
{
	CSE_ALifeItemWeapon* const weapon		= smart_cast<CSE_ALifeItemWeapon*>(DC);
	R_ASSERT								(weapon);
	if ( IsGameTypeSingle() )
	{
		inherited::net_Spawn_install_upgrades	(weapon->m_upgrades);
	}

	BOOL l_res = inherited::net_Spawn(DC);
	 
	// The base spawn has already loaded both slots when client save data exists.
	// Server grenade fields describe a launcher in the secondary slot.
	if (!IsGameTypeSingle() || weapon->client_data.empty())
	{
		m_ammoType2 = weapon->a_elapsed_grenades.grenades_type;
		if (m_ammoType2 >= m_ammoTypes2.size())
			m_ammoType2 = 0;
		if (!m_ammoTypes2.empty())
		{
			m_DefaultCartridge2.Load(*m_ammoTypes2[m_ammoType2], u8(m_ammoType2));
			m_magazine2.assign(weapon->a_elapsed_grenades.grenades_count, m_DefaultCartridge2);
		}
		iAmmoElapsed2 = int(m_magazine2.size());
	}

	const auto& grenades = m_bGrenadeMode ? m_magazine : m_magazine2;
	UpdateGrenadeVisibility(!grenades.empty());
	SetPending(FALSE);
	if (IsGrenadeLauncherAttached() && !grenades.empty() && !getRocketCount())
		CRocketLauncher::SpawnRocket(pSettings->r_string(grenades.back().m_ammoSect, "fake_grenade_name"), this);
	return l_res;
}

void CWeaponMagazinedWGrenade::switch2_Reload()
{
	VERIFY(GetState()==eReload);
	if(m_bGrenadeMode)
	{
		// Grenade-type change: a grenade is loaded and a DIFFERENT type is selected to load -> play the
		// dedicated grenade-change animation (ejects the old grenade, seats the new one) instead of the
		// plain reload, mirroring GS's anm_reload_ammochange_g (= ak74_gl_grenadechange). In grenade mode
		// m_magazine / m_ammoType are the grenade's (PerformSwitchGL swapped them in).
		bool ammochange = !m_magazine.empty()
			&& m_set_next_ammoType_on_reload != u32(-1)
			&& m_set_next_ammoType_on_reload != m_ammoType;

		LPCSTR anim = "anm_reload_g";
		if (ammochange && isHUDAnimationExist("anm_reload_ammochange_g"))
			anim = "anm_reload_ammochange_g";

		// the grenade-change gesture has its own, longer sound (GS snd_change_grenade); the plain
		// grenade load keeps sndReloadG. Fall back to sndReloadG if the change sound isn't configured.
		if (ammochange && m_sounds.FindSoundItem("sndChangeGrenade", false))
			PlaySound("sndChangeGrenade", get_LastFP2());
		else
			PlaySound("sndReloadG", get_LastFP2());

		PlayHUDMotion(anim, TRUE, this, GetState());	// blend in, like every other reload
		if (!ammochange)
			gwr_ShellCasingArmReloadDrop	(true);	// the spent case out of the tube falls for real (gl_drop_bones)
		ArmReloadLockTimes	();		// honour lock_time_start_/end_<alias> on GL reloads too
		SetPending			(TRUE);
	}
	else
	     inherited::switch2_Reload();
}

void CWeaponMagazinedWGrenade::OnShot		()
{
	if(m_bGrenadeMode)
	{
		PlayAnimShoot		();
		PlaySound			("sndShotG", get_LastFP2());
		AddShotEffector		();
		StartFlameParticles2();
	} 
	else 
		inherited::OnShot	();
}

bool CWeaponMagazinedWGrenade::SwitchMode() 
{
	if (!IsGrenadeLauncherAttached())
		return false;

	auto bUsefulStateToSwitch = (!IsPending() && !IsZoomed() && (GetState() == eIdle || GetState() == eMisfire));

	if (!bUsefulStateToSwitch)
		return false;

	// ...and out of the sprint pose first, exactly like a reload: the flip has its own animation and
	// starting it straight out of the sprint loop reads as a cut. Comes back through
	// ResumeSprintDeferred(2) once the exit lock expires.
	if (DeferForSprintExit(2))	return true;

	SwitchState(eSwitch);

	return true;
}

// Slot 2 of the sprint-exit wait is the launcher flip. The marker is dropped after the call for
// the same reason the base class does it: SwitchMode re-enters its own gate on the way in.
void CWeaponMagazinedWGrenade::ResumeSprintDeferred(u8 action)
{
	if (2 == action)
	{
		SwitchMode();
		m_bSprintExitPlayed = false;
		return;
	}
	inherited::ResumeSprintDeferred(action);
}

void CWeaponMagazinedWGrenade::switch2_SwitchMode()
{
	SetPending(TRUE);
	PerformSwitchGL();
	// Raising the launcher while already aiming: IsZoomEnabled only gates ENTERING the aim, so drop the
	// current one too when this weapon/scope forbids aiming in grenade mode (GS CanLeaveAimNow's side of
	// the same rule). PerformSwitchGL has already flipped the mode.
	if (IsZoomed() && AimProhibitedByGrenadeMode())
		OnZoomOut();
	// The animation goes FIRST so the sound can be chosen from the alias PlayHUDMotion actually
	// resolved (m_current_motion) -- that name already carries the state token, the GL suffix and the
	// _noscope token, which is how GS makes the scope and no-scope switch sound different.
	PlayAnimModeSwitch();

	string_path key;	strconcat(sizeof(key), key, "snd_", m_current_motion.c_str());
	if (m_sounds.FindSoundItem(key, false))
		PlaySound(key, get_LastFP());
	// GS also gives the two DIRECTIONS their own sounds (anm_switch_g -> gl_activate,
	// anm_switch_w_gl -> gl_deactivate). PerformSwitchGL already flipped the mode, so m_bGrenadeMode
	// now says which way we went: raising the launcher plays snd_switch_g when the weapon defines it,
	// everything else keeps the single snd_switch.
	else if (m_bGrenadeMode && m_sounds.FindSoundItem("sndSwitchG", false))
		PlaySound("sndSwitchG", get_LastFP());
	else
		PlaySound("sndSwitch", get_LastFP());
}

void CWeaponMagazinedWGrenade::PerformSwitchGL()
{
	m_bGrenadeMode		= !m_bGrenadeMode;

	iMagazineSize		= m_bGrenadeMode?1:iMagazineSize2;

	m_ammoTypes.swap	(m_ammoTypes2);

	swap				(m_ammoType,m_ammoType2);
	swap				(m_ammoName,m_ammoName2);
	
	swap				(m_DefaultCartridge, m_DefaultCartridge2);

	m_magazine.swap(m_magazine2);
	iAmmoElapsed = int(m_magazine.size());
	iAmmoElapsed2 = int(m_magazine2.size());
	m_dwAmmoCurrentCalcFrame = 0;
}

bool CWeaponMagazinedWGrenade::Action(s32 cmd, u32 flags) 
{
	if(m_bGrenadeMode && cmd==kWPN_FIRE)
	{
		if(IsPending())		
			return				false;

		if(flags&CMD_START)
		{
			// The launch skips FireStart and with it the sprint-exit gate every other shot waits on, so a
			// round left mid-transition the moment the key went down. Ask the same gate; the held-back
			// launch comes back through ResumeDeferredFire.
			if (DeferFireForSprint())
				return			true;
			FireGrenadeLauncher	();
		}
		else
			m_bFirePendingSprint = false;	// letting go cancels a held-back launch, as FireEnd does for a shot
		return					true;
	}
	if(inherited::Action(cmd, flags))
		return true;
	
	switch(cmd) 
	{
	case kWPN_FUNC: 
		{
            if (flags&CMD_START) 
				return SwitchMode();
			else
				return false;
		}
	}
	return false;
}

void CWeaponMagazinedWGrenade::FireGrenadeLauncher()
{
	if(iAmmoElapsed)
		LaunchGrenade();
	else
	{
		if (psActorFlags.test(AF_AUTORELOAD))
			Reload();
		else
			OnEmptyClick();
	}
}

void CWeaponMagazinedWGrenade::ResumeDeferredFire()
{
	if (!m_bGrenadeMode)	{ inherited::ResumeDeferredFire(); return; }
	if (IsPending())		return;		// the same test the key press makes
	FireGrenadeLauncher		();
}

#include "inventory.h"
#include "inventoryOwner.h"
void CWeaponMagazinedWGrenade::state_Fire(float dt)
{
	VERIFY(fOneShotTime>0.f);

	//����� �������� �������������
	if(m_bGrenadeMode)
	{
		/*
		fTime					-=dt;
		while (fTime<=0 && (iAmmoElapsed>0) && (IsWorking() || m_bFireSingleShot))
		{
			++m_iShotNum;
			OnShot			();
			
			// Ammo
			if(Local()) 
			{
				VERIFY				(m_magazine.size());
				m_magazine.pop_back	();
				--iAmmoElapsed;
			
				VERIFY((u32)iAmmoElapsed == m_magazine.size());
			}
		}
		UpdateSounds				();
		if(m_iShotNum == m_iQueueSize) 
			FireEnd();
		*/
	} 
	//����� �������� ���������
	else 
		inherited::state_Fire(dt);
}


void CWeaponMagazinedWGrenade::OnEvent(NET_Packet& P, u16 type) 
{
	inherited::OnEvent(P,type);
	u16 id;
	switch (type) 
	{
		case GE_OWNERSHIP_TAKE: 
			{
				P.r_u16(id);
				CRocketLauncher::AttachRocket(id, this);
			}
			break;
		case GE_OWNERSHIP_REJECT :
		case GE_LAUNCH_ROCKET : 
			{
				bool bLaunch	= (type==GE_LAUNCH_ROCKET);
				P.r_u16			(id);
				CRocketLauncher::DetachRocket(id, bLaunch);
				if(bLaunch)
				{
					PlayAnimShoot		();
					PlaySound			("sndShotG", get_LastFP2());
					AddShotEffector		();
					StartFlameParticles2();
				}
				break;
			}
	}
}

void CWeaponMagazinedWGrenade::LaunchGrenade_Correct(Fvector3* v)
{
	Fvector3 camdir = Device.vCameraDirection;

	camdir.y = 0;
	camdir.normalize();

	camdir.y = 1;
	camdir.normalize();

	*v = camdir;
}

// GS DoSuicideShot calls TryShootGLFix (WeaponEvents.pas:2118) instead of a plain FireStart when the
// victim is in grenade mode, and this is why: LaunchGrenade bails out on !getRocketCount(), and the
// rocket OBJECT is only spawned on the state transitions the suicide scene bypasses. Without it the
// trigger was pulled, nothing left the launcher, and the actor just died with no explosion.
void CWeaponMagazinedWGrenade::SuicideShoot()
{
	if (!m_bGrenadeMode)	{ inherited::SuicideShoot(); return; }

	// GS TryShootGLFix: make sure the rocket OBJECT exists, LaunchGrenade bails without one
	if (!getRocketCount() && !m_magazine.empty() &&
		pSettings->line_exist(m_magazine.back().m_ammoSect, "fake_grenade_name"))
	{
		shared_str fake_grenade_name = pSettings->r_string(m_magazine.back().m_ammoSect, "fake_grenade_name");
		CRocketLauncher::SpawnRocket(*fake_grenade_name, this);
	}

	// A launcher does NOT fire through FireStart: state_Fire is empty in grenade mode and the launch is
	// driven by Action(kWPN_FIRE) -> LaunchGrenade. Calling FireStart only walked the state machine into
	// eFire and straight back out (OnAnimationEnd's grenade-mode case), and the grenade never left the
	// tube. GS hooks its own GL fix into that same Action path for the same reason.
	m_bSuicideShot	= true;
	SetPending		(FALSE);
	SetShootLock	(0);
	if (iAmmoElapsed)
		LaunchGrenade();
}

void  CWeaponMagazinedWGrenade::LaunchGrenade()
{
	if(!getRocketCount())	return;
	R_ASSERT				(m_bGrenadeMode);
	{
		Fvector						p1, d; 
		p1.set						(get_LastFP2());
		d.set						(get_LastFD());
		CEntity*					E = smart_cast<CEntity*>(H_Parent());

		// GS skips g_fireParams for the actor's own launcher (the same patch we already carry in
		// CWeaponRPG7::switch2_Fire, WeaponEvents.pas:2211) whenever the shot must follow the WEAPON
		// instead of the crosshair. Under a controller that is the whole point: the suicide animation /
		// hud offset has the muzzle against the victim's own head, and get_LastFD is taken from the HUD
		// model's fire bone -- so leaving the camera out of it is what puts the grenade INTO him. With
		// the camera params the round flew off along the aim line and there was no explosion at all.
		const bool suicide_muzzle = Actor() && H_Parent() == Actor() && Actor()->IsSuicideInProgress() &&
									GetHUDmode() && HudItemData();
		if (E && !suicide_muzzle){
			CInventoryOwner* io		= smart_cast<CInventoryOwner*>(H_Parent());
			if(NULL == io->inventory().ActiveItem())
			{
				Log("current_state", GetState() );
				Log("next_state", GetNextState());
				Log("item_sect", cNameSect().c_str());
				Log("H_Parent", H_Parent()->cNameSect().c_str());
			}
			E->g_fireParams		(this, p1,d);
		}
		if (IsGameTypeSingle())
			p1.set						(get_LastFP2());
		
		Fmatrix							launch_matrix;
		launch_matrix.identity			();
		launch_matrix.k.set				(d);
		Fvector::generate_orthonormal_basis(launch_matrix.k,
											launch_matrix.j, 
											launch_matrix.i);

		launch_matrix.c.set				(p1);

		if(IsZoomed() && smart_cast<CActor*>(H_Parent()))
		{
			H_Parent()->setEnabled		(FALSE);
			setEnabled					(FALSE);

			collide::rq_result			RQ;
			BOOL HasPick				= Level().ObjectSpace.RayPick(p1, d, 300.0f, collide::rqtStatic, RQ, this);

			setEnabled					(TRUE);
			H_Parent()->setEnabled		(TRUE);

			if(HasPick)
			{
				Fvector					Transference;
				Transference.mul		(d, RQ.range);
				Fvector					res[2];
#ifdef		DEBUG
//.				DBG_OpenCashedDraw();
//.				DBG_DrawLine(p1, Fvector().add(p1, d), color_xrgb(255, 0, 0));
#endif
				u8 canfire0 = TransferenceAndThrowVelToThrowDir(Transference, 
																CRocketLauncher::m_fLaunchSpeed, 
																EffectiveGravity(), 
																res);
#ifdef DEBUG
//.				if (canfire0 > 0) DBG_DrawLine(p1, Fvector().add(p1, res[0]), color_xrgb(0, 255, 0));
//.				if (canfire0 > 1) DBG_DrawLine(p1, Fvector().add(p1, res[1]), color_xrgb(0, 0, 255));
//.				DBG_ClosedCashedDraw(30000);
#endif
				
				if (canfire0 != 0)
					d = res[0];
				else
					LaunchGrenade_Correct(&d);
			}
		};
		
		d.normalize						();
		d.mul							(CRocketLauncher::m_fLaunchSpeed);

		// GS LaunchGrenade_controller_Correct (WeaponEvents.pas:2091): under a controller the launch
		// VELOCITY is replaced outright with (0,-2,0) -- straight down, barely moving, so the round
		// lands at the victim's own feet and the blast does the killing. Muzzle direction is not
		// enough on its own: the grenade has to go DOWN whatever the animation left the barrel doing.
		if (suicide_muzzle)				d.set(0.f, -2.f, 0.f);
		VERIFY2							(_valid(launch_matrix),"CWeaponMagazinedWGrenade::SwitchState. Invalid launch_matrix!");
		CRocketLauncher::LaunchRocket	(launch_matrix, d, zero_vel);

		CExplosiveRocket* pGrenade		= smart_cast<CExplosiveRocket*>(getCurrentRocket());
		VERIFY							(pGrenade);
		pGrenade->SetInitiator			(H_Parent()->ID());

		
		if (Local() && OnServer())
		{
			VERIFY				(m_magazine.size());
			m_magazine.pop_back	();
			--iAmmoElapsed;
			VERIFY((u32)iAmmoElapsed == m_magazine.size());

			NET_Packet					P;
			u_EventGen					(P,GE_LAUNCH_ROCKET,ID());
			P.w_u16						(getCurrentRocket()->ID());
			u_EventSend					(P);
		};
	}
}

void CWeaponMagazinedWGrenade::FireEnd() 
{
	if(m_bGrenadeMode)
	{
		CWeapon::FireEnd();
	}else
		inherited::FireEnd();
}

void CWeaponMagazinedWGrenade::ReloadMagazine() 
{
	auto last_bMisfire = bMisfire;
	inherited::ReloadMagazine();
	
	//����������� ������������� �����������
	if(m_bGrenadeMode)
	{
		bMisfire = last_bMisfire;
		if(iAmmoElapsed && !getRocketCount())
		{
			shared_str fake_grenade_name = pSettings->r_string(m_ammoTypes[m_ammoType].c_str(), "fake_grenade_name");
			CRocketLauncher::SpawnRocket(*fake_grenade_name, this);
		}
	}
}

void CWeaponMagazinedWGrenade::OnStateSwitch(u32 S) 
{
	switch (S)
	{
		case eSwitch:
			switch2_SwitchMode();
		break;
	}
	
	inherited::OnStateSwitch(S);
	UpdateGrenadeVisibility(!!iAmmoElapsed || S == eReload);
}

void CWeaponMagazinedWGrenade::OnAnimationEnd(u32 state)
{
	switch (state)
	{
		case eSwitch:
			SwitchState(eIdle);
			break;
		case eFire:
			// The GL shot is event-driven (state_Fire is empty in grenade mode), so the shoot anim is
			// played standalone at eFire and nothing else returns the weapon to idle -- the base
			// OnAnimationEnd has no eFire case. Without this the last shoot frame freezes on screen
			// (very visible while walking, since the moving-idle never resumes).
			if (m_bGrenadeMode)
			{
				SwitchState(eIdle);
				return;
			}
			break;
	}
	inherited::OnAnimationEnd(state);
}

void CWeaponMagazinedWGrenade::OnH_B_Independent(bool just_before_destroy)
{
	inherited::OnH_B_Independent(just_before_destroy);

	SetPending			(FALSE);
	if (m_bGrenadeMode) {
		SetState		( eIdle );
		SetPending		(FALSE);
	}
}

bool CWeaponMagazinedWGrenade::CanAttach(PIItem pIItem)
{
	CGrenadeLauncher* pGrenadeLauncher = smart_cast<CGrenadeLauncher*>(pIItem);
	
	if(pGrenadeLauncher &&
	   ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
	   0 == (m_flagsAddOnState&CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
	   !xr_strcmp(*m_sGrenadeLauncherName, pIItem->object().cNameSect()))
       return true;
	else
		return inherited::CanAttach(pIItem);
}

bool CWeaponMagazinedWGrenade::CanDetach(LPCSTR item_section_name)
{
	if(ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
	   0 != (m_flagsAddOnState&CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
	   !xr_strcmp(*m_sGrenadeLauncherName, item_section_name))
	   return true;
	else
	   return inherited::CanDetach(item_section_name);
}

bool CWeaponMagazinedWGrenade::Attach(PIItem pIItem, bool b_send_event)
{
	CGrenadeLauncher* pGrenadeLauncher = smart_cast<CGrenadeLauncher*>(pIItem);
	
	if(pGrenadeLauncher &&
	   ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
	   0 == (m_flagsAddOnState&CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
	   !xr_strcmp(*m_sGrenadeLauncherName, pIItem->object().cNameSect()))
	{
		m_flagsAddOnState |= CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher;
		// restricted_gl_and_sil -- this override handles the launcher itself and never reaches the base
		// class's launcher branch, so the rule has to be applied here too or mounting the GL would leave
		// a silencer in place (while the silencer direction worked).
		GwrEnforceGLSilExclusion(false);

		CRocketLauncher::m_fLaunchSpeed = pGrenadeLauncher->GetGrenadeVel();

 		//���������� ������������ �� ���������
		if(b_send_event)
		{
			if (OnServer()) 
				pIItem->object().DestroyObject	();
		}
		InitAddons				();
		UpdateAddonsVisibility	();

		if(GetState()==eIdle)
			PlayAnimIdle		();

		return					true;
	}
	else
        return inherited::Attach(pIItem, b_send_event);
}

void CWeaponMagazinedWGrenade::UnloadMagazineInto(CInventoryOwner* owner)
{
	inherited::UnloadMagazineInto(owner);		// the active magazine, whichever mode is up
	if (!m_magazine2.empty())
	{
		// the stored one: swap it in, unload, swap back -- the same move Detach makes for a loaded launcher
		PerformSwitchGL();
		inherited::UnloadMagazineInto(owner);
		PerformSwitchGL();
	}
	iAmmoElapsed2 = (int)m_magazine2.size();
}

bool CWeaponMagazinedWGrenade::Detach(LPCSTR item_section_name, bool b_spawn_item)
{
	if (ALife::eAddonAttachable == m_eGrenadeLauncherStatus &&
	   0 != (m_flagsAddOnState&CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher) &&
	   !xr_strcmp(*m_sGrenadeLauncherName, item_section_name))
	{
		m_flagsAddOnState &= ~CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher;
		if(m_bGrenadeMode)
		{
			UnloadMagazine();
			PerformSwitchGL();
		}
		else if(m_magazine2.size())
		{
			// Taking a LOADED launcher off while the rifle is in bullet mode. The grenade is not in the
			// active magazine then -- PerformSwitchGL keeps it in the stored one -- so the unload above
			// never saw it and the round simply stayed inside a weapon that no longer has a launcher.
			// It is the ordinary case now that the Groza detaches the launcher by itself when a silencer
			// goes on (GwrEnforceGLSilExclusion): the grenade vanished with it. Swap the launcher's
			// magazine in, hand the grenade back the usual way, swap the rifle rounds back.
			PerformSwitchGL();
			UnloadMagazine();
			PerformSwitchGL();
		}
		iAmmoElapsed2 = (int)m_magazine2.size();

		UpdateAddonsVisibility();

		if(GetState()==eIdle)
			PlayAnimIdle		();

		return CInventoryItemObject::Detach(item_section_name, b_spawn_item);
	}
	else
		return inherited::Detach(item_section_name, b_spawn_item);
}

void CWeaponMagazinedWGrenade::InitAddons()
{	
	inherited::InitAddons();

	// The iron-sight factor exactly as CWeaponMagazined::InitAddons picks it with no optic attached:
	// the weapon section's scope_zoom_factor when the weapon can zoom, else ironsight_zoom_factor.
	// Read from the config every time, so whatever sits on the rail never enters into it.
	m_fGLZoomFactor = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "ironsight_zoom_factor", 50.0f);
	if (IsZoomEnabled() && pSettings->line_exist(cNameSect(), "scope_zoom_factor"))
		m_fGLZoomFactor = pSettings->r_float(cNameSect(), "scope_zoom_factor");

	if(GrenadeLauncherAttachable())
	{
		if(IsGrenadeLauncherAttached())
		{
			CRocketLauncher::m_fLaunchSpeed = pSettings->r_float(*m_sGrenadeLauncherName,"grenade_vel");
		}
	}
}

bool	CWeaponMagazinedWGrenade::UseScopeTexture()
{
	if (IsGrenadeLauncherAttached() && m_bGrenadeMode) return false;
	if (IsLensedScope())	return false;	// 3D PiP lens scope -> skip the 2D scope texture, keep the weapon visible
	if (IsCollimatorScope())	return false;	// collimator: reticle is on the model -> same, but with no lens
	if (IsScopePrismCfg())	return false;	// 3D lens off, R3: the optic works like the prism sight (CWeapon::IsScopePrismCfg)
	return true;
};

float	CWeaponMagazinedWGrenade::CurrentZoomFactor	()
{
	if (IsGrenadeLauncherAttached() && m_bGrenadeMode) return m_fGLZoomFactor;	// not the scope-dependent iron-sight one
	return inherited::CurrentZoomFactor();
}

//����������� ������� ��� ������������ �������� HUD
void CWeaponMagazinedWGrenade::PlayAnimShow()
{
	VERIFY(GetState()==eShowing);
	if(IsGrenadeLauncherAttached())
	{
		if(!m_bGrenadeMode)
			PlayHUDMotion("anm_show_w_gl", FALSE, this, GetState());
		else
			PlayHUDMotion("anm_show_g", FALSE, this, GetState());
	}	
	else
		PlayHUDMotion("anm_show", FALSE, this, GetState());
}

void CWeaponMagazinedWGrenade::PlayAnimHide()
{
	VERIFY(GetState()==eHiding);
	
	if(IsGrenadeLauncherAttached())
		if(!m_bGrenadeMode)
			PlayHUDMotion("anm_hide_w_gl", TRUE, this, GetState());
		else
			PlayHUDMotion("anm_hide_g", TRUE, this, GetState());

	else
		PlayHUDMotion("anm_hide", TRUE, this, GetState());
}

void CWeaponMagazinedWGrenade::PlayAnimReload()
{
	VERIFY(GetState()==eReload);

	if (IsGrenadeLauncherAttached())
	{
		if (isHUDAnimationExist("anm_reload_jammed_w_gl") && IsMisfire())
		{
			// the GL variant of GS's "_last" jam clear (empty magazine), see CWeaponMagazined::PlayAnimReload
			if (0 == iAmmoElapsed && isHUDAnimationExist("anm_reload_jammed_last_w_gl"))
				PlayHUDMotion("anm_reload_jammed_last_w_gl", TRUE, this, GetState());
			else
				PlayHUDMotion("anm_reload_jammed_w_gl", TRUE, this, GetState());
			bMisfireReload = true;
		}
		else if (isHUDAnimationExist("anm_reload_empty_w_gl") && NeedEmptyAnim())
			PlayHUDMotion("anm_reload_empty_w_gl", TRUE, this, GetState());
		else
			PlayHUDMotion("anm_reload_w_gl", TRUE, this, GetState());
	}
	else
		inherited::PlayAnimReload();
}

void CWeaponMagazinedWGrenade::SelectActionAnim(LPCSTR base, string_path& result)
{
	if (IsGrenadeLauncherAttached())
	{
		string_path tmp;
		if (m_bGrenadeMode)		// grenade-launcher active
		{
			strconcat(sizeof(tmp), tmp, base, "_g");
			if (isHUDAnimationExist(tmp)) { xr_strcpy(result, tmp); return; }
		}
		if (IsMisfire())
		{
			strconcat(sizeof(tmp), tmp, base, "_jammed_w_gl");
			if (isHUDAnimationExist(tmp)) { xr_strcpy(result, tmp); return; }
		}
		if (NeedEmptyAnim())
		{
			strconcat(sizeof(tmp), tmp, base, "_empty_w_gl");
			if (isHUDAnimationExist(tmp)) { xr_strcpy(result, tmp); return; }
		}
		strconcat(sizeof(tmp), tmp, base, "_w_gl");
		if (isHUDAnimationExist(tmp)) { xr_strcpy(result, tmp); return; }
	}
	inherited::SelectActionAnim(base, result);
}

void CWeaponMagazinedWGrenade::PlayAnimIdle()
{
	if (SuicideHoldsPose())		return;		// the scene owns the pose (see CHudItem::PlayAnimIdle)
	if (TryPlayAnimIdle())
		return;

	if (IsGrenadeLauncherAttached())
	{
		if (IsZoomed())
			PlayAnimAim();
		else
		{
			if (m_bGrenadeMode)
				PlayHUDMotion("anm_idle_g", TRUE, NULL, eIdle);
			else
				PlayHUDMotion("anm_idle_w_gl", TRUE, NULL, eIdle);
		}
	}
	else
		inherited::PlayAnimIdle();
}

void CWeaponMagazinedWGrenade::PlayAnimIdleMoving()
{
	if (SuicideHoldsPose())		return;		// the scene owns the pose (see CHudItem::PlayAnimIdle)
	if (IsGrenadeLauncherAttached())
	{
		if (m_bGrenadeMode)
			PlayHUDMotion(SelectMovingAnim("anm_idle_moving_g"), TRUE, NULL, eIdle);
		else
			PlayHUDMotion(SelectMovingAnim("anm_idle_moving_w_gl"), TRUE, NULL, eIdle);
	}
	else
		inherited::PlayAnimIdleMoving();
}

// GL suffix for the sprint idle base; the shared CHudItem::PlayAnimIdleSprint derives the
// enter/exit transitions (anm_idle_sprint_start/_end + _g/_w_gl) from this.
LPCSTR CWeaponMagazinedWGrenade::SprintLoopBase()
{
	if (IsGrenadeLauncherAttached())
		return m_bGrenadeMode ? "anm_idle_sprint_g" : "anm_idle_sprint_w_gl";
	return inherited::SprintLoopBase();
}

// The shot that JAMS re-assigns the shoot motion to its _jammed variant (CWeaponMagazined::
// PlayJammedShootAnim). The base picker returns the bare anm_shoot / anm_shoot_aim[_scope], which
// carries no launcher token -- so on a weapon with the GL mounted the jamming shot played the
// NO-LAUNCHER animation and the hands snapped out of the GL pose (user report 2026-08-01, after the
// jamming shot started firing on every weapon and not just the shotguns). Add the same suffix the
// normal shot uses; if the weapon doesn't author that GL variant we leave the base alone and
// PlayJammedShootAnim's own HasStateVariant gate then simply keeps the running shoot anim.
void CWeaponMagazinedWGrenade::SelectJammedShootBase(string_path& out)
{
	inherited::SelectJammedShootBase(out);
	if (!IsGrenadeLauncherAttached() || !out[0])	return;
	string_path tmp;
	strconcat(sizeof(tmp), tmp, out, m_bGrenadeMode ? "_g" : "_w_gl");
	if (HasStateVariant(tmp, "_jammed"))	xr_strcpy(out, tmp);
}

void CWeaponMagazinedWGrenade::SelectDryFireAnim(string_path& result)
{
	if (IsGrenadeLauncherAttached())
	{
		LPCSTR gl = m_bGrenadeMode ? "_g" : "_w_gl";
		// the RIFLE magazine, not the launcher (see the header). Jammed outranks empty, exactly as in
		// CWeaponMagazined::SelectDryFireAnim -- leave the token to PlayHUDMotion when the gun is jammed.
		bool empty = NeedEmptyAnim() && !NeedJammedAnim();
		string_path tmp;
		if (IsZoomed())
		{
			strconcat(sizeof(tmp), tmp, empty ? "anm_fakeshoot_aim_empty" : "anm_fakeshoot_aim", gl);
			if (isHUDAnimationExist(tmp))	{ xr_strcpy(result, tmp); return; }
			strconcat(sizeof(tmp), tmp, "anm_fakeshoot_aim", gl);
			if (isHUDAnimationExist(tmp))	{ xr_strcpy(result, tmp); return; }
		}
		strconcat(sizeof(tmp), tmp, empty ? "anm_fakeshoot_empty" : "anm_fakeshoot", gl);
		if (isHUDAnimationExist(tmp))		{ xr_strcpy(result, tmp); return; }
	}
	inherited::SelectDryFireAnim(result);
}

void CWeaponMagazinedWGrenade::SelectAimIdleAnim(string_path& result)
{
	if (IsGrenadeLauncherAttached())
	{
		LPCSTR glsuf = m_bGrenadeMode ? "_g" : "_w_gl";
		LPCSTR dir   = AimWalkDirSuffix();
		const bool scoped = UseScopeAnims();

		// firemode-aware existence: PlayHUDMotion re-inserts the mask_firemode mark BEFORE the GL suffix, so the
		// scope aim-walk (authored only as ..._auto_w_gl) must be tested with that mark, not the bare name.
		auto exists = [&](LPCSTR nm)->bool {
			if (isHUDAnimationExist(nm))	return true;
			string_path marked;	MakeFireModeName(nm, marked);
			return (0 != xr_strcmp(marked, nm)) && isHUDAnimationExist(marked);
		};

		string_path cand;
		// 1) scope + GL aim-walk (GS order: anm_idle_aim_scope[_moving_<dir>]<glsuf>)
		if (scoped && dir[0])
		{
			xr_sprintf(cand, "anm_idle_aim_scope%s%s", dir, glsuf);
			if (exists(cand))	{ xr_strcpy(result, cand); return; }
			xr_sprintf(cand, "anm_idle_aim_scope_moving%s", glsuf);	// forward implicit
			if (exists(cand))	{ xr_strcpy(result, cand); return; }
		}
		// 2) non-scope GL aim-walk (animated fallback -- e.g. single fire mode, no scope walk authored)
		if (dir[0])
		{
			xr_sprintf(cand, "anm_idle_aim%s%s", dir, glsuf);
			if (isHUDAnimationExist(cand))	{ xr_strcpy(result, cand); return; }
			xr_sprintf(cand, "anm_idle_aim_moving_forward%s", glsuf);
			if (isHUDAnimationExist(cand))	{ xr_strcpy(result, cand); return; }
		}
		// 3) static scope + GL aim, else static GL aim
		if (scoped)
		{
			xr_sprintf(cand, "anm_idle_aim_scope%s", glsuf);
			if (exists(cand))	{ xr_strcpy(result, cand); return; }
		}
		xr_strcpy(result, m_bGrenadeMode ? "anm_idle_aim_g" : "anm_idle_aim_w_gl");
		return;
	}
	inherited::SelectAimIdleAnim(result);
}

void CWeaponMagazinedWGrenade::SelectAimTransitionAnim(bool bAimIn, string_path& result)
{
	LPCSTR base = bAimIn ? "anm_idle_aim_start" : "anm_idle_aim_end";
	if (IsGrenadeLauncherAttached())
	{
		string_path tmp;
		strconcat(sizeof(tmp), tmp, base, m_bGrenadeMode ? "_g" : "_w_gl");
		if (isHUDAnimationExist(tmp)) { xr_strcpy(result, tmp); return; }
	}
	xr_strcpy(result, isHUDAnimationExist(base) ? base : "");
}

void CWeaponMagazinedWGrenade::SelectShootAnim(string_path& result)
{
	// GS builds the shot name as a MODIFIER CHAIN (WeaponAnims.pas:926): `_suicide` goes on before
	// ModifierGL appends the launcher token, giving anm_shoot_suicide_w_gl / _g. Our suicide variant
	// was a special case at the top of the BASE selector, which this override never reaches -- so a
	// rifle with a launcher mounted fired its ordinary anm_shoot_w_gl and the weapon left the victim's
	// head. The configs already carry the full set (GS assault/*/huds.ltx).
	if (m_bSuicideShot)
	{
		LPCSTR suicide = m_bGrenadeMode			? "anm_shoot_suicide_g"
					   : IsGrenadeLauncherAttached()	? "anm_shoot_suicide_w_gl"
					   : "anm_shoot_suicide";
		if (isHUDAnimationExist(suicide))		{ xr_strcpy(result, suicide); return; }
		if (isHUDAnimationExist("anm_shoot_suicide"))	{ xr_strcpy(result, "anm_shoot_suicide"); return; }
	}

	if (m_bGrenadeMode)
	{
		if (IsZoomed() && isHUDAnimationExist("anm_shoot_aim_g"))
			{ xr_strcpy(result, "anm_shoot_aim_g"); return; }
		xr_strcpy(result, "anm_shoot_g");
		return;
	}
	if (IsGrenadeLauncherAttached())
	{
		// last chambered round -> bolt-back variant, same gating as the base class (lr300 has
		// lr300_gloff_shoot_last / _aim_shoot_last; weapons without them are unaffected)
		bool last = (iAmmoElapsed <= 1);
		if (IsZoomed() && isHUDAnimationExist("anm_shoot_aim_w_gl"))
		{
			// Firing through a use_scope_anims optic while the GL is mounted. GS keeps "_scope" right
			// after "_aim" -- before "_last" and before the trailing "_w_gl" -- so the names are
			// anm_shoot_aim_scope_last_w_gl / anm_shoot_aim_scope_w_gl (see GS aks74/an94 aliases).
			// Without this the GL branch fell straight through to the non-scope ADS shot, so a scoped
			// weapon lost its scope shooting animation as soon as a grenade launcher was attached.
			if (UseScopeAnims())
			{
				if (last && isHUDAnimationExist("anm_shoot_aim_scope_last_w_gl"))
					{ xr_strcpy(result, "anm_shoot_aim_scope_last_w_gl"); return; }
				if (isHUDAnimationExist("anm_shoot_aim_scope_w_gl"))
					{ xr_strcpy(result, "anm_shoot_aim_scope_w_gl"); return; }
			}
			if (last && isHUDAnimationExist("anm_shoot_aim_last_w_gl"))
				{ xr_strcpy(result, "anm_shoot_aim_last_w_gl"); return; }
			xr_strcpy(result, "anm_shoot_aim_w_gl");
			return;
		}
		if (last && isHUDAnimationExist("anm_shoot_last_w_gl"))
			{ xr_strcpy(result, "anm_shoot_last_w_gl"); return; }
		xr_strcpy(result, "anm_shoot_w_gl");
		return;
	}
	inherited::SelectShootAnim(result);
}

void CWeaponMagazinedWGrenade::PlayAnimShoot()
{
	string_path anim;
	SelectShootAnim(anim);
	PlayHUDMotion(anim, NeedShootMix(), this, eFire);
}

void CWeaponMagazinedWGrenade::PlayAnimFireModeSwitch()
{
	LPCSTR base = m_sFireModeAnim.size()
		? m_sFireModeAnim.c_str()
		: (IsAutoFireMode() ? "anm_changefiremode_from_1_to_a" : "anm_changefiremode_from_a_to_1");	// GS alias names
	if (IsGrenadeLauncherAttached())
	{
		string_path a;
		strconcat(sizeof(a), a, base, m_bGrenadeMode ? "_g" : "_w_gl");
		if (isHUDAnimationExist(a)) { PlayHUDMotion(a, TRUE, this, eFireModeSwitch); return; }
	}
	inherited::PlayAnimFireModeSwitch();
}

void CWeaponMagazinedWGrenade::PlayAnimModeSwitch()
{
	// Lowering the launcher: GS calls that anim anm_switch_w_gl (launcher attached, normal mode), and
	// only that name lets PlayHUDMotion's state rewrite reach anm_switch_jammed_w_gl / _empty_w_gl --
	// off the plain anm_switch it would look for anm_switch_jammed, which no config has, so a jammed
	// weapon lowered the launcher with the clean animation. Existence-gated: a weapon that only
	// defines anm_switch is unaffected.
	LPCSTR down = (IsGrenadeLauncherAttached() && isHUDAnimationExist("anm_switch_w_gl"))
					? "anm_switch_w_gl" : "anm_switch";
	// capture the raise/lower window so the laser dot can fade out/in with GS timing (see UpdateLaserDot)
	u32 t = m_bGrenadeMode
		? PlayHUDMotion("anm_switch_g", TRUE, this, eSwitch)
		: PlayHUDMotion(down,           TRUE, this, eSwitch);
	m_dwGLSwitchStartTm = Device.dwTimeGlobal;
	m_dwGLSwitchEndTm   = Device.dwTimeGlobal + t;
}

void CWeaponMagazinedWGrenade::PlayAnimBore()
{
	if(IsGrenadeLauncherAttached())
	{
		if(m_bGrenadeMode)
			PlayHUDMotion	("anm_bore_g", TRUE, this, GetState());
		else
			PlayHUDMotion	("anm_bore_w_gl", TRUE, this, GetState());
	}else
		inherited::PlayAnimBore();
}

void CWeaponMagazinedWGrenade::UpdateSounds	()
{
	inherited::UpdateSounds			();
	Fvector P						= get_LastFP();
	m_sounds.SetPosition("sndShotG", P);
	m_sounds.SetPosition("sndReloadG", P);
	if (m_sounds.FindSoundItem("sndChangeGrenade", false))
		m_sounds.SetPosition("sndChangeGrenade", P);
	m_sounds.SetPosition("sndSwitch", P);
}

void CWeaponMagazinedWGrenade::UpdateGrenadeVisibility(bool visibility)
{
	if(!GetHUDmode())							return;
	HudItemData()->set_bone_visible				("grenade", visibility, TRUE);
}

// Legacy saves use 0/1 for the mode byte and store only the inactive magazine size.
static constexpr u8 gl_save_has_cartridge_types = 2;

void CWeaponMagazinedWGrenade::save(NET_Packet &output_packet)
{
	inherited::save(output_packet);
	output_packet.w_u8(gl_save_has_cartridge_types | u8(m_bGrenadeMode));
	output_packet.w_u8(u8(m_ammoType2));
	output_packet.w_u16(u16(m_magazine2.size()));
	for (const CCartridge& round : m_magazine2)
		output_packet.w_u8(round.m_LocalAmmoType);
}

void CWeaponMagazinedWGrenade::load(IReader &input_packet)
{
	inherited::load(input_packet);
	const u8 flags = input_packet.r_u8();
	if (bool(flags & 1) != m_bGrenadeMode)
	{
		// The base read the active values before it knew which slot was active.
		const u32 activeType = m_ammoType;
		const int activeCount = iAmmoElapsed;
		PerformSwitchGL();
		m_ammoType = activeType;
		iAmmoElapsed = activeCount;
	}

	const bool typed = (flags & gl_save_has_cartridge_types) != 0;
	m_ammoType2 = typed ? input_packet.r_u8() : 0;
	size_t count;
	if (typed)
		count = input_packet.r_u16();
	else
		load_data(count, input_packet); // legacy writer used vector::size_type

	m_magazine2.clear();
	if (m_ammoType2 >= m_ammoTypes2.size())
		m_ammoType2 = 0;
	if (!m_ammoTypes2.empty())
	{
		m_DefaultCartridge2.Load(*m_ammoTypes2[m_ammoType2], u8(m_ammoType2));
		CCartridge round = m_DefaultCartridge2;
		for (size_t i = 0; i < count; ++i)
		{
			u32 type = typed ? input_packet.r_u8() : m_ammoType2;
			if (type >= m_ammoTypes2.size())
				type = m_ammoType2;
			if (round.m_LocalAmmoType != type)
				round.Load(*m_ammoTypes2[type], u8(type));
			m_magazine2.push_back(round);
		}
	}
	else if (typed)
		input_packet.advance(int(count));
	iAmmoElapsed2 = int(m_magazine2.size());
}

void CWeaponMagazinedWGrenade::net_Export	(NET_Packet& P)
{
	P.w_u8						(m_bGrenadeMode ? 1 : 0);

	inherited::net_Export		(P);
}

void CWeaponMagazinedWGrenade::net_Import	(NET_Packet& P)
{
	bool NewMode				= FALSE;
	NewMode						= !!P.r_u8();	
	if (NewMode != m_bGrenadeMode)
		PerformSwitchGL();

	inherited::net_Import		(P);
}

bool CWeaponMagazinedWGrenade::IsNecessaryItem	    (const shared_str& item_sect)
{
	return (	std::find(m_ammoTypes.begin(), m_ammoTypes.end(), item_sect) != m_ammoTypes.end() ||
				std::find(m_ammoTypes2.begin(), m_ammoTypes2.end(), item_sect) != m_ammoTypes2.end() 
			);
}

u8 CWeaponMagazinedWGrenade::GetCurrentHudOffsetIdx()
{
	bool b_aiming		= 	((IsZoomed() && m_zoom_params.m_fZoomRotationFactor<=1.f) ||
							(!IsZoomed() && m_zoom_params.m_fZoomRotationFactor>0.f));
	
	if(!b_aiming)
		return		0;
	else
	if(m_bGrenadeMode)
		return		2;
	else
		return		1;
}

bool CWeaponMagazinedWGrenade::install_upgrade_ammo_class	( LPCSTR section, bool test )
{
	LPCSTR str;

	bool result = process_if_exists( section, "ammo_mag_size", &CInifile::r_s32, iMagazineSize2, test );
	iMagazineSize		= m_bGrenadeMode?1:iMagazineSize2;

	//	ammo_class = ammo_5.45x39_fmj, ammo_5.45x39_ap  // name of the ltx-section of used ammo
	bool result2 = process_if_exists_set( section, "ammo_class", &CInifile::r_string, str, test );
	if ( result2 && !test ) 
	{
		xr_vector<shared_str>& ammo_types	= m_bGrenadeMode ? m_ammoTypes2 : m_ammoTypes;
		ammo_types.clear					(); 
		for ( int i = 0, count = _GetItemCount( str ); i < count; ++i )	
		{
			string128						ammo_item;
			_GetItem						( str, i, ammo_item );
			ammo_types.push_back			( ammo_item );
		}

		shared_str& ammo_name				= m_bGrenadeMode ? m_ammoName2 : m_ammoName;
		ammo_name							= pSettings->r_string( *ammo_types[0], "inv_name_short" );		
		m_ammoType  = 0;
		m_ammoType2 = 0;
	}
	result |= result2;

	return result2;
}

bool CWeaponMagazinedWGrenade::install_upgrade_impl( LPCSTR section, bool test )
{
	LPCSTR str;
	bool result = inherited::install_upgrade_impl( section, test );
	
	//	grenade_class = ammo_vog-25, ammo_vog-25p          // name of the ltx-section of used grenades
	bool result2 = process_if_exists_set( section, "grenade_class", &CInifile::r_string, str, test );
	if ( result2 && !test )
	{
		xr_vector<shared_str>& ammo_types	= !m_bGrenadeMode ? m_ammoTypes2 : m_ammoTypes;
		ammo_types.clear					(); 
		for ( int i = 0, count = _GetItemCount( str ); i < count; ++i )	
		{
			string128						ammo_item;
			_GetItem						( str, i, ammo_item );
			ammo_types.push_back			( ammo_item );
		}

		shared_str& ammo_name				= !m_bGrenadeMode ? m_ammoName2 : m_ammoName;
		ammo_name							= pSettings->r_string( *ammo_types[0], "inv_name_short" );
		m_ammoType  = 0;
		m_ammoType2 = 0;
	}
	result |= result2;

	result |= process_if_exists( section, "launch_speed", &CInifile::r_float, m_fLaunchSpeed, test );

	result2 = process_if_exists_set( section, "snd_shoot_grenade", &CInifile::r_string, str, test );
	if ( result2 && !test ) { m_sounds.LoadSound( section, "snd_shoot_grenade", "sndShotG", false, m_eSoundShot );	}
	result |= result2;

	result2 = process_if_exists_set( section, "snd_shoot_grenade_1p", &CInifile::r_string, str, test );
	if ( result2 && !test ) { m_sounds.LoadSound( section, "snd_shoot_grenade_1p", "sndShotG1P", false, m_eSoundShot );	}
	result |= result2;

	result2 = process_if_exists_set( section, "snd_reload_grenade", &CInifile::r_string, str, test );
	if ( result2 && !test ) { m_sounds.LoadSound( section, "snd_reload_grenade", "sndReloadG", true, m_eSoundReload );	}
	result |= result2;

	result2 = process_if_exists_set( section, "snd_switch", &CInifile::r_string, str, test );
	if ( result2 && !test ) { m_sounds.LoadSound( section, "snd_switch", "sndSwitch", true, m_eSoundReload );	}
	result |= result2;

	return result;
}

void CWeaponMagazinedWGrenade::net_Spawn_install_upgrades	( Upgrades_type saved_upgrades )
{
	// do not delete this
	// this is intended behaviour
}
