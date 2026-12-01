#include "pch_script.h"
#include "xr_level_controller.h"	// quick_use_key_name: the binding behind each quick slot
#include "Actor_Flags.h"
#include "hudmanager.h"
#ifdef DEBUG
#	include "ode_include.h"
#	include "../xrEngine/StatGraph.h"
#	include "PHDebug.h"
#endif // DEBUG
#include "alife_space.h"
#include "hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "xrserver_objects_alife_monsters.h"
#include "CameraLook.h"
#include "CameraFirstEye.h"
#include "effectorfall.h"
#include "EffectorBobbing.h"
#include "ActorEffector.h"
#include "EffectorZoomInertion.h"
#include "SleepEffector.h"
#include "character_info.h"
#include "CustomOutfit.h"
#include "actorcondition.h"
#include "../xrEngine/IGame_Persistent.h"
#include "UIGameCustom.h"
#include "matrix_utils.h"
#include "clsid_game.h"
#include "game_cl_base_weapon_usage_statistic.h"
#include "Grenade.h"
#include "Torch.h"

// breakpoints
#include "../xrEngine/xr_input.h"
//
#include "Actor.h"
#include "PDA.h"					// CPda -- the device must not be droppable
#include "ActorAnimation.h"
#include "actor_anim_defs.h"
#include "HudItem.h"
#include "ai_sounds.h"
#include "ai_space.h"
#include "trade.h"
#include "inventory.h"
#include "Weapon.h"				// CWeapon::render_strapped (rifle on the back)
#include "WeaponMagazined.h"		// hold-USE unload hint on world guns
#include "inventory_space.h"	// RIFLE_SLOT
#include "Physics.h"
#include "level.h"
#include "GamePersistent.h"
#include "../xrEngine/Environment.h"	// the rain on the lens: rain_density...
#include "../xrEngine/Rain.h"			// ...and the rain effect's sky factor
#include "game_cl_base.h"
#include "game_cl_single.h"
#include "xrmessages.h"
#include "string_table.h"
#include "usablescriptobject.h"
#include "../xrEngine/cl_intersect.h"
#include "ExtendedGeom.h"
#include "alife_registry_wrappers.h"
#include "../Include/xrRender/Kinematics.h"
#include "artefact.h"
#include "CharacterPhysicsSupport.h"
#include "material_manager.h"
#include "IColisiondamageInfo.h"
#include "ui/UIMainIngameWnd.h"
#include "map_manager.h"
#include "GameTaskManager.h"
#include "actor_memory.h"
#include "Script_Game_Object.h"
#include "Game_Object_Space.h"
#include "script_callback_ex.h"
#include "InventoryBox.h"
#include "location_manager.h"
#include "player_hud.h"

#include "../Include/xrRender/UIRender.h"

#include "ai_object_location.h"

const u32		patch_frames	= 50;
const float		respawn_delay	= 1.f;
const float		respawn_auto	= 7.f;

static float IReceived = 0;
static float ICoincidenced = 0;

//if we are not current control entity we use this value
const float	CActor::cam_inert_value = 0.7f;


//skeleton



static Fbox		bbStandBox;
static Fbox		bbCrouchBox;
static Fvector	vFootCenter;
static Fvector	vFootExt;

Flags32			psActorFlags={/*AF_DYNAMIC_MUSIC|*/AF_GODMODE_RT};



string32 ACTOR_DEFS::g_quick_use_slots[4] = { "", "", "", "" };

void ACTOR_DEFS::quick_use_defaults()
{
	for (int i=0; i<4; ++i)		g_quick_use_slots[i][0] = 0;

	LPCSTR list = READ_IF_EXISTS(pSettings, r_string, "actor", "quick_use_default", (LPCSTR)0);
	if (!list)					return;

	const int count = _min(4, (int)_GetItemCount(list));
	for (int i=0; i<count; ++i)
	{
		string64	sect;
		_GetItem	(list, i, sect);
		// a typo in the config must not leave a slot pointing at nothing: the hud and the menu
		// would then draw a cell that no key can ever fire
		if (!xr_strlen(sect) || !pSettings->section_exist(sect))
		{
			Msg		("! [actor] quick_use_default: no such section [%s], slot %d left empty", sect, i+1);
			continue;
		}
		xr_strcpy	(g_quick_use_slots[i], sizeof(g_quick_use_slots[i]), sect);
	}
}

void CActor::StartPsiBlockade(u32 ms)
{
	const u32 cap = u32(1000.f * READ_IF_EXISTS(pSettings, r_float, "gunslinger_base",
												"psi_blockade_max_time", 600.f));
	if (ms > cap)	ms = cap;
	m_dwPsiBlockUntil = Device.dwTimeGlobal + ms;
}

LPCSTR ACTOR_DEFS::quick_use_key_name(int idx)
{
	static string64	buff;
	string32		action;
	xr_sprintf		(action, "quick_use_%d", idx + 1);
	buff[0] = 0;
	GetActionAllBinding(action, buff, sizeof(buff));
	// GetActionAllBinding may hand back a comma-separated pair (primary,secondary): keep the first
	if (char* comma = strchr(buff, ','))	*comma = 0;
	return buff;
}

// A quick slot stores a SECTION, but a partly used item is a section of its OWN: one sip from a full
// bottle (`water`) leaves `water2` in the bag, so a slot bound to `water` would go dead -- and the
// menu would draw it dimmed -- with the bottle still in the inventory. Walk the GS use chain
// (`base_object` -> `uses_count` -> `using_2..N`) and take the MOST used stage present: an open
// bottle gets finished before a sealed one is broken into. Items with no chain resolve exactly as a
// plain GetAny would. GS does this in Lua by rewriting the binding (ProcessQuickslots*); resolving
// it on the fly instead leaves the player's own choice of section in the slot untouched.
CInventoryItem* ACTOR_DEFS::quick_use_resolve(CInventory& inv, LPCSTR section)
{
	if (!section || !section[0])					return NULL;
	if (!pSettings->section_exist(section))			return NULL;

	LPCSTR base = READ_IF_EXISTS(pSettings, r_string, section, "base_object", section);
	if (!pSettings->section_exist(base))			base = section;

	const int uses = READ_IF_EXISTS(pSettings, r_s32, base, "uses_count", 1);
	for (int i = uses; i >= 2; --i)
	{
		string64	key;
		xr_sprintf	(key, sizeof(key), "using_%d", i);
		LPCSTR stage = READ_IF_EXISTS(pSettings, r_string, base, key, (LPCSTR)0);
		if (!stage)									continue;
		if (PIItem itm = inv.GetAny(stage))			return itm;
	}

	if (PIItem full = inv.GetAny(base))				return full;
	return inv.GetAny(section);
}

// Same walk, counting instead of picking. The hud slot dims itself when this reaches zero, and
// counting only the bound section made a slot go grey the moment its bottle was opened.
u32 ACTOR_DEFS::quick_use_count(CInventory& inv, LPCSTR section)
{
	if (!section || !section[0])					return 0;
	if (!pSettings->section_exist(section))			return 0;

	LPCSTR base = READ_IF_EXISTS(pSettings, r_string, section, "base_object", section);
	if (!pSettings->section_exist(base))			base = section;

	u32 total = inv.dwfGetSameItemCount(base, true);

	const int uses = READ_IF_EXISTS(pSettings, r_s32, base, "uses_count", 1);
	for (int i = 2; i <= uses; ++i)
	{
		string64	key;
		xr_sprintf	(key, sizeof(key), "using_%d", i);
		LPCSTR stage = READ_IF_EXISTS(pSettings, r_string, base, key, (LPCSTR)0);
		if (stage)	total += inv.dwfGetSameItemCount(stage, true);
	}
	return total;
}

CActor::CActor() : CEntityAlive()
{
	m_bWeaponLowered		= false;
	m_wpn_lowered_id		= u16(-1);
	m_bInBaseZone			= false;
	m_dwBayonetHitTm		= 0;
	m_eSuicideState			= eSuicideNone;
	m_dwLastShotTime		= 0;
	m_dwSuicideNextTm		= 0;
	m_bSuicideBroken		= false;
	m_bSuicideKillPending	= false;
	m_bControllerSees		= true;
	m_dwControlledUntil		= 0;
	m_dwJitterUntil			= 0;
	m_fCtrlRotAngle			= 0.f;
	m_fCtrlSenseX			= 1.f;
	m_fCtrlSenseY			= 1.f;
	m_bCtrlInvertY			= false;
	m_bSuicideDropped		= false;
	m_bSuicideNoAnimPose	= false;
	m_dwShadowSuppressUntil	= 0;
	m_bSuicidePrepPlayed	= false;
	m_bWasControlled		= false;
	m_dwCtrlPrepareStart	= 0;
	m_dwSuicideRepickTm		= 0;
	m_dwPsiBlockUntil		= 0;
	m_bPsiBlockFailed		= false;
	m_fCtrlDist				= 1000.f;
	encyclopedia_registry	= xr_new<CEncyclopediaRegistryWrapper	>();
	game_news_registry		= xr_new<CGameNewsRegistryWrapper		>();
	// Cameras
	cameras[eacFirstEye]	= xr_new<CCameraFirstEye>				(this);
	cameras[eacFirstEye]->Load("actor_firsteye_cam");

	if(strstr(Core.Params,"-psp"))
		psActorFlags.set(AF_PSP, TRUE);
	else
		psActorFlags.set(AF_PSP, FALSE);

	if( psActorFlags.test(AF_PSP) )
	{
		cameras[eacLookAt]		= xr_new<CCameraLook2>				(this);
		cameras[eacLookAt]->Load("actor_look_cam_psp");
	}else
	{
		cameras[eacLookAt]		= xr_new<CCameraLook>				(this);
		cameras[eacLookAt]->Load("actor_look_cam");
	}
	cameras[eacFreeLook]	= xr_new<CCameraLook>					(this);
	cameras[eacFreeLook]->Load("actor_free_cam");

	cam_active				= eacFirstEye;
	fPrevCamPos				= 0.0f;
	vPrevCamDir.set			(0.f,0.f,1.f);
	fCurAVelocity			= 0.0f;
	m_death_cam_enabled		= true;
	m_death_cam_forward		= 0.15f;
	m_death_cam_up			= 0.075f;
	m_death_cam_smooth		= 12.f;
	m_death_cam_pitch		= 0.f;
	m_death_cam_valid		= false;
	m_death_cam_hide_head	= true;
	m_death_cam_head_hidden	= false;
	m_death_time			= 0;
	m_death_eyes_enabled	= true;
	m_death_eyes_delay		= 1.f;
	m_death_eyes_time		= 1.5f;
	m_death_eyes_width		= 1.2f;
	m_death_eyes_feather	= 0.03f;
	m_death_game_over_pending = false;
	m_death_game_over_hold	= 0.f;
	m_death_cam_dir_local.set(0.f,0.f,1.f);
	m_death_cam_up_local.set(0.f,1.f,0.f);
	m_death_cam_dir.set		(0.f,0.f,1.f);
	m_death_cam_nrm.set		(0.f,1.f,0.f);
	// ���������
	pCamBobbing				= 0;


	m_bSprintStandUp		= false;

	r_torso.yaw				= 0;
	r_torso.pitch			= 0;
	r_torso.roll			= 0;
	r_torso_tgt_roll		= 0;
	r_model_yaw				= 0;
	r_model_yaw_delta		= 0;
	m_fModelYawDeltaVel		= 0;
	r_model_yaw_dest		= 0;
	m_fModelYawVis			= 0;
	m_bModelYawVisValid		= false;
	m_fTorsoYawFix			= 0.f;
	m_fNeckYawFix			= 0.f;
	m_fTorsoFollowCam		= 1.f;
	m_fTorsoFollowCamPitch	= 1.f;
	m_torso_item_done		= false;
	m_torso_item_end		= 0;
	m_torso_item_replay		= false;
	m_torso_reload_active	= false;
	m_torso_reload_half		= false;
	m_torso_action_stamp	= 0;
	m_torso_sync_k			= 0.f;

	b_DropActivated			= 0;
	f_DropPower				= 0.f;

	m_fRunFactor			= 2.f;
	m_fCrouchFactor			= 0.2f;
	m_fClimbFactor			= 1.f;
	m_fCamHeightFactor		= 0.87f;

	m_fFallTime				=	s_fFallTime;
	m_bAnimTorsoPlayed		=	false;

	m_pPhysicsShell			=	NULL;

	m_fFeelGrenadeRadius	=	10.0f;
	m_fFeelGrenadeTime      =	1.0f;
	
	m_holder				=	NULL;
	m_holderID				=	u16(-1);


#ifdef DEBUG
	Device.seqRender.Add	(this,REG_PRIORITY_LOW);
#endif

	//��������� ������������� ����� � inventory
	inventory().SetBeltUseful(true);

	m_pPersonWeLookingAt	= NULL;
	m_pVehicleWeLookingAt	= NULL;
	m_pObjectWeLookingAt	= NULL;
	m_bPickupMode			= false;
	m_world_unload_id		= u16(-1);
	m_world_unload_start	= 0;
	m_world_unloaded		= false;
	m_unload_candidate_id	= u16(-1);
	m_pickup_nearest_id		= u16(-1);

	pStatGraph				= NULL;

	m_pActorEffector		= NULL;

	SetZoomAimingMode		(false);

	m_sDefaultObjAction		= NULL;

	m_fSprintFactor			= 4.f;
	m_fSprintAccelTime		= 0.4f;
	m_fSprintRamp			= 0.f;

	//hFriendlyIndicator.create(FVF::F_LIT,RCache.Vertex.Buffer(),RCache.QuadIB);

	m_pUsableObject			= NULL;


	m_anims					= xr_new<SActorMotions>();
	m_vehicle_anims			= xr_new<SActorVehicleAnims>();
	m_entity_condition		= NULL;
	m_iLastHitterID			= u16(-1);
	m_iLastHittingWeaponID	= u16(-1);
	m_statistic_manager		= NULL;
	//-----------------------------------------------------------------------------------
	m_memory				= g_dedicated_server ? 0 : xr_new<CActorMemory>(this);
	m_bOutBorder			= false;
	m_hit_probability		= 1.f;
	m_feel_touch_characters = 0;
	//-----------------------------------------------------------------------------------
	m_dwILastUpdateTime		= 0;

	m_location_manager		= xr_new<CLocationManager>(this);
	m_block_sprint_counter	= 0;
}


CActor::~CActor()
{
	m_legs_controller.destroy();	// the legs hold a visual of their own -- give it back to the render

	xr_delete				(m_location_manager);

	xr_delete				(m_memory);

	xr_delete				(encyclopedia_registry);
	xr_delete				(game_news_registry);
#ifdef DEBUG
	Device.seqRender.Remove(this);
#endif
	//xr_delete(Weapons);
	for (int i=0; i<eacMaxCam; ++i) xr_delete(cameras[i]);

	m_HeavyBreathSnd.destroy();
	m_BloodSnd.destroy		();
	m_DangerSnd.destroy		();
	m_world_unload_snd.destroy	();

	xr_delete				(m_pActorEffector);

	xr_delete				(m_pPhysics_support);

	xr_delete				(m_anims);
	xr_delete				(m_vehicle_anims);
}

void CActor::reinit	()
{
	character_physics_support()->movement()->CreateCharacter		();
	character_physics_support()->movement()->SetPhysicsRefObject	(this);
	CEntityAlive::reinit						();
	CInventoryOwner::reinit						();

	character_physics_support()->in_Init		();
	material().reinit							();

	m_pUsableObject								= NULL;
	if (!g_dedicated_server)
		memory().reinit							();
	
	set_input_external_handler					(0);
	m_time_lock_accel							= 0;
	m_ladder_hide_mask							= 0;
}

void CActor::reload	(LPCSTR section)
{
	CEntityAlive::reload		(section);
	CInventoryOwner::reload		(section);
	material().reload			(section);
	CStepManager::reload		(section);
	if (!g_dedicated_server)
		memory().reload			(section);
	m_location_manager->reload	(section);
}

void CActor::Load	(LPCSTR section )
{
	// Msg						("Loading actor: %s",section);
	inherited::Load				(section);
	material().Load				(section);
	CInventoryOwner::Load		(section);
	m_location_manager->Load	(section);

	if (GameID() == eGameIDSingle)
		OnDifficultyChanged		();
	//////////////////////////////////////////////////////////////////////////
	ISpatial*		self			=	smart_cast<ISpatial*> (this);
	if (self)	{
		self->spatial.type	|=	STYPE_VISIBLEFORAI;
		self->spatial.type	&= ~STYPE_REACTTOSOUND;
	}
	//////////////////////////////////////////////////////////////////////////

	// m_PhysicMovementControl: General
	//m_PhysicMovementControl->SetParent		(this);
	Fbox	bb;Fvector	vBOX_center,vBOX_size;
	// m_PhysicMovementControl: BOX
	vBOX_center= pSettings->r_fvector3	(section,"ph_box2_center"	);
	vBOX_size	= pSettings->r_fvector3	(section,"ph_box2_size"		);
	bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
	character_physics_support()->movement()->SetBox		(2,bb);

	// m_PhysicMovementControl: BOX
	vBOX_center= pSettings->r_fvector3	(section,"ph_box1_center"	);
	vBOX_size	= pSettings->r_fvector3	(section,"ph_box1_size"		);
	bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
	character_physics_support()->movement()->SetBox		(1,bb);

	// m_PhysicMovementControl: BOX
	vBOX_center= pSettings->r_fvector3	(section,"ph_box0_center"	);
	vBOX_size	= pSettings->r_fvector3	(section,"ph_box0_size"		);
	bb.set	(vBOX_center,vBOX_center); bb.grow(vBOX_size);
	character_physics_support()->movement()->SetBox		(0,bb);

	//// m_PhysicMovementControl: Foots
	//Fvector	vFOOT_center= pSettings->r_fvector3	(section,"ph_foot_center"	);
	//Fvector	vFOOT_size	= pSettings->r_fvector3	(section,"ph_foot_size"		);
	//bb.set	(vFOOT_center,vFOOT_center); bb.grow(vFOOT_size);
	////m_PhysicMovementControl->SetFoots	(vFOOT_center,vFOOT_size);

	// m_PhysicMovementControl: Crash speed and mass
	float	cs_min		= pSettings->r_float	(section,"ph_crash_speed_min"	);
	float	cs_max		= pSettings->r_float	(section,"ph_crash_speed_max"	);
	float	mass		= pSettings->r_float	(section,"ph_mass"				);
	character_physics_support()->movement()->SetCrashSpeeds	(cs_min,cs_max);
	character_physics_support()->movement()->SetMass		(mass);
	if(pSettings->line_exist(section,"stalker_restrictor_radius"))
		character_physics_support()->movement()->SetActorRestrictorRadius(CPHCharacter::rtStalker,pSettings->r_float(section,"stalker_restrictor_radius"));
	if(pSettings->line_exist(section,"stalker_small_restrictor_radius"))
		character_physics_support()->movement()->SetActorRestrictorRadius(CPHCharacter::rtStalkerSmall,pSettings->r_float(section,"stalker_small_restrictor_radius"));
	if(pSettings->line_exist(section,"medium_monster_restrictor_radius"))
		character_physics_support()->movement()->SetActorRestrictorRadius(CPHCharacter::rtMonsterMedium,pSettings->r_float(section,"medium_monster_restrictor_radius"));
	character_physics_support()->movement()->Load(section);

	

	m_fWalkAccel				= pSettings->r_float(section,"walk_accel");	
	m_fJumpSpeed				= pSettings->r_float(section,"jump_speed");
	m_fRunFactor				= pSettings->r_float(section,"run_coef");
	m_fRunBackFactor			= pSettings->r_float(section,"run_back_coef");
	m_fWalkBackFactor			= pSettings->r_float(section,"walk_back_coef");
	m_fCrouchFactor				= pSettings->r_float(section,"crouch_coef");
	m_fClimbFactor				= pSettings->r_float(section,"climb_coef");
	m_fSprintFactor				= pSettings->r_float(section,"sprint_koef");
	m_fSprintAccelTime			= READ_IF_EXISTS(pSettings, r_float, section, "sprint_accel_time", 0.4f);	// smooth sprint ramp-up (s); 0 = instant

	m_fWalk_StrafeFactor		= READ_IF_EXISTS(pSettings, r_float, section, "walk_strafe_coef", 1.0f);
	m_fRun_StrafeFactor			= READ_IF_EXISTS(pSettings, r_float, section, "run_strafe_coef", 1.0f);


	m_fCamHeightFactor			= pSettings->r_float(section,"camera_height_factor");
	m_death_cam_enabled			= !!READ_IF_EXISTS(pSettings, r_bool,  section, "death_cam_first_person", TRUE);
	m_death_cam_forward			= READ_IF_EXISTS(pSettings, r_float, section, "death_cam_forward", 0.15f);
	m_death_cam_up				= READ_IF_EXISTS(pSettings, r_float, section, "death_cam_up", 0.075f);
	m_death_cam_smooth			= READ_IF_EXISTS(pSettings, r_float, section, "death_cam_smooth", 12.f);
	m_death_cam_pitch			= READ_IF_EXISTS(pSettings, r_float, section, "death_cam_pitch", 0.f);
	m_death_eyes_enabled		= !!READ_IF_EXISTS(pSettings, r_bool,  section, "death_eyes_close", TRUE);
	m_death_eyes_delay			= READ_IF_EXISTS(pSettings, r_float, section, "death_eyes_delay", 1.f);
	m_death_eyes_time			= READ_IF_EXISTS(pSettings, r_float, section, "death_eyes_time", 1.5f);
	m_death_eyes_width			= READ_IF_EXISTS(pSettings, r_float, section, "death_eyes_width", 1.2f);
	m_death_eyes_feather		= READ_IF_EXISTS(pSettings, r_float, section, "death_eyes_feather", 0.03f);
	m_death_game_over_hold		= READ_IF_EXISTS(pSettings, r_float, section, "death_game_over_delay", 0.f);
	m_death_cam_hide_head		= !!READ_IF_EXISTS(pSettings, r_bool,  section, "death_cam_hide_head", TRUE);
	character_physics_support()->movement()->SetJumpUpVelocity(m_fJumpSpeed);
	float AirControlParam		= pSettings->r_float(section,"air_control_param"	);
	character_physics_support()->movement()->SetAirControlParam(AirControlParam);

	m_fPickupInfoRadius			= pSettings->r_float(section,"pickup_info_radius");

	m_fFeelGrenadeRadius		= pSettings->r_float(section,"feel_grenade_radius");
	m_fFeelGrenadeTime			= pSettings->r_float(section,"feel_grenade_time");
	m_fFeelGrenadeTime			*= 1000.0f;
	
	character_physics_support()->in_Load		(section);
	
	//��������� ��������� �������� firepoint
	m_vMissileOffset			= pSettings->r_fvector3(section,"missile_throw_offset");


if(!g_dedicated_server)
{
	LPCSTR hit_snd_sect = pSettings->r_string(section,"hit_sounds");
	for(int hit_type=0; hit_type<(int)ALife::eHitTypeMax; ++hit_type)
	{
		LPCSTR hit_name = ALife::g_cafHitType2String((ALife::EHitType)hit_type);
		LPCSTR hit_snds = READ_IF_EXISTS(pSettings, r_string, hit_snd_sect, hit_name, "");
		int cnt = _GetItemCount(hit_snds);
		string128		tmp;
		VERIFY			(cnt!=0);
		for(int i=0; i<cnt;++i)
		{
			sndHit[hit_type].push_back		(ref_sound());
			sndHit[hit_type].back().create	(_GetItem(hit_snds,i,tmp),st_Effect,sg_SourceType);
		}
		char buf[256];

		::Sound->create		(sndDie[0],			strconcat(sizeof(buf),buf,*cName(),"\\die0"), st_Effect,SOUND_TYPE_MONSTER_DYING);
		::Sound->create		(sndDie[1],			strconcat(sizeof(buf),buf,*cName(),"\\die1"), st_Effect,SOUND_TYPE_MONSTER_DYING);
		::Sound->create		(sndDie[2],			strconcat(sizeof(buf),buf,*cName(),"\\die2"), st_Effect,SOUND_TYPE_MONSTER_DYING);
		::Sound->create		(sndDie[3],			strconcat(sizeof(buf),buf,*cName(),"\\die3"), st_Effect,SOUND_TYPE_MONSTER_DYING);

		m_HeavyBreathSnd.create	(pSettings->r_string(section,"heavy_breath_snd"), st_Effect,SOUND_TYPE_MONSTER_INJURING);
		m_BloodSnd.create		(pSettings->r_string(section,"heavy_blood_snd"), st_Effect,SOUND_TYPE_MONSTER_INJURING);
		m_DangerSnd.create		(pSettings->r_string(section,"heavy_danger_snd"), st_Effect,SOUND_TYPE_MONSTER_INJURING);
		// hold USE on a world gun -> unloaded into the inventory (ActorInput.cpp): the click of a magazine coming off
		m_world_unload_snd.create	(READ_IF_EXISTS(pSettings, r_string, section, "world_unload_snd", "interface\\inv_detach_addon"),
									 st_Effect, SOUND_TYPE_ITEM_TAKING);
	}
}
	if( psActorFlags.test(AF_PSP) )
		cam_Set					(eacLookAt);
	else
		cam_Set					(eacFirstEye);

	// sheduler
	shedule.t_min				= shedule.t_max = 1;

	// ��������� ��������� ��������
	m_fDispBase					= pSettings->r_float		(section,"disp_base"		 );
	m_fDispBase					= deg2rad(m_fDispBase);

	m_fDispAim					= pSettings->r_float		(section,"disp_aim"		 );
	m_fDispAim					= deg2rad(m_fDispAim);

	m_fDispVelFactor			= pSettings->r_float		(section,"disp_vel_factor"	 );
	m_fDispAccelFactor			= pSettings->r_float		(section,"disp_accel_factor" );
	m_fDispCrouchFactor			= pSettings->r_float		(section,"disp_crouch_factor");
	m_fDispCrouchNoAccelFactor	= pSettings->r_float		(section,"disp_crouch_no_acc_factor");

	LPCSTR							default_outfit = READ_IF_EXISTS(pSettings,r_string,section,"default_outfit",0);
	SetDefaultVisualOutfit			(default_outfit);

	invincibility_fire_shield_1st	= READ_IF_EXISTS(pSettings,r_string,section,"Invincibility_Shield_1st",0);
	invincibility_fire_shield_3rd	= READ_IF_EXISTS(pSettings,r_string,section,"Invincibility_Shield_3rd",0);
//-----------------------------------------
	m_AutoPickUp_AABB				= READ_IF_EXISTS(pSettings,r_fvector3,section,"AutoPickUp_AABB",Fvector().set(0.02f, 0.02f, 0.02f));
	m_AutoPickUp_AABB_Offset		= READ_IF_EXISTS(pSettings,r_fvector3,section,"AutoPickUp_AABB_offs",Fvector().set(0, 0, 0));

	CStringTable string_table;
	m_sCharacterUseAction			= "character_use";
	m_sDeadCharacterUseAction		= "dead_character_use";
	m_sDeadCharacterUseOrDragAction	= "dead_character_use_or_drag";
	m_sCarCharacterUseAction		= "car_character_use";
	m_sInventoryItemUseAction		= "inventory_item_use";
	m_sInventoryItemUseUnloadAction	= "inventory_item_use_unload";
	m_sInventoryBoxUseAction		= "inventory_box_use";
	//---------------------------------------------------------------------
	m_sHeadShotParticle	= READ_IF_EXISTS(pSettings,r_string,section,"HeadShotParticle",0);

}

void CActor::PHHit(SHit &H)
{
	m_pPhysics_support->in_Hit( H, false );
}

struct playing_pred
{
	IC	bool	operator()			(ref_sound &s)
	{
		return	(NULL != s._feedback() );
	}
};

// The HEARTBEAT (heavy_blood_snd): decided in UpdateCL's injury grading -- a bleeding past
// HEARTBEAT_BLEED, or the health under HEARTBEAT_HEALTH_ON until it climbs back past HEARTBEAT_HEALTH_OFF --
// and played in shedule_Update. One flag, one sound: the two causes never play it twice.
static bool		s_heartbeat			= false;
static float	s_heartbeat_volume	= 0.f;

// The HIT SHAKE: on a one-off hit the camera flinches, added on top of everything else the way the weapon's
// shot shake is. Each hit is a shake of its own, summed: a short sine that loses both height and pace as it
// dies out (HIT_SHAKE_TIME long), in PITCH and -- a quarter turn ahead and twice as large -- in ROLL, the roll
// to a random side. Its size follows the health the hit took: full (HIT_SHAKE_ROLL in roll, half that in pitch)
// from HIT_SHAKE_FULL of health up.
class CActorHitShake : public CEffectorCam
{
	struct SShake	{ float age, amp, side; };
	xr_vector<SShake>	m_shakes;
public:
	enum			{ HIT_SHAKE_MAX = 8 };
					CActorHitShake	() : CEffectorCam(eCEActorHitShake, 100000.f)	{}
	void			Add				(float amp)
	{
		if (m_shakes.size() >= HIT_SHAKE_MAX)	m_shakes.erase(m_shakes.begin());	// a burst of hits: the oldest goes
		SShake s	= { 0.f, amp, ::Random.randI(2) ? 1.f : -1.f };
		m_shakes.push_back(s);
	}
	// the shape, u = 0..1 over the shake: a sine whose pace slows (u^0.7 for its phase, 1.75 turns in all),
	// under an exponential fade normalised to 1 at the first peak, snapped in over the first 5% and closed
	// smoothly at the end
	static float	wave			(float u, float phase)
	{
		float		att		= _min(u / 0.05f, 1.f);
		att					= att * att * (3.f - 2.f * att);
		const float	env		= expf(-2.15f * u) / expf(-0.215f);
		const float	tail	= 1.f - u * u * u * u;
		return _sin(PI_MUL_2 * 1.75f * powf(u, 0.7f) + phase) * env * att * tail;
	}
	virtual BOOL	ProcessCam		(SCamEffectorInfo& info)
	{
		const float	HIT_SHAKE_TIME	= 0.6f;					// seconds a shake lasts
		const float	HIT_SHAKE_ROLL	= deg2rad(2.f);			// roll at full; the pitch gets half of it
		float		pitch = 0.f, roll = 0.f;
		for (u32 i = 0; i < m_shakes.size(); )
		{
			SShake&	s	= m_shakes[i];
			s.age		+= Device.fTimeDelta;
			const float u = s.age / HIT_SHAKE_TIME;
			if (u >= 1.f)	{ m_shakes.erase(m_shakes.begin() + i); continue; }
			pitch		+= 0.5f * HIT_SHAKE_ROLL * s.amp * wave(u, 0.f);
			roll		+= HIT_SHAKE_ROLL * s.amp * s.side * wave(u, PI_DIV_2);
			++i;
		}
		if (m_shakes.empty())	{ fLifeTime = -1.f; return TRUE; }	// done: the manager drops it

		Fmatrix		M;
		M.identity	();
		M.j.set		(info.n);
		M.k.set		(info.d);
		M.i.crossproduct(info.n, info.d);
		M.c.set		(info.p);
		Fmatrix		R;
		R.setHPB	(0.f, pitch, roll);
		Fmatrix		mR;
		mR.mul		(M, R);
		info.d.set	(mR.k);
		info.n.set	(mR.j);
		return TRUE;
	}
};

// The HIT FLASH (see UpdateCL): CActor::Hit leaves the strength of a fresh one-off hit here, 0..1; UpdateCL
// takes it and plays the flash. Only for what the screen should flinch at -- see hit_flash_type.
static float s_hit_flash_pending = 0.f;
static bool hit_flash_type(ALife::EHitType t)
{
	// one-off blows: a bullet, a bite or a cut, a strike, a blast. Not the steady drains (fire, radiation,
	// psy, chemicals, shock fields): an anomaly hits every few hundred ms, and the screen would never settle.
	return t == ALife::eHitTypeWound || t == ALife::eHitTypeWound_2 || t == ALife::eHitTypeFireWound
		|| t == ALife::eHitTypeStrike || t == ALife::eHitTypeExplosion;
}

void	CActor::Hit							(SHit* pHDS)
{
	pHDS->aim_bullet = false;

	SHit HDS = *pHDS;
	if( HDS.hit_type<ALife::eHitTypeBurn || HDS.hit_type >= ALife::eHitTypeMax )
	{
		string256	err;
		sprintf		(err, "Unknown/unregistered hit type [%d]", HDS.hit_type);
		R_ASSERT2	(0, err );
	
	}
#ifdef DEBUG
	if(ph_dbg_draw_mask.test(phDbgCharacterControl)) {
		DBG_OpenCashedDraw();
		Fvector to;to.add(Position(),Fvector().mul(HDS.dir,HDS.phys_impulse()));
		DBG_DrawLine(Position(), to, color_xrgb(124, 124, 0));
		DBG_ClosedCashedDraw(500);
	}
#endif // DEBUG

	bool bPlaySound = true;
	if (!g_Alive()) bPlaySound = false;

	if (!IsGameTypeSingle() && !g_dedicated_server)
	{
		game_PlayerState* ps = Game().GetPlayerByGameID(ID());
		if (ps && ps->testFlag(GAME_PLAYER_FLAG_INVINCIBLE))
		{
			bPlaySound = false;
			if (Device.dwFrame != last_hit_frame &&
				HDS.bone() != BI_NONE)
			{		
				// ��������� ������� � �������������� ��������
				Fmatrix pos; 

				CParticlesPlayer::MakeXFORM(this,HDS.bone(),HDS.dir,HDS.p_in_bone_space,pos);

				// ���������� particles
				CParticlesObject* ps_ = NULL;

				if (eacFirstEye == cam_active && this == Level().CurrentEntity())
					ps_ = CParticlesObject::Create(invincibility_fire_shield_1st,TRUE);
				else
					ps_ = CParticlesObject::Create(invincibility_fire_shield_3rd,TRUE);

				ps_->UpdateParent(pos,Fvector().set(0.f,0.f,0.f));
				GamePersistent().ps_needtoplay.push_back(ps_);
			};
		};
		 

		last_hit_frame = Device.dwFrame;
	};

	if(	!g_dedicated_server				&& 
		!sndHit[HDS.hit_type].empty()	&&
		conditions().PlayHitSound(pHDS)	)
	{
		ref_sound& S			= sndHit[HDS.hit_type][Random.randI(sndHit[HDS.hit_type].size())];
		bool b_snd_hit_playing	= sndHit[HDS.hit_type].end() != std::find_if(sndHit[HDS.hit_type].begin(), sndHit[HDS.hit_type].end(), playing_pred());

		if(ALife::eHitTypeExplosion == HDS.hit_type)
		{
			if (this == Level().CurrentControlEntity())
			{
				S.set_volume(10.0f);
				if(!m_sndShockEffector){
					m_sndShockEffector = xr_new<SndShockEffector>();
					m_sndShockEffector->Start(this, float(S.get_length_sec()*1000.0f), HDS.damage() );
				}
			}
			else
				bPlaySound = false;
		}
		if (bPlaySound && !b_snd_hit_playing) 
		{
			Fvector point		= Position();
			point.y				+= CameraHeight();
			S.play_at_pos		(this, point);
		};
	}

	
	//slow actor, only when he gets hit
	m_hit_slowmo = conditions().HitSlowmo(pHDS);

	//---------------------------------------------------------------
	if(Level().CurrentViewEntity() == this && !g_dedicated_server && (HDS.hit_type == ALife::eHitTypeFireWound) )
	{
		CObject* pLastHitter			= Level().Objects.net_Find(m_iLastHitterID);
		CObject* pLastHittingWeapon		= Level().Objects.net_Find(m_iLastHittingWeaponID);
		HitSector						(pLastHitter, pLastHittingWeapon);
	};

	if( (mstate_real&mcSprint) && Level().CurrentControlEntity() == this && conditions().DisableSprint(pHDS) )
	{
		mstate_wishful	&=~mcSprint;
	};
	if(!g_dedicated_server)
	{
		HitMark			(HDS.damage(), HDS.dir, HDS.who, HDS.bone(), HDS.p_in_bone_space, HDS.impulse, HDS.hit_type);
	}

	if(IsGameTypeSingle())	
	{
		float hit_power				= HitArtefactsOnBelt(HDS.damage(), HDS.hit_type);

		if(GodMode())
		{
			HDS.power				= 0.0f;
			inherited::Hit			(&HDS);
			return;
		}else 
		{
			HDS.power				= hit_power;
			HDS.add_wound			= true;
			inherited::Hit			(&HDS);
			// the hit flash: by the health this blow takes (armour and all -- ConditionHit leaves it in
			// HealthLost; the health itself only drops on the next UpdateCondition), the smallest still
			// HIT_FLASH_MIN of a full one, full from HIT_FLASH_FULL of the health up
			const float	HIT_FLASH_MIN	= 0.5f;
			const float	HIT_FLASH_FULL	= 0.25f;
			const float	lost			= conditions().GetHealthLost();
			if (lost > EPS_L && hit_flash_type(HDS.hit_type) && g_Alive() && Level().CurrentViewEntity() == this)
			{
				s_hit_flash_pending	= _max(s_hit_flash_pending, HIT_FLASH_MIN + (1.f - HIT_FLASH_MIN) * _min(1.f, lost / HIT_FLASH_FULL));
				// ...and the camera's flinch (CActorHitShake), its size straight by the health taken
				const float	HIT_SHAKE_FULL	= 0.5f;
				// (AddCamEffector only takes it in on the next update, and then drops any of the same type: a
				// second hit in the same frame has to find the one just made, not make another)
				static CActorHitShake*	s_made			= NULL;
				static u32				s_made_frame	= u32(-1);
				CActorHitShake* shake = static_cast<CActorHitShake*>(Cameras().GetCamEffector(eCEActorHitShake));
				if (!shake && s_made_frame == Device.dwFrame)	shake = s_made;
				if (!shake)
				{
					shake			= xr_new<CActorHitShake>();
					Cameras().AddCamEffector(shake);
					s_made			= shake;
					s_made_frame	= Device.dwFrame;
				}
				shake->Add			(_min(1.f, lost / HIT_SHAKE_FULL));
			}
		}
	}else
	{
		m_bWasBackStabbed			= false;
		if (HDS.hit_type == ALife::eHitTypeWound_2 && Check_for_BackStab_Bone(HDS.bone()))
		{
			// convert impulse into local coordinate system
			Fmatrix					mInvXForm;
			mInvXForm.invert		(XFORM());
			Fvector					vLocalDir;
			mInvXForm.transform_dir	(vLocalDir,HDS.dir);
			vLocalDir.invert		();

			Fvector a				= {0,0,1};
			float res				= a.dotproduct(vLocalDir);
			if (res < -0.707)
			{
				game_PlayerState* ps = Game().GetPlayerByGameID(ID());
				
				if (!ps || !ps->testFlag(GAME_PLAYER_FLAG_INVINCIBLE))						
					m_bWasBackStabbed = true;
			}
		};
		
		float hit_power				= 0.0f;

		if (m_bWasBackStabbed) 
			hit_power				= (HDS.damage() == 0) ? 0 : 100000.0f;
		else 
			hit_power				= HitArtefactsOnBelt(HDS.damage(), HDS.hit_type);

		HDS.power					= hit_power;
		HDS.add_wound				= true;
		inherited::Hit				(&HDS);

		if(OnServer() && !g_Alive() && HDS.hit_type==ALife::eHitTypeExplosion)
		{
			game_PlayerState* ps							= Game().GetPlayerByGameID(ID());
			Game().m_WeaponUsageStatistic->OnExplosionKill	(ps, HDS);
		}
	}
}

void CActor::HitMark	(float P, 
						 Fvector dir,			
						 CObject* who, 
						 s16 element, 
						 Fvector position_in_bone_space, 
						 float impulse,  
						 ALife::EHitType hit_type)
{
	// hit marker
	if ( (hit_type==ALife::eHitTypeFireWound||hit_type==ALife::eHitTypeWound_2) && g_Alive() && Local() && /*(this!=who) && */(Level().CurrentEntity()==this) )	
	{
		HUD().HitMarked( 0, P, dir );

		CEffectorCam* ce = Cameras().GetCamEffector((ECamEffectorType)effFireHit);
		if( ce ) return;

		int id						= -1;
		Fvector						cam_pos,cam_dir,cam_norm;
		cam_Active()->Get			(cam_pos,cam_dir,cam_norm);
		cam_dir.normalize_safe		();
		dir.normalize_safe			();

		float ang_diff				= angle_difference	(cam_dir.getH(), dir.getH());
		Fvector						cp;
		cp.crossproduct				(cam_dir,dir);
		bool bUp					=(cp.y>0.0f);

		Fvector cross;
		cross.crossproduct			(cam_dir, dir);
		VERIFY						(ang_diff>=0.0f && ang_diff<=PI);

		float _s1 = PI_DIV_8;
		float _s2 = _s1 + PI_DIV_4;
		float _s3 = _s2 + PI_DIV_4;
		float _s4 = _s3 + PI_DIV_4;

		if ( ang_diff <= _s1 )
		{
			id = 2;
		}
		else if ( ang_diff > _s1 && ang_diff <= _s2 )
		{
			id = (bUp)?5:7;
		}
		else if ( ang_diff > _s2 && ang_diff <= _s3 )
		{
			id = (bUp)?3:1;
		}
		else if ( ang_diff > _s3 && ang_diff <= _s4 )
		{
			id = (bUp)?4:6;
		}
		else if( ang_diff > _s4 )
		{
			id = 0;
		}
		else
		{
			VERIFY(0);
		}

		string64 sect_name;
		xr_sprintf( sect_name, "effector_fire_hit_%d", id );
		AddEffector( this, effFireHit, sect_name, P * 0.001f );

	}//if hit_type
}

void CActor::HitSignal(float perc, Fvector& vLocalDir, CObject* who, s16 element)
{
	if (g_Alive()) 
	{

		// check damage bone
		Fvector D;
		XFORM().transform_dir(D,vLocalDir);

		float	yaw, pitch;
		D.getHP(yaw,pitch);
		IRenderVisual *pV = Visual();
		IKinematicsAnimated *tpKinematics = smart_cast<IKinematicsAnimated*>(pV);
		IKinematics *pK = smart_cast<IKinematics*>(pV);
		VERIFY(tpKinematics);
#pragma todo("Dima to Dima : forward-back bone impulse direction has been determined incorrectly!")
		MotionID motion_ID = m_anims->m_normal.m_damage[iFloor(pK->LL_GetBoneInstance(element).get_param(1) + (angle_difference(r_model_yaw + r_model_yaw_delta,yaw) <= PI_DIV_2 ? 0 : 1))];
		float power_factor = perc/100.f; clamp(power_factor,0.f,1.f);
		VERIFY(motion_ID.valid());
		tpKinematics->PlayFX(motion_ID,power_factor);
	}
}
void start_tutorial(LPCSTR name);
void CActor::Die	(CObject* who)
{
#ifdef DEBUG
	Msg("--- Actor [%s] dies !", this->Name());
#endif // #ifdef DEBUG
	inherited::Die		(who);

	if (OnServer())
	{	
		xr_vector<CInventorySlot>::iterator I = inventory().m_slots.begin();
		xr_vector<CInventorySlot>::iterator E = inventory().m_slots.end();


		for (u32 slot_idx=0 ; I != E; ++I,++slot_idx)
		{
			if (slot_idx == inventory().GetActiveSlot()) 
			{
				if((*I).m_pIItem)
				{
					// ...but never the hud-only gesture phantom (the 3D PDA animator, an eat/medkit
					// animator, the quick kick). Death drops whatever is in the active slot, and a
					// phantom carries a HUD visual with no physics shapes at all, so building a shell
					// for it yields a NaN box: "_valid( c )" in CPhysicsShellHolder::correct_spawn_pos
					// on dev_pda_hud. It is not an inventory item either -- see g_PerformDrop, which
					// refuses the same thing for the DROP key. Leaving it in the inventory is safe: the
					// script binder owns it and the corpse is the end of the session anyway.
					if (IsGameTypeSingle() && !IsGesturePhantom((*I).m_pIItem))
						(*I).m_pIItem->SetDropManual(TRUE);
					else
					{
						//This logic we do on a server site
						/*
						if ((*I).m_pIItem->object().CLS_ID != CLSID_OBJECT_W_KNIFE)
						{
							(*I).m_pIItem->SetDropManual(TRUE);
						}*/							
					}
				};
			continue;
			}
			else
			{
				CCustomOutfit *pOutfit = smart_cast<CCustomOutfit *> ((*I).m_pIItem);
				if (pOutfit) continue;
			};
			if((*I).m_pIItem) 
				inventory().Ruck((*I).m_pIItem);
		};


		///!!! ������ �����
		TIItemContainer &l_blist = inventory().m_belt;
		while (!l_blist.empty())	
			inventory().Ruck(l_blist.front());

		if (!IsGameTypeSingle())
		{
			//if we are on server and actor has PDA - destroy PDA
			TIItemContainer &l_rlist	= inventory().m_ruck;
			for(TIItemContainer::iterator l_it = l_rlist.begin(); l_rlist.end() != l_it; ++l_it)
			{
				if (GameID() == eGameIDArtefactHunt)
				{
					CArtefact* pArtefact = smart_cast<CArtefact*> (*l_it);
					if (pArtefact)
					{
						(*l_it)->SetDropManual(TRUE);
						continue;
					};
				};

				if ((*l_it)->object().CLS_ID == CLSID_OBJECT_PLAYERS_BAG)
				{
					(*l_it)->SetDropManual(TRUE);
					continue;
				};
			};
		};
	};

	death_cam_Capture		();		// before cam_Set: reads the first-eye look the actor died with
	cam_Set					(eacFreeLook);
	mstate_wishful	&=		~mcAnyMove;
	mstate_real		&=		~mcAnyMove;

	if(!g_dedicated_server)
	{
		::Sound->play_at_pos	(sndDie[Random.randI(SND_DIE_COUNT)],this,Position());

		m_HeavyBreathSnd.stop	();
		m_BloodSnd.stop			();		
		m_DangerSnd.stop		();		
	}

	if(IsGameTypeSingle())
	{
		// A first-person death closes the eyes first: the "game over" screen comes up only once the
		// screen has gone black (death_cam_UpdateGameOver)
		if (m_death_eyes_enabled && m_death_cam_valid && Level().CurrentEntity() == this)
			m_death_game_over_pending = true;
		else
			start_tutorial	("game_over");
	}
	xr_delete				(m_sndShockEffector);
}

void	CActor::SwitchOutBorder(bool new_border_state)
{
	if(new_border_state)
	{
		callback(GameObject::eExitLevelBorder)(lua_game_object());
	}
	else 
	{
//.		Msg("enter level border");
		callback(GameObject::eEnterLevelBorder)(lua_game_object());
	}
	m_bOutBorder=new_border_state;
}

void CActor::g_Physics			(Fvector& _accel, float jump, float dt)
{
	// Correct accel
	Fvector		accel;
	accel.set					(_accel);
	m_hit_slowmo				-=	dt;
	if(m_hit_slowmo<0)			m_hit_slowmo = 0.f;

	accel.mul					(1.f-m_hit_slowmo);
	
	if(g_Alive())
	{
	if(mstate_real&mcClimb&&!cameras[eacFirstEye]->bClampYaw)accel.set(0.f,0.f,0.f);
	character_physics_support()->movement()->Calculate			(accel,cameras[cam_active]->vDirection,0,jump,dt,false);
	bool new_border_state=character_physics_support()->movement()->isOutBorder();
	if(m_bOutBorder!=new_border_state && Level().CurrentControlEntity() == this)
	{
		SwitchOutBorder(new_border_state);
	}
	character_physics_support()->movement()->GetPosition		(Position());
	character_physics_support()->movement()->bSleep				=false;
	}

	if (Local() && g_Alive()) {
		if (character_physics_support()->movement()->gcontact_Was)
			Cameras().AddCamEffector		(xr_new<CEffectorFall> (character_physics_support()->movement()->gcontact_Power));
		if (!fis_zero(character_physics_support()->movement()->gcontact_HealthLost))	{
			const ICollisionDamageInfo* di=character_physics_support()->movement()->CollisionDamageInfo();
			Fvector hdir;di->HitDir(hdir);
			SetHitInfo(this, NULL, 0, Fvector().set(0, 0, 0), hdir);
			//				Hit	(m_PhysicMovementControl->gcontact_HealthLost,hdir,di->DamageInitiator(),m_PhysicMovementControl->ContactBone(),di->HitPos(),0.f,ALife::eHitTypeStrike);//s16(6 + 2*::Random.randI(0,2))
			if (Level().CurrentControlEntity() == this)
			{
				SHit HDS = SHit(character_physics_support()->movement()->gcontact_HealthLost,0.0f,hdir,di->DamageInitiator(),
					character_physics_support()->movement()->ContactBone(),di->HitPos(),0.f,di->HitType());
//				Hit(&HDS);

				NET_Packet	l_P;
				HDS.GenHeader(GE_HIT, ID());
				HDS.whoID = di->DamageInitiator()->ID();
				HDS.weaponID = di->DamageInitiator()->ID();
				HDS.Write_Packet(l_P);

				u_EventSend	(l_P);
			}
		}
	}
}
float g_fov = 75.0f;

extern void gwr_update_burning(CActor* actor);		// ActorInput.cpp

// GS fov_factor (ActorUtils.pas UpdateFOV): the section of the item in hand scales the WORLD fov --
// the weapon's, or the active detector's when the hands are otherwise empty. Absent = 1.0. This is
// what makes raising the PDA (or a detector, or a particular weapon) change the view in Gunslinger:
// the key simply lives on those sections.
float CActor::gwr_ItemFovFactor()
{
	CInventoryItem* it = inventory().ActiveItem();
	if (!it)
	{
		PIItem det = inventory().ItemFromSlot(DETECTOR_SLOT);
		if (!det)	return 1.f;
		it = det;
	}
	const shared_str& sect = it->object().cNameSect();
	if (!sect.size())	return 1.f;
	float f = READ_IF_EXISTS(pSettings, r_float, *sect, "fov_factor", 1.f);
	clamp(f, 0.1f, 4.f);
	return f;
}

float CActor::currentFOV()
{
	// every branch below works from this, not from g_fov itself -- including the ones that return the
	// base outright, which is where the item's own factor has to bite
	const float g_fov = ::g_fov * gwr_ItemFovFactor();
	if (!psHUD_Flags.is(HUD_WEAPON|HUD_WEAPON_RT|HUD_WEAPON_RT2))
		return g_fov;

	CWeapon* pWeapon = smart_cast<CWeapon*>(inventory().ActiveItem());

	if (eacFirstEye != cam_active || !pWeapon)
		return g_fov;

	// 3D PiP lensed scope: keep the WORLD FOV at base -- all magnification lives in the scope lens itself
	// (the double-rendered $user$scope). Zooming the main view too would double-zoom and defeat the PiP.
	// A collimator is 1x by definition, so it must not zoom the world either (scope_zoom_factor is moot).
	// IsLensedScopeCfg, not IsLensedScope: with the 3D lens switched off the magnification comes from
	// ComputeLensFrame overriding the FOV at full aim (GS does the same), so the vanilla
	// scope_zoom_factor path must stay out of the way here in BOTH modes -- otherwise the last frame
	// of the aim-in ramp briefly shows the stock zoom before the override takes over.
	if (pWeapon->IsLensedScopeCfg() || pWeapon->IsCollimatorScope())
	{
		// ...but not by standing still: GS's lensed scope sections all carry scope_zoom_factor 1.02, so
		// the world narrows by two per cent as the weapon comes up. Returning the base outright made
		// shouldering a scoped weapon change nothing at all, while iron sights still moved. The scope's
		// own factor stays out of it -- that magnification belongs to the lens. CWeapon::AimBaseFOV is
		// where that target lives, shared with the alter (backup) sight so the two never disagree.
		float f = pWeapon->GetZoomRotationFactor();
		clamp(f, 0.f, 1.f);
		return g_fov + (pWeapon->AimBaseFOV() - g_fov) * f;
	}

	// Aiming the GL (grenade mode) zooms the world like the iron sights do: CWeaponMagazinedWGrenade::
	// CurrentZoomFactor hands out the iron-sight factor in that mode, and GS keeps exactly that (its
	// CWeapon__OnZoomIn, WeaponEvents.pas:1917, only swaps in gl_zoom_factor when a section has one).
	// There used to be an early "return g_fov" here, so the launcher's sight never zoomed at all. The
	// scope cannot leak in: IsLensedScopeCfg, IsCollimatorScope and ZoomTexture all read false in grenade
	// mode, so this falls through to the iron-sight ramp at the bottom.

	// PDA held up. GS keeps the world fov on its own key (ActorUtils.pas UpdateFOV multiplies the base
	// by the item section's fov_factor) -- a constant that would snap the view the moment the phantom is
	// drawn, so ours rides the SAME aim factor the hud fov does and the world pushes in together with the
	// screen coming to the face. fov_zoom_factor sits in the PDA HUD section next to hud_fov/hud_fov_aim;
	// missing or 1.0 leaves the world exactly where it was. NB our hud fov is a FRACTION of this, so the
	// PDA model narrows by the same factor on top of hud_fov_aim -- re-tune that key if it should not.
	if (pWeapon->UsesPdaCursorAnims())
	{
		float k = READ_IF_EXISTS(pSettings, r_float, pWeapon->HudSection().c_str(), "fov_zoom_factor", 1.f);
		clamp(k, 0.3f, 2.f);
		if (fsimilar(k, 1.f))	return g_fov;
		float f = pWeapon->GetZoomRotationFactor();
		clamp(f, 0.f, 1.f);
		return g_fov + (g_fov * k - g_fov) * f;
	}

	if (pWeapon->ZoomTexture())
	{
		// Scoped weapons: the magnification used to arrive in one frame together with the scope
		// picture. Both now ease in over the same short ramp (CWeapon::ScopeFadeFactor, the tail of
		// the aim rotation), so the view grows into the optic instead of jumping into it. At the end
		// of the rotation the value is exactly the old one, and aim-OUT is untouched.
		// The optic's magnification is SPLIT -- the eyepiece resamples its share and the camera renders
		// the rest, so the world outside the scope narrows only part of the way and the picture inside
		// is stretched that much less.
		const float k = pWeapon->ScopeFadeFactor();
		if (k <= 0.f)	return g_fov;
		{
			const float cam_fov = pWeapon->Scope2DCameraFOV();
			if (cam_fov > 0.f)	return g_fov + (cam_fov - g_fov) * k;
			// ...and if the eyepiece is taking no share at all (binoculars, or an optic too weak to
			// split), fall through: the world gets the whole zoom, exactly as it did before the split
			// existed. Returning the base fov here left the binoculars with no magnification whatever.
		}
		const float zoomed = CWeapon::ZoomFactorFOV(pWeapon->GetZoomFactor(), g_fov);
		return g_fov + (zoomed - g_fov) * k;
	}

	// iron sights: ease the FOV with the aim-in/out rotation (m_fZoomRotationFactor
	// ramps over zoom_rotate_time) so it tracks the weapon rotating into aim instead
	// of snapping the FOV the instant IsZoomed() flips (Gunslinger-style smooth ADS).
	float f = pWeapon->GetZoomRotationFactor();
	clamp(f, 0.f, 1.f);
	if (f <= 0.f)
		return g_fov;
	// relative to the player's fov, not an absolute angle -- see CWeapon::ZoomFactorFOV
	float target = CWeapon::ZoomFactorFOV(pWeapon->CurrentZoomFactor(), g_fov);
	return g_fov + (target - g_fov) * f;
}

// The medicine intoxication's eased strength (0..1), set in UpdateCL below; the drunk camera sway reads it
// (CActorCondition::GetAlcoholEffector) so intoxication also sways like 0.15 of alcohol at full power.
float g_intox_fx_level = 0.f;

// The fatigue and injury pulse (the stamina vignette, the red edges): the intoxication DOF pulse's shape
// -- a short quintic ease in ending at the peak, a longer one out, then a rest -- its period sliding from
// period_slow as the effect just shows to period_fast at level 1. Advances phase, low-passes the shape into
// pulse (a frame-time hitch never shows as a step); both reset while the level is 0. Returns pulse, 0..1.
// LENS DROPLETS, the bleeding's and the rain's alike (the shader tints only the blood). Each one shows up over its
// look's fade_in and fades out over its fade_out, all the while running LD_TRAVEL along the outline of a big
// ellipse standing on the middle of the screen's bottom edge (LD_RX wide, LD_RY high, in screen uv) -- down and
// away from the middle (flat across the top, steeper down the sides), tipped LD_DOWN towards straight down,
// gathering speed. WHEN they come is the caller's: the blood's on the pulse's beats, the rain's evenly. WHERE,
// HOW BIG and HOW LONG are the caller's too (SLensDropletLook):
//  - the BLOOD lands in the band AROUND that bottom ellipse: the top of the screen and down its sides, never in
//    the middle, thicker the further out (blood running off the brows); 128..192 px at 1080p, 3 s to fade;
//  - the RAIN lands INSIDE an ellipse hung from the middle of the top edge (the whole width, down to RY):
//    the upper middle of the view, thinning out towards its rim; half the size, half the fade.
struct SLensDropletLook
{
	float	size_min, size_max;		// diameter, share of the screen height
	float	fade_in, fade_out;		// seconds to show up, then to fade out (its whole life)
	// where they land: an ellipse centred at (cx, cy) in screen uv with half-axes rx, ry -- OUTSIDE it (fuller
	// the further out, full at soft of its radii past the rim) or INSIDE it (full up to soft of its radii short
	// of the rim, none past it); tried over y in 0..y_max
	float	cx, cy, rx, ry, soft, y_max;
	bool	inside;
	float	life	() const	{ return fade_in + fade_out; }
};
static const SLensDropletLook	LD_BLOOD	= { 128.f / 1080.f, 192.f / 1080.f, 0.25f, 3.f,		0.5f, 1.f, 0.5f, 0.8f, 0.2f, 0.85f, false };
static const SLensDropletLook	LD_RAIN		= { 128.f / 1080.f, 192.f / 1080.f, 0.25f, 1.5f,	0.5f, 0.f, 0.5f, 0.7f, 0.25f, 0.7f, true };	// was 64..96: doubled
static const float	LD_RX			= 0.5f;				// the ellipse the run follows: half-width (screen uv)...
static const float	LD_RY			= 0.8f;				// ...and height up from the bottom edge
static const float	LD_TRAVEL		= 0.055f;			// how far one runs over its life, share of the height
static const float	LD_DOWN			= 0.6f;				// how much the run is tipped towards straight down
struct SLensDroplet	{ float x, y, dx, dy, size, age; bool flip, live; };

// a new droplet in d: false if no place turned up this time (try again next frame)
static bool lens_droplet_spawn(SLensDroplet& d, const SLensDropletLook& look)
{
	const float	aspect	= Device.dwWidth ? float(Device.dwHeight) / float(Device.dwWidth) : 9.f / 16.f;	// h / w
	// a place: tried at random over the screen's upper part, kept by where it falls against the look's ellipse
	// (a soft edge, not a line)
	float x = 0.f, y = 0.f;
	bool found = false;
	for (int k = 0; k < 16 && !found; ++k)
	{
		x = ::Random.randF(0.f, 1.f);
		y = ::Random.randF(0.f, look.y_max);
		const float	ex	= (x - look.cx) / look.rx, ey = (y - look.cy) / look.ry;
		const float	r	= _sqrt(ex * ex + ey * ey);
		float		e	= look.inside ? (1.f - r) / look.soft : (r - 1.f) / look.soft;
		clamp		(e, 0.f, 1.f);
		found = ::Random.randF(0.f, 1.f) < e * e * (3.f - 2.f * e);
	}
	if (!found)	return false;
	// its run: the ellipse's tangent here (worked out in height units, so it is round on any screen), the
	// branch heading down and away from the middle, tipped towards straight down
	const float	hx	= (x - 0.5f) / aspect, hy = y - 1.f;
	const float	rx	= LD_RX / aspect, ry = LD_RY;
	const float	nx	= hx / (rx * rx), ny = hy / (ry * ry);
	float		tx	= (hx < 0.f) ? ny : -ny;
	float		ty	= (hx < 0.f) ? -nx : nx;
	ty			+= LD_DOWN * _sqrt(tx * tx + ty * ty);
	const float	tl	= _sqrt(tx * tx + ty * ty);
	d.x		= x;
	d.y		= y;
	d.dx	= (tl > EPS) ? tx / tl * aspect : 0.f;		// back to uv across
	d.dy	= (tl > EPS) ? ty / tl : 1.f;
	d.size	= ::Random.randF(look.size_min, look.size_max);
	d.age	= 0.f;
	d.flip	= ::Random.randI(2) != 0;
	d.live	= true;
	return true;
}

// ages d by a frame and writes it for the shader (pp_droplets: centre, signed radius, opacity -- negative for
// rain); an empty slot writes zeros
static void lens_droplet_step(SLensDroplet& d, const SLensDropletLook& look, Fvector4& out, bool rain)
{
	if (d.live)
	{
		d.age += Device.fTimeDelta;
		if (d.age >= look.life())	d.live = false;
	}
	if (!d.live)	{ out.set(0.f, 0.f, 0.f, 0.f); return; }
	const float	t		= _min(1.f, d.age / look.life());
	float		in		= d.age / look.fade_in;
	float		out_	= (look.life() - d.age) / look.fade_out;
	clamp		(in, 0.f, 1.f);
	clamp		(out_, 0.f, 1.f);
	const float	alpha	= in * in * (3.f - 2.f * in) * out_ * out_ * (3.f - 2.f * out_);
	const float	run		= LD_TRAVEL * t * _sqrt(t);		// gathering speed
	out.set		(d.x + d.dx * run, d.y + d.dy * run, (d.flip ? -0.5f : 0.5f) * d.size, rain ? -alpha : alpha);
}

static float pp_pulse_update(float& phase, float& pulse, float level, float period_slow, float period_fast)
{
	const float		PULSE_PEAK	= 0.18f;	// share of the period where the pulse peaks
	const float		PULSE_IN	= 0.13f;	// share of the period to come in, ending at the peak
	const float		PULSE_OUT	= 0.26f;	// ...and to go back out after it
	if (level <= 0.f)	{ phase = 0.f; pulse = 0.f; return 0.f; }
	phase += Device.fTimeDelta / (period_slow + (period_fast - period_slow) * level);
	phase -= floorf(phase);
	auto ease = [](float x) { clamp(x, 0.f, 1.f); return x * x * x * (x * (x * 6.f - 15.f) + 10.f); };
	float raw = 0.f;
	if (phase >= PULSE_PEAK - PULSE_IN && phase < PULSE_PEAK)
		raw = ease((phase - (PULSE_PEAK - PULSE_IN)) / PULSE_IN);
	else if (phase >= PULSE_PEAK && phase < PULSE_PEAK + PULSE_OUT)
		raw = 1.f - ease((phase - PULSE_PEAK) / PULSE_OUT);
	pulse += (raw - pulse) * _min(1.f, Device.fTimeDelta * 12.f);
	return pulse;
}

// GS IsTacticHudInstalled: the actor's suit carries an upgrade with nearest_enemies_show_dist (GS: the tactical
// helmet's "infrared scanner"). It brings the interface back on master and the minimap from veteran up.
bool gwr_tactical_hud()
{
	if (!g_pGameLevel || !IsGameTypeSingle())	return false;
	CActor* a = smart_cast<CActor*>(Level().CurrentEntity());
	if (!a || !a->g_Alive())					return false;
	CCustomOutfit* o = a->GetOutfit();
	return o && o->TacticalHud();
}

// The scanner's range (the same key): enemies this close to the actor are on the minimap and the PDA map without
// being seen -- in the dark, behind cover (CRelationMapLocation::Update). 0: no scanner.
float gwr_tactical_scan_dist()
{
	if (!gwr_tactical_hud())	return 0.f;
	return float(smart_cast<CActor*>(Level().CurrentEntity())->GetOutfit()->TacticalScanDist());
}

// A tritium reticle's light sensor (collimator_mark_auto_illum, scope_reticle_auto_illum): lit all the time, but only
// seen when the light is low. It reads the frame's average brightness, measured every 5 s
// (IGame_Persistent::frame_luminance) -- the actor's own lighting jumped about with the hemi's patchiness -- and the
// glow eases toward what it asks for over illum.z seconds. Where the renderer has no frame measure, the actor's
// lighting (his ROS -- the same figure the AI sees him by), eased as the eye adapts over ~1.3 s, so the glow neither
// flickers in the dappled shade nor snaps on in a doorway -- nor dies in the flash of a lightning bolt at night (at
// 0.7 s it did). illum: x = no glow at this brightness and above, y = full at this and below. Each user keeps its
// own state: a collimator and an optic on one gun ease apart.
struct reticle_sensor_state
{
	float	lum		= 0.f;
	float	glow	= -1.f;
};

static const float R1_SENSOR_LUM_SCALE = 4.f;	// the actor's lighting on R1, to R2's scale (below; 2 still lit it in fair light)

static float reticle_sensor_glow(IRender_ObjectSpecific* ros, const Fvector& illum, reticle_sensor_state& st)
{
	float lum = g_pGamePersistent->frame_luminance;
	if (lum < 0.f)
	{
		st.lum	+= ((ros ? ros->get_luminocity() : 0.f) - st.lum) * _min(1.f, Device.fTimeDelta * 0.75f);
		lum		= st.lum;
		// R1's static lighting gives the actor a far lower figure than R2 does in the same light (about a quarter, by
		// eye), so the glow came on already under a bright overcast. Scaled up, the thresholds in the configs (tuned on the tonemapped
		// renderers) mean about the same light on every renderer.
		if (::Render->get_generation() == IRender_interface::GENERATION_R1)
			lum	*= R1_SENSOR_LUM_SCALE;
	}
	float target	= (illum.x - lum) / _max(illum.x - illum.y, EPS);
	clamp(target, 0.f, 1.f);
	if (st.glow < 0.f || illum.z <= EPS)	st.glow = target;
	else	st.glow += (target - st.glow) * _min(1.f, Device.fTimeDelta / illum.z);
	return st.glow;
}

void CActor::UpdateCL	()
{
	death_cam_UpdateGameOver		();
	UpdateInventoryOwner			(Device.dwTimeDelta);
	UpdateWeaponLowered				();
	if (Level().CurrentControlEntity() == this)
	{
		extern void gwr_refresh_hud_lock();
		gwr_refresh_hud_lock		();		// the master interface lock follows the suit (gwr_tactical_hud)
	}

	// Actor self-shadow suppression, decided in ONE place and read by the renderer through
	// IGame_Persistent (it cannot see game state itself). Two cases, both of them "the actor is not a
	// man standing there right now": a cutscene owns the camera and poses him by script
	// (level.disable_input, which every xr_effects cutscene goes through), and a conversation -- the
	// intro's "osoznanie" talk window is one, and it does NOT disable input, which is why keying on
	// that alone still left the shadow in frame there.
	{
		extern bool g_bDisableAllInput;
		// A cutscene (input disabled by xr_effects) and the intro's "osoznanie" conversation -- NOT
		// ordinary dialogue, where the shadow is wanted. The osoznanie flag lives on the PARTNER, the
		// same test UITalkWnd uses to switch the window into that mode.
		CInventoryOwner* partner = GetTalkPartner();
		const bool osoznanie = IsTalking() && partner && partner->NeedOsoznanieMode();

		// ...and hold it a little past the end. The osoznanie window closes a few frames BEFORE the
		// script disables input for what follows, and the shadow popped into view in that gap.
		if (g_bDisableAllInput || osoznanie)
			m_dwShadowSuppressUntil = Device.dwTimeGlobal + 500;

		if (g_pGamePersistent)
			g_pGamePersistent->m_bSuppressActorShadow = (Device.dwTimeGlobal < m_dwShadowSuppressUntil);
	}
	// First-person legs: rebuild/repose the second body copy. Drawing it is the renderer's call,
	// through IGame_Persistent::RenderFirstPersonLegs -- see player_legs.cpp.
	m_legs_controller.update		(this);

	gwr_update_burning				(this);		// burn wound drains: fast while beating it out, slow otherwise

	// GS bayonet stab: land the melee hit at the scheduled mark (the ak74_bayonet plays on the weapon's own hud)
	if (m_dwBayonetHitTm && Device.dwTimeGlobal >= m_dwBayonetHitTm)
	{
		m_dwBayonetHitTm = 0;
		QuickKickHit();
	}

	UpdateControllerSuicide();

	// Feed the exo HUD-screen shader constants (m_actor_params) consumed by the render binder
	// (model_exohealth / model_exoscreen). .y = outfit condition drives the screen color.
	if (g_pGamePersistent)
	{
		CCustomOutfit*	outfit		= GetOutfit();
		PIItem			active_item	= inventory().ActiveItem();
		g_pGamePersistent->hud_actor_params.set(
			conditions().GetHealth(),
			outfit		? outfit->GetCondition()		: -1.f,
			active_item	? active_item->GetCondition()	: -1.f,
			1.f);

		// Feed the 3D PiP scope lens constants (m_hud_params) consumed by model_scope_lense.ps.
		// Lens alpha = min(aim_factor, lens_visibility): fades in with aim, hidden otherwise -> Gunslinger
		// GetZoomLensVisibilityFactor (lens shown only while aiming through a lensed scope).
		// Lens output alpha = min(m_hud_params.y, m_hud_params.w) with aref(true,0) discard -> the lens only
		// renders while aiming (GS binder_cur_zoom_factor: y=aim factor). When not aiming aim=0 -> alpha 0 ->
		// discarded -> lens not drawn at all (the see-through refraction is killed separately by dropping
		// distort() from the models_zoom blender).
		float	aspect	= Device.dwWidth ? (float)Device.dwHeight / (float)Device.dwWidth : 0.75f;
		CWeapon* wpn	= smart_cast<CWeapon*>(active_item);
		// An optic's tritium reticle (CWeapon::ScopeReticleAutoIllum, the Kashtan's): its glow from the light sensor,
		// for the lens (m_zoom_deviation.z below, model_scope_lense_lerp) and the 2D picture (ApplyScopeIllumUI)
		bool scope_reticle_auto = false;
		if (wpn)
		{
			Fvector si;
			scope_reticle_auto	= wpn->ScopeReticleAutoIllum(si);
			static reticle_sensor_state s_scope;
			wpn->SetScopeReticleGlow(scope_reticle_auto ? reticle_sensor_glow(renderable_ROS(), si, s_scope) : 0.f);
		}
		// ...the lens-off prism mode too (CWeapon::IsScopePrismCfg): its lens draws the reticle, and the shader
		// shows the lens only while aim * visibility is above zero, as the 3D lens does
		if (wpn && (wpn->IsLensedScope() || wpn->IsScopePrismCfg()))
		{
			float	aim		= wpn->GetInertionAimFactor();		// 0..1 ADS ramp; 0 when not aiming
			// GS multi-scope: chromatic aberration is per-scope; read from the active scope section, weapon fallback.
			shared_str asc = wpn->GetCurrentScopeSection();
			float	abber	= (asc.size() && pSettings->line_exist(*asc, "scope_abberation"))
							? pSettings->r_float(*asc, "scope_abberation")
							: READ_IF_EXISTS(pSettings, r_float, wpn->cNameSect(), "scope_abberation", 0.f);
			// read live, so an upgrade cannot be baked in at install time: ask the installed upgrade
			// sections the way GS's own upgrade pass does (the gauss's zoom / zoom_speed nodes tune it)
			abber	= wpn->upgraded_float("scope_abberation", abber);
			// .w = GS lens visibility (collimator.pas GetZoomLensVisibilityFactor): 0 in the alter pose,
			// cross-fading with the switch, so the ELCAN's lens goes dark when the eye moves to its
			// backup 1x sight. Shader alpha = min(aim, this) -> 0 discards the lens quad entirely.
			// .x: the lens-off prism mode's eyepiece zoom over the world's (CWeapon::ScopePrismLensZoom) -- the lens
			// shaders read .x only in that mode, and resample the frame by it about the screen's centre
			g_pGamePersistent->hud_scope_params.set(wpn->IsScopePrismCfg() ? wpn->ScopePrismLensZoom() : aspect, aim, abber, wpn->LensVisibility());
			g_pGamePersistent->hud_lens_true_power = wpn->LensTruePower() ? 1.f : 0.f;
			// GS scope illumination -> m_zoom_deviation.z = brightness, .w = jitter (used by the NV lens shader
			// model_scope_lense_night). Day scopes ignore .z/.w and use the reticle-glow bones instead.
			// ...a tritium reticle: the sensor's glow, 0..1, the lerp lens's mix of its unlit and lit halves
			if (scope_reticle_auto)
				g_pGamePersistent->hud_zoom_deviation.set(0.f, 0.f, wpn->ScopeReticleGlow(), 0.f);
			else
				g_pGamePersistent->hud_zoom_deviation.set(0.f, 0.f, wpn->ScopeIllumValue(), wpn->ScopeIllumJitter());
		}
		else
		{
			g_pGamePersistent->hud_scope_params.set(aspect, 0.f, 0.f, 0.f);
			g_pGamePersistent->hud_lens_true_power = 0.f;
			// A 2D night scope has no lens shader to take the brightness -- its tint is a full-screen PPE whose
			// green gain is a u32 colour, clamped at 1.0 from the lowest step up, so the brightness keys only
			// changed the noise. Hand the pp pass what the step means instead: .z = a gain for the picture
			// inside the eyepiece mask (x1 at the bottom step), .w = the gauss lens tint (its lens formula).
			if (wpn && wpn->ScopeNV2DOn())
				// .x = chained with the suit's NV: the goggles' grading then covers the whole screen and the mask
				// only bounds the scope's gain (x/y are the lens sway, read on lens frames only -- none in 2D)
			{
				if (wpn->ScopeNVChain())
					// chained with the suit's NV: the pp pass draws the 3D lens's own night picture inside the
					// eyepiece (postprocess.ps pp_nv_chain_lens) -- it wants the scope's brightness itself, as the
					// lens shader gets it, and which lens formula (the gauss's lift or the NV lens)
					g_pGamePersistent->hud_zoom_deviation.set(1.f, 0.f, wpn->ScopeIllumValue(), wpn->ScopeNV2DIsLensTint() ? 1.f : 0.f);
				else
					g_pGamePersistent->hud_zoom_deviation.set(0.f, 0.f, wpn->ScopeNV2DGain(), wpn->ScopeNV2DLensTint());
			}
			else
				g_pGamePersistent->hud_zoom_deviation.set(0.f, 0.f, 0.f, 0.f);
		}

		// The collimator glass's coating (m_collim_tint): /256 so collimator_tint 128 is exactly the
		// shader's neutral 0.5. Only the held weapon's HUD glass draws the tint pass at all.
		if (wpn)
		{
			Fvector tint = wpn->CollimatorTint();
			g_pGamePersistent->hud_collim_tint.set(tint.x / 256.f, tint.y / 256.f, tint.z / 256.f, 0.5f);
			g_pGamePersistent->hud_collim_reflect = wpn->CollimatorReflect();
			g_pGamePersistent->hud_collim_reflect_ind = wpn->CollimatorReflectIndirect();
			g_pGamePersistent->hud_collim_reflect_shape = wpn->CollimatorReflectShape();
			g_pGamePersistent->hud_collim_cube = wpn->CollimatorCube();
			g_pGamePersistent->hud_collim_spec = wpn->CollimatorSpecular();
			const Fvector spec_col = wpn->CollimatorSpecularColor();
			g_pGamePersistent->hud_collim_spec_color.set(spec_col.x, spec_col.y, spec_col.z, wpn->CollimatorSpecularWorld());
			wpn->OpticGlints(g_pGamePersistent->hud_optic_glints);
			// .y: the model's reticle, off while the glass draws one itself
			shared_str mark = wpn->CollimatorMarkTexture();
			// .z: a sight's front aperture (crosshair_contur), off on a prism -- its field stop is the aperture
			// ...its alpha times the reticle's power: an emission's glitch, the sight's wear (CollimatorPower)
			g_pGamePersistent->hud_collim_glass.set(wpn->CollimatorGlassStrength(), mark.size() ? 0.f : wpn->CollimatorPower(),
													(wpn->CollimatorPrism().x > 0.f) ? 0.f : 1.f, 0.f);
			g_pGamePersistent->hud_collim_mark_tex = mark;
			if (mark.size())
			{
				g_pGamePersistent->hud_collim_mark = wpn->CollimatorMarkColor();
				g_pGamePersistent->hud_collim_mark_shape = wpn->CollimatorMarkShape();

				// A tritium reticle (reticle_sensor_glow). The brightness keys may switch it by hand: off, or on
				// -- lit, or left to the light sensor (collimator_mark_auto_illum).
				Fvector illum;
				if (wpn->CollimatorMarkIllumSwitch() && !wpn->CollimatorMarkIllumOn())
					g_pGamePersistent->hud_collim_mark.set(0.f, 0.f, 0.f, g_pGamePersistent->hud_collim_mark.w);
				else if (wpn->CollimatorMarkAutoIllum(illum))
				{
					static reticle_sensor_state s_collim;
					const float s_glow	= reticle_sensor_glow(renderable_ROS(), illum, s_collim);
					g_pGamePersistent->hud_collim_mark.x *= s_glow;
					g_pGamePersistent->hud_collim_mark.y *= s_glow;
					g_pGamePersistent->hud_collim_mark.z *= s_glow;
				}
				// an emission's glitch and the sight's wear (CWeapon::UpdateCollimatorGlitch)
				const float pw	= wpn->CollimatorPower();
				g_pGamePersistent->hud_collim_mark.x *= pw;
				g_pGamePersistent->hud_collim_mark.y *= pw;
				g_pGamePersistent->hud_collim_mark.z *= pw;
			}
			else
				g_pGamePersistent->hud_collim_mark.set(0.f, 0.f, 0.f, 0.f);
			g_pGamePersistent->hud_collim_prism = wpn->CollimatorPrism();
		}
		else
		{
			g_pGamePersistent->hud_collim_tint.set(0.5f, 0.5f, 0.5f, 0.5f);
			g_pGamePersistent->hud_collim_reflect.set(0.f, 0.f, 0.f, 0.25f);
			g_pGamePersistent->hud_collim_reflect_ind.set(0.f, 0.f, 0.f, 0.f);
			g_pGamePersistent->hud_collim_spec.set(0.f, 64.f, 0.f, 0.f);
			g_pGamePersistent->hud_collim_spec_color.set(1.f, 1.f, 1.f, 0.f);
			for (u32 i = 0; i < IGame_Persistent::HUD_OPTIC_GLINTS*2; ++i)
				g_pGamePersistent->hud_optic_glints[i].set(0.f, 0.f, 0.f, 0.f);
			g_pGamePersistent->hud_collim_glass.set(1.f, 1.f, 1.f, 0.f);
			g_pGamePersistent->hud_collim_mark_tex = shared_str();
			g_pGamePersistent->hud_collim_mark.set(0.f, 0.f, 0.f, 0.f);
			g_pGamePersistent->hud_collim_prism.set(0.f, 1.f, 0.f, 0.f);
		}
		// The lens-off prism mode (CWeapon::IsScopePrismNow): the optic's eyepiece cuts the hud out like the
		// Rakurs's. Its field of view is made wider than any eyepiece can show, so the whole glass is cut and
		// no black field stop is drawn -- the eyepiece's own ring is the stop. No reticle darkening, no veil.
		// x = 171: every optic's lens works on the frame now (its share of the zoom, the curvature, the
		// aberration, night vision...), so the frame is copied for it -- render_forward's marker for
		// CaptureScopePrism (one GPU copy, no second view)
		// .z: the circle the aim's DOF leaves sharp round the glass (CWeapon::ScopePrismDofHole; the lens shaders
		// do not read .z, the collimator glass that does is not on an optic in this mode)
		if (wpn && wpn->IsScopePrismNow())
			g_pGamePersistent->hud_collim_prism.set(171.f, 1.f, wpn->ScopePrismDofHole(), 0.f);

		// ...and how much sky the glass can see to mirror: the HUD sits at the eye, so the actor's own
		// directional sky visibility is the glass's (the ROS smooths it as he walks in and out of cover)
		if (IRender_ObjectSpecific* ros = renderable_ROS())
		{
			const float* hc = ros->get_luminocity_hemi_cube();	// +x +y +z -x -y -z
			g_pGamePersistent->hud_collim_hemi_pos.set(hc[0], hc[1], hc[2], 0.f);
			g_pGamePersistent->hud_collim_hemi_neg.set(hc[3], hc[4], hc[5], 0.f);
		}
	}

	// INTOXICATION SCREEN WARP (gunsl_peredoz.script -> level.set_intox_screen_fx). A slow pulse drives it:
	// a rise, a longer fall that starts gently and gathers pace, then a rest. Every joint meets at zero
	// speed (cosine ramps), so nothing snaps -- the first, piecewise-linear version looked mechanical.
	// It swells the stretch of the outer part of the screen (an ellipse, see
	// pp_warp_uv) and breathes the world fov a touch. Nausea, not a spinning head: nothing rotates or
	// drifts. A script that stopped calling (the trip is over, a load) counts as zero after half a second.
	if (g_pGamePersistent)
	{
		extern float	g_intox_fx_power;
		extern u32		g_intox_fx_time;
		// The pulse shows mostly in the EDGES stretching; the fov only breathes along a little.
		const float		INTOX_FISHEYE		= 0.07f;	// edge pull at full power, steady part (share of the radius)
		const float		INTOX_FISHEYE_BEAT	= 0.07f;	// ...and what the pulse's peak adds on top
		const float		INTOX_PERIOD_SLOW	= 3.2f;	// seconds per pulse when it just shows...
		const float		INTOX_PERIOD_FAST	= 2.4f;	// ...and at full power
		const float		INTOX_SURGE			= 0.18f;	// share of the period: the rise
		const float		INTOX_RECOVER		= 0.50f;	// ...the fall; the rest of the period is calm
		const float		INTOX_FALL_SHAPE	= 1.4f;	// >1 = the fall lingers near the peak, then goes
		const float		INTOX_FOV_PULSE		= 0.005f;	// fov swing on a beat at full power (0.5%)
		const float		INTOX_WOBBLE		= 0.005f;	// slow wave distortion at the edges (share of the screen)
		// The colour swim moved here from the script's PPE: a PPE colour is summed with every other effector
		// and lands on the whole screen, while this one goes through the same mask -- strongest at the edges,
		// nothing in the middle. 1.0 = GS's full-screen wash; it was 0.3 while it covered everything.
		const float		INTOX_COLOUR		= 0.3f;	// was 0.6: halved once the colour started swelling with the pulse
		// ...and it swells with the pulse: between beats it is just INTOX_COLOUR, at a beat's peak this much more
		// on top (1 = twice as strong), riding the same envelope as the fisheye and the fov
		const float		INTOX_COLOUR_BEAT	= 1.0f;
		// the pulse also pulls the focus towards the reload blur (CGamePersistent::GetCurrentDof blends it in
		// over whatever owns the DOF); 1 = at the peak of a full-strength pulse it IS the reload blur
		const float		INTOX_DOF			= 0.4f;	// 1 = the full reload blur at the peak; toned down on request
		// ...on its own, SHORTER envelope around the same peak (the end of the rise): quick in, quick out,
		// instead of riding the long fall of the stretch
		const float		INTOX_DOF_IN		= 0.13f;	// share of the period to come in, ending at the peak
		const float		INTOX_DOF_OUT		= 0.26f;	// ...and to go back out after it
		static float	s_power = 0.f, s_phase = 0.f, s_beat = 0.f, s_dof = 0.f;
		const float		target = (Device.dwTimeGlobal - g_intox_fx_time < 500) ? g_intox_fx_power : 0.f;
		s_power += (target - s_power) * _min(1.f, Device.fTimeDelta * 2.f);
		if (s_power < 0.001f)	{ s_power = 0.f; s_phase = 0.f; }
		g_intox_fx_level = s_power;		// the drunk sway reads it too (CActorCondition::GetAlcoholEffector)
		const float		period = INTOX_PERIOD_SLOW + (INTOX_PERIOD_FAST - INTOX_PERIOD_SLOW) * s_power;
		s_phase += Device.fTimeDelta / period;
		s_phase -= floorf(s_phase);
		float			beat_raw = 0.f;
		if (s_phase < INTOX_SURGE)
			beat_raw = 0.5f * (1.f - cosf(PI * s_phase / INTOX_SURGE));			// eased up
		else if (s_phase < INTOX_SURGE + INTOX_RECOVER)
		{
			const float u = (s_phase - INTOX_SURGE) / INTOX_RECOVER;
			beat_raw = 0.5f * (1.f + cosf(PI * powf(u, INTOX_FALL_SHAPE)));	// eased down, lingering at the top
		}
		// and a light low-pass on top (~0.1 s), so even a frame-time hitch cannot show as a step
		s_beat += (beat_raw - s_beat) * _min(1.f, Device.fTimeDelta * 10.f);
		if (s_power <= 0.f)	s_beat = 0.f;
		const float		beat = s_beat;
		g_pGamePersistent->pp_screen_warp.set(s_power * (INTOX_FISHEYE + INTOX_FISHEYE_BEAT * beat),
												1.f + INTOX_FOV_PULSE * s_power * beat,
												INTOX_COLOUR * s_power * s_power * (1.f + INTOX_COLOUR_BEAT * beat),	// squared, as GS's: comes up slowly, then bites
												INTOX_WOBBLE * s_power);
		{
			float dof_raw = 0.f;
			const float from = INTOX_SURGE - INTOX_DOF_IN, to = INTOX_SURGE + INTOX_DOF_OUT;
			// quintic ramps (smootherstep): zero speed AND zero acceleration at both ends, so the blur eases
			// in and out with no perceptible start or stop -- the cosine ones still read as a switch
			auto ease = [](float x) { clamp(x, 0.f, 1.f); return x * x * x * (x * (x * 6.f - 15.f) + 10.f); };
			if (s_phase >= from && s_phase < INTOX_SURGE)
				dof_raw = ease((s_phase - from) / INTOX_DOF_IN);
			else if (s_phase >= INTOX_SURGE && s_phase < to)
				dof_raw = 1.f - ease((s_phase - INTOX_SURGE) / INTOX_DOF_OUT);
			s_dof += (dof_raw - s_dof) * _min(1.f, Device.fTimeDelta * 12.f);	// a light low-pass on top
			if (s_power <= 0.f)	s_dof = 0.f;
			const float dof_w = INTOX_DOF * _min(1.f, s_power * 2.f) * s_dof;	// full reload blur at the peak from half power up
			if (CGamePersistent* gp = smart_cast<CGamePersistent*>(g_pGamePersistent))
				gp->m_intox_dof = dof_w;
			// Aiming a 3D lens, the same pulse blurs the finished picture instead -- lens and weapon alike --
			// since the aim owns the DOF and the lens image never sees it. Rides the aim factor in and out.
			float lens_aim = 0.f;
			if (CWeapon* lw = smart_cast<CWeapon*>(inventory().ActiveItem()))
				if (lw->IsLensedScope())	lens_aim = lw->GetInertionAimFactor();
			g_pGamePersistent->pp_blur = dof_w * lens_aim;
		}
	}

	// FATIGUE GRADING, from the stamina (conditions().GetPower(), 0..1). Below FATIGUE_FROM the colour starts to
	// drain towards the edges, the middle of the picture to lighten and the corners to darken (a vignette; the
	// lift fades out where it comes in), all full at FATIGUE_FULL. Below FATIGUE_SHARP_FROM the whole picture also sharpens,
	// warping hardest at the edges (a fine unsharp mask, see pp_fatigue_sharp), full at FATIGUE_SHARP_FULL. Near the
	// stamina where running stops the colours start to slide apart radially (FATIGUE_CA_*). The vignette breathes
	// with the intoxication's DOF pulse shape (short in/out around the peak) at twice its rate, its swing
	// growing with the fatigue, so it is most noticeable at FATIGUE_FULL. Smooth ramps (smoothstep) so no threshold
	// shows as a step. Coming in it follows the stamina closely; going out (rested, a drink) it can fall no
	// faster than a full fade over FATIGUE_FADE_OUT seconds.
	if (g_pGamePersistent)
	{
		const float		FATIGUE_FROM			= 0.75f;	// stamina where the colour drains, the picture lightens, the corners darken...
		const float		FATIGUE_FULL			= 0.f;		// ...and where that is at full strength (empty)
		const float		FATIGUE_SHARP_FROM		= 0.5f;		// stamina where the sharpening starts...
		const float		FATIGUE_SHARP_FULL		= 0.f;		// ...and where it is at full strength (empty)
		const float		FATIGUE_DESAT			= 0.175f;	// share of the colour gone at full, at the edges (0.175 = 0.825 saturation; the sepia rides it)
		const float		FATIGUE_BRIGHTEN		= 0.15f;	// the middle lifted this much at full (0.15 = x1.15), gone where the vignette is
		const float		FATIGUE_VIGNETTE		= 0.84375f;	// how much the corners darken at full, steady part...
		const float		FATIGUE_VIGNETTE_PULSE	= 0.375f;	// ...and what a pulse's peak adds on top at full
		// Together they pass 1 near empty stamina -- the corners would go black on the beat -- so the sum goes
		// through a soft knee: as it is up to FATIGUE_VIGNETTE_KNEE, then easing towards FATIGUE_VIGNETTE_MAX
		// (the beat still shows, only flatter).
		const float		FATIGUE_VIGNETTE_KNEE	= 0.7f;
		const float		FATIGUE_VIGNETTE_MAX	= 0.9f;
		const float		FATIGUE_SHARP			= 0.75f;	// edge sharpening at full (unsharp mask amount, 1.25 too much; was 0.5 against a
															// wide blur -- the fine one now, 4 px, needs more to warp the picture)
		// the EXHAUSTION's radial chromatic aberration (pp_fatigue_ca, postprocess.ps pp_fatigue_ca): from
		// FATIGUE_CA_LEAD above the stamina where running stops (conditions().CantSprintPowerBegin(), 0.2), full
		// -- FATIGUE_CA_PX pixels in the corners -- only at none left
		const float		FATIGUE_CA_LEAD			= 0.05f;
		const float		FATIGUE_CA_PX			= 4.f;		// (was 2)
		const float		FATIGUE_FADE_OUT		= 3.5f;		// seconds for a full fade back out
		const float		FATIGUE_FADE_IN			= 4.f;		// 1/seconds: the low-pass following the stamina down
		// the pulse (pp_pulse_update): the intoxication DOF one's shape
		const float		FATIGUE_PERIOD_SLOW		= 1.6f;		// seconds per pulse as it just shows (half the intoxication's)...
		const float		FATIGUE_PERIOD_FAST		= 1.1f;		// ...and at full fatigue: the actor's panting, one breath in 1.1 s
		static float	s_low = 0.f, s_sharp = 0.f, s_phase = 0.f, s_pulse = 0.f, s_ca = 0.f;
		auto ramp = [](float p, float from, float to) { float x = (from - p) / (from - to); clamp(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); };
		auto follow = [&](float& v, float target)
		{
			if (target > v)	v += (target - v) * _min(1.f, Device.fTimeDelta * FATIGUE_FADE_IN);
			else			v = _max(target, v - Device.fTimeDelta / FATIGUE_FADE_OUT);
		};
		const float		power = g_Alive() ? conditions().GetPower() : 1.f;
		follow(s_low,	ramp(power, FATIGUE_FROM,		FATIGUE_FULL));
		follow(s_sharp,	ramp(power, FATIGUE_SHARP_FROM,	FATIGUE_SHARP_FULL));
		follow(s_ca,	ramp(power, conditions().CantSprintPowerBegin() + FATIGUE_CA_LEAD, 0.f));
		if (s_low < 0.001f)		s_low = 0.f;
		if (s_sharp < 0.001f)	s_sharp = 0.f;
		if (s_ca < 0.001f)		s_ca = 0.f;
		g_pGamePersistent->pp_fatigue_ca.set(FATIGUE_CA_PX * s_ca, 0.f, 0.f, 0.f);
		pp_pulse_update(s_phase, s_pulse, s_low, FATIGUE_PERIOD_SLOW, FATIGUE_PERIOD_FAST);
		// the swing grows with the fatigue squared: barely there at the start, plain at FATIGUE_FULL
		float			vignette = s_low * FATIGUE_VIGNETTE + s_low * s_low * FATIGUE_VIGNETTE_PULSE * s_pulse;
		if (vignette > FATIGUE_VIGNETTE_KNEE)
			vignette = FATIGUE_VIGNETTE_KNEE + (FATIGUE_VIGNETTE_MAX - FATIGUE_VIGNETTE_KNEE)
					 * (1.f - expf(-(vignette - FATIGUE_VIGNETTE_KNEE) / (FATIGUE_VIGNETTE_MAX - FATIGUE_VIGNETTE_KNEE)));
		// x leads (the render only runs the pass on x, R2)
		g_pGamePersistent->pp_fatigue.set(_max(s_low, s_sharp) > 0.f ? _max(FATIGUE_DESAT * s_low, 0.0001f) : 0.f,
										  vignette,
										  FATIGUE_SHARP * s_sharp,
										  FATIGUE_BRIGHTEN * s_low);
	}

	// INJURY GRADING, from the health (conditions().GetHealth(), 0..1) and the bleeding (BleedingSpeed()). It
	// replaces GS's bloodscreen overlay (CActorCondition::UpdateBloodScreen, no longer called).
	//  - The RED: the edges of the picture dyed red (see pp_injury_tint), pulsing like the stamina vignette
	//    with the swing growing with its strength. Health: from INJURY_TINT_FROM, full at INJURY_TINT_FULL.
	//  - The DROPS on the lens, fading in from the corners towards the middle and catching a glare where the
	//    scene behind is bright (see pp_injury_drops). Health: from INJURY_DROPS_FROM, furthest in at
	//    INJURY_DROPS_FULL.
	//  - The BLEEDING drives both: any at all shows INJURY_BLEED_MIN of each, rising in a straight line to full
	//    at INJURY_BLEED_FULL. The red takes whichever of health and bleeding is stronger right now. The drops,
	//    while bleeding, PULSE on the red's beat: up to the stronger of the two, down to INJURY_DROPS_TROUGH of
	//    that -- or, with low health too, to INJURY_DROPS_HEALTH_DIP of the health's reach if that is more, so
	//    the health's drops stay as a ground the beat swells over. With low health alone they stay put.
	//  - The RADIAL BLUR of the edges (as an optic's rim smears): a small steady one from INJURY_BLUR_FROM of
	//    health down, full at INJURY_BLUR_FULL; and one beating with the pulse (from INJURY_BLUR_TROUGH to
	//    INJURY_BLUR_PULSE on top) from INJURY_BLUR_BLEED_FROM of bleeding up, full at INJURY_BLEED_FULL.
	//  - The VESSELS (fx_blood_vessels_00, overlay): from INJURY_VESSELS_FROM of bleeding up, full at
	//    INJURY_BLEED_FULL -- and from INJURY_VESSELS_HEALTH_FROM of health down too, up to
	//    INJURY_VESSELS_HEALTH_MAX of that at INJURY_VESSELS_HEALTH_FULL; the stronger wins. They fade in from
	//    the corners like the drops and beat the same way, only deeper: down to INJURY_VESSELS_TROUGH of their
	//    reach between the beats.
	//  - At a beat's peak the red, the drops and the vessels swell to INJURY_PULSE_PEAK of their former peak.
	// A hit or a fresh wound comes in fast; healing/bandaging fades it no faster than INJURY_FADE_OUT seconds.
	if (g_pGamePersistent)
	{
		const float		INJURY_TINT_FROM		= 0.85f;	// health where the edges start to redden (was 0.75)...
		const float		INJURY_TINT_FULL		= 0.2f;		// ...and where it is at full strength
		const float		INJURY_DROPS_FROM		= 0.85f;	// health where the drops start to gather (was 0.75)...
		const float		INJURY_DROPS_FULL		= 0.2f;		// ...and where they have crept furthest in
		const float		INJURY_BLEED_MIN		= 0.25f;	// the red and the drops the slightest bleeding shows (share of full)...
		const float		INJURY_BLEED_FULL		= 1.f;		// ...and the bleeding where they are full
		const float		INJURY_DROPS_TROUGH		= 0.75f;		// a beat's trough while bleeding, as a share of its peak...
		const float		INJURY_DROPS_HEALTH_DIP	= 0.5f;		// ...or this share of the health's drops, if that is more
		// the red's strength, 0..1 -- the shader's PP_INJURY_MIX_* say how much colour that is
		const float		INJURY_TINT				= 1.f / 3.f;	// at full, steady part...
		const float		INJURY_TINT_PULSE		= 1.f / 6.f;	// ...and what a pulse's peak adds on top (0.5 in all; was 1)
		// a beat's peak of the red, the drops and the vessels, as a share of what it was before this (the trough
		// stays): with their masks no longer creeping in (the shader's pp_injury_mask) the beat has to swell
		// more to be seen running in from the edges. The drops take it only as far as they pulse (with bleeding).
		const float		INJURY_PULSE_PEAK		= 1.2f;
		// The beat is carried mostly by the masks' REACH, not their strength (which beating made the whole effect
		// pulse as one): the strength only swings between INJURY_PULSE_FLOOR of the way from the trough to the peak
		// and the peak, and the shader's pp_injury_mask power is multiplied by INJURY_REACH_TROUGH between the beats
		// (the middle clears, the corners -- 1 at any power -- stay) down to INJURY_REACH_PEAK at a beat's peak (it
		// floods in). Passed in pp_hit.z (the red, the vessels) and pp_hit.w (the drops: only as far as they beat,
		// with bleeding); 0 there = a power of 1.
		const float		INJURY_PULSE_FLOOR		= 0.6f;
		const float		INJURY_REACH_TROUGH		= 1.3f;
		const float		INJURY_REACH_PEAK		= 0.75f;
		const float		INJURY_PERIOD_SLOW		= 1.6f;		// seconds per pulse as it just shows...
		const float		INJURY_PERIOD_FAST		= 1.1f;		// ...and at full injury
		const float		INJURY_FADE_OUT			= 3.5f;		// seconds for a full fade back out
		const float		INJURY_FADE_IN			= 4.f;		// 1/seconds: the low-pass following it in
		const float		INJURY_BLUR_FROM		= 0.25f;	// health where the steady edge blur starts...
		const float		INJURY_BLUR_FULL		= 0.05f;	// ...and where it is full
		const float		INJURY_BLUR				= 0.01f;	// ...how far it smears (share of the distance from the middle)
		const float		INJURY_BLUR_BLEED_FROM	= 0.75f;	// bleeding where the beating blur starts (full at INJURY_BLEED_FULL)
		const float		INJURY_BLUR_PULSE		= 0.0125f;	// ...how far it smears at a beat's peak, on top...
		const float		INJURY_BLUR_TROUGH		= 0.0025f;	// ...and between the beats
		const float		INJURY_VESSELS_FROM		= 0.5f;		// bleeding where the vessels start to beat (full at INJURY_BLEED_FULL)...
		const float		INJURY_VESSELS_TROUGH	= 0.5f;		// ...and a beat's trough, as a share of their reach
		const float		INJURY_VESSELS_HEALTH_FROM	= 0.25f;	// health where the vessels start to beat as well...
		const float		INJURY_VESSELS_HEALTH_FULL	= 0.05f;	// ...and where they are as strong as the health makes them...
		const float		INJURY_VESSELS_HEALTH_MAX	= 0.67f;	// ...which is this share of a heavy bleeding's (was 0.5)
		static float	s_tint = 0.f, s_health_drops = 0.f, s_bleeding = 0.f, s_phase = 0.f, s_pulse = 0.f;
		static float	s_blur = 0.f, s_blur_bleed = 0.f, s_vessels = 0.f;
		auto ramp = [](float p, float from, float to) { float x = (from - p) / (from - to); clamp(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); };
		auto follow = [&](float& v, float target)
		{
			if (target > v)	v += (target - v) * _min(1.f, Device.fTimeDelta * INJURY_FADE_IN);
			else			v = _max(target, v - Device.fTimeDelta / INJURY_FADE_OUT);
			if (v < 0.001f)	v = 0.f;
		};
		const bool		alive	= !!g_Alive();
		const float		health	= alive ? conditions().GetHealth() : 1.f;
		const float		bleed	= alive ? conditions().BleedingSpeed() : 0.f;
		const float		bleeding	= (bleed > EPS) ? _min(1.f, INJURY_BLEED_MIN + (1.f - INJURY_BLEED_MIN) * bleed / INJURY_BLEED_FULL) : 0.f;
		follow(s_tint,			_max(ramp(health, INJURY_TINT_FROM, INJURY_TINT_FULL), bleeding));
		follow(s_health_drops,	ramp(health, INJURY_DROPS_FROM, INJURY_DROPS_FULL));
		follow(s_bleeding,		bleeding);
		follow(s_blur,			ramp(health, INJURY_BLUR_FROM, INJURY_BLUR_FULL));
		follow(s_blur_bleed,	ramp(-bleed, -INJURY_BLUR_BLEED_FROM, -INJURY_BLEED_FULL));	// (rising: negated)
		follow(s_vessels,		_max(ramp(-bleed, -INJURY_VESSELS_FROM, -INJURY_BLEED_FULL),
									 INJURY_VESSELS_HEALTH_MAX * ramp(health, INJURY_VESSELS_HEALTH_FROM, INJURY_VESSELS_HEALTH_FULL)));
		// THE HEARTBEAT: while it plays the pulse beats with the sound -- its period eased over HEART_EASE seconds
		// to exactly HEART_PERIOD, and its phase set on the beat when the sound starts (HEART_SYNC: when the first
		// thump comes in the sound, past its start). Without it the pulse keeps to the breathing's pace above.
		const float		HEARTBEAT_BLEED			= 0.6f;		// bleeding past which the heart is heard (stock)...
		const float		HEARTBEAT_HEALTH_ON		= 0.1f;		// ...or health under which it starts...
		const float		HEARTBEAT_HEALTH_OFF	= 0.2f;		// ...and over which it stops again
		const float		HEART_PERIOD			= 0.6752f;	// seconds a beat in heavy_blood_snd
		const float		HEART_EASE				= 1.f;		// seconds for the pulse to settle onto it, or off it
		const float		HEART_SYNC				= 0.f;		// seconds from the sound's start to its first thump
		static float	s_heart = 0.f;
		static bool		s_heart_health = false;		// the health's cause: on under _ON, held until past _OFF
		if (!alive || health > HEARTBEAT_HEALTH_OFF)	s_heart_health = false;
		else if (health < HEARTBEAT_HEALTH_ON)			s_heart_health = true;
		const bool		heart_bleed	= alive && bleed > HEARTBEAT_BLEED;
		const bool		was		= s_heartbeat;
		s_heartbeat		= heart_bleed || s_heart_health;
		// the sound's volume: the stock bleeding one (bs + 0.25); for the health, what the bleeding's threshold
		// gives (0.85), growing towards nothing left. The louder of the two.
		s_heartbeat_volume	= _max(heart_bleed ? bleed + 0.25f : 0.f,
								   s_heart_health ? HEARTBEAT_BLEED + 0.25f + 2.5f * _max(0.f, HEARTBEAT_HEALTH_ON - health) : 0.f);
		s_heart	+= ((s_heartbeat ? 1.f : 0.f) - s_heart) * _min(1.f, Device.fTimeDelta / HEART_EASE * 3.f);
		if (s_heartbeat && !was)
			s_phase	= 0.18f - HEART_SYNC / HEART_PERIOD;		// on the beat (pp_pulse_update's peak is at 0.18)
		s_phase -= floorf(s_phase);
		// the breathing's pace for this strength, then pulled onto the heart's
		const float		breath	= INJURY_PERIOD_SLOW + (INJURY_PERIOD_FAST - INJURY_PERIOD_SLOW) * s_tint;
		const float		period	= breath + (HEART_PERIOD - breath) * s_heart;
		const float		phase_was	= s_phase;
		pp_pulse_update(s_phase, s_pulse, s_tint, period, period);
		// a beat's peak passed this frame (pp_pulse_update peaks at 0.18 of the period) -- the droplets spawn on it
		const bool		beat_peak	= s_tint > 0.f && ((phase_was < 0.18f) ? (s_phase >= 0.18f || s_phase < phase_was)
																	   : (s_phase < phase_was && s_phase >= 0.18f));
		// the drops: from a beat's trough to its peak (the stronger of the two). Without bleeding the trough IS the
		// health's reach; as the bleeding comes in it eases down to the deeper-but-not-empty one (and back up
		// with a bandage, without a jump)
		const float		dip		= _min(1.f, s_bleeding / INJURY_BLEED_MIN);
		const float		high	= _max(s_health_drops, s_bleeding);
		const float		trough	= _max(INJURY_DROPS_TROUGH * high, INJURY_DROPS_HEALTH_DIP * s_health_drops);
		const float		low		= s_health_drops + (trough - s_health_drops) * dip;
		const float		peak	= high * (1.f + (INJURY_PULSE_PEAK - 1.f) * dip);
		// the strength's beat, held up towards the peak (the reach below does the rest)
		const float		amp		= INJURY_PULSE_FLOOR + (1.f - INJURY_PULSE_FLOOR) * s_pulse;
		g_pGamePersistent->pp_injury.set((s_tint * INJURY_TINT + s_tint * s_tint * INJURY_TINT_PULSE * amp)
											* (1.f + (INJURY_PULSE_PEAK - 1.f) * amp),
										 low + (peak - low) * amp,
										 INJURY_BLUR * s_blur + s_blur_bleed * (INJURY_BLUR_TROUGH + (INJURY_BLUR_PULSE - INJURY_BLUR_TROUGH) * s_pulse),
										 s_vessels * (INJURY_VESSELS_TROUGH + (INJURY_PULSE_PEAK - INJURY_VESSELS_TROUGH) * amp));
		// the masks' reach: their power's multiplier (0 = 1, nothing showing)
		const float		reach	= INJURY_REACH_TROUGH + (INJURY_REACH_PEAK - INJURY_REACH_TROUGH) * s_pulse;
		g_pGamePersistent->pp_hit.z	= (s_tint > 0.f || s_vessels > 0.f) ? reach : 0.f;
		g_pGamePersistent->pp_hit.w	= (s_health_drops > 0.f || s_bleeding > 0.f) ? 1.f + (reach - 1.f) * dip : 0.f;

		// LENS DROPLETS while bleeding -- blood running down off the brows (their look and run: lens_droplet_*).
		// They appear at DROPLET_RATE_MIN a second for the lightest bleeding, up to DROPLET_RATE_MAX at
		// INJURY_BLEED_FULL, never more than DROPLET_COUNT_MAX at once -- and only on the beat: the rate fills a
		// budget all the time, but it is let out only in a window DROPLET_WINDOW long opened at a beat's peak, up
		// to DROPLET_BEAT_MAX of them in one. Not on every beat once they come fast: a window opens only
		// DROPLET_BEAT_GAP after the last one -- every beat at the breathing's pace, every other one at the
		// heart's -- and as the pace eases from one to the other it simply starts skipping. (The window was the
		// pulse past 0.7 once; at the heart's pace the smoothed pulse no longer got that high.)
		{
			const int		DROPLETS				= IGame_Persistent::PP_DROPLETS_BLOOD;	// slots 0.. of pp_droplets
			const float		DROPLET_RATE_MIN		= 0.4f;		// new ones a second for the slightest bleeding...
			const float		DROPLET_RATE_MAX		= 2.8f;		// ...and at full (life 3.25 s: ~9 alive, so the cap below is reached)
			const float		DROPLET_WINDOW			= 0.2f;		// seconds a beat's spawn window stays open...
			const float		DROPLET_BEAT_GAP		= 1.f;		// ...no sooner than this after the last one opened...
			const float		DROPLET_BEAT_MAX		= 5.f;		// ...and the most one window may let out
			const int		DROPLET_COUNT_MAX		= 8;		// never more at once (and never more than DROPLETS)
			static SLensDroplet	s_droplets[DROPLETS] = {};
			static float	s_spawn = 0.f;
			const float		bleed_k	= (bleed > EPS) ? _min(1.f, bleed / INJURY_BLEED_FULL) : 0.f;
			if (bleed_k > 0.f)
				s_spawn += Device.fTimeDelta * (DROPLET_RATE_MIN + (DROPLET_RATE_MAX - DROPLET_RATE_MIN) * bleed_k)
						 * ::Random.randF(0.5f, 1.5f);		// jittered, so they do not tick
			else
				s_spawn = 0.f;
			int live = 0;
			for (int i = 0; i < DROPLETS; ++i)	live += s_droplets[i].live ? 1 : 0;
			s_spawn = _min(s_spawn, DROPLET_BEAT_MAX);			// waiting for the beat: a beat's worth, no more
			static float	s_window = 0.f, s_since = 1000.f;
			s_since		+= Device.fTimeDelta;
			if (beat_peak && s_since >= DROPLET_BEAT_GAP)	{ s_window = DROPLET_WINDOW; s_since = 0.f; }
			const bool		beat	= s_window > 0.f;
			s_window	-= Device.fTimeDelta;
			// one a frame: a beat's several spread over its window, not all at once
			if (beat && s_spawn >= 1.f && live < DROPLET_COUNT_MAX)
				for (int i = 0; i < DROPLETS; ++i)
					if (!s_droplets[i].live)
					{
						if (lens_droplet_spawn(s_droplets[i], LD_BLOOD))	s_spawn -= 1.f;
						break;
					}
			for (int i = 0; i < DROPLETS; ++i)
				lens_droplet_step(s_droplets[i], LD_BLOOD, g_pGamePersistent->pp_droplets[i], false);
		}
	}

	// RAIN ON THE LENS: while it rains, standing under an open sky (the rain effect's own sky factor, its fan of
	// rays straight up, at least RAIN_SKY_OPEN) and looking up past RAIN_LOOK_UP, drops of rain land on the lens
	// -- the same droplets as the bleeding's (lens_droplet_*) but in the upper middle of the view, the same size
	// but quicker (LD_RAIN), clear
	// instead of red (w < 0 for the shader), coming evenly: RAIN_COUNT_LIGHT at once in a light rain
	// (rain_density RAIN_LIGHT), RAIN_COUNT_HEAVY in a heavy one (RAIN_HEAVY). They come RAIN_OVERFILL times
	// faster than that many would need, so the count is always full -- a new one as soon as one goes. Look down
	// or step under a roof and no new ones come; those on the lens run their course.
	if (g_pGamePersistent)
	{
		const int		RAIN_FIRST			= IGame_Persistent::PP_DROPLETS_BLOOD;	// its slots in pp_droplets...
		const int		RAIN_SLOTS			= IGame_Persistent::PP_DROPLETS - RAIN_FIRST;
		const float		RAIN_LIGHT			= 0.5f;		// rain_density of a light rain (the weathers' 0.5)...
		const float		RAIN_HEAVY			= 1.f;		// ...and of a heavy one
		const float		RAIN_COUNT_LIGHT	= 8.f;		// drops on the lens at once in a light rain (was 6)...
		const float		RAIN_COUNT_HEAVY	= 18.f;		// ...and in a heavy one (all of RAIN_SLOTS; was 12)
		const float		RAIN_OVERFILL		= 1.5f;		// they come this much faster than the count needs: always full
		const float		RAIN_LOOK_UP		= 0.259f;	// the view's rise past which they land: sin 15 degrees (was 30)
		const float		RAIN_SKY_OPEN		= 0.8f;		// the sky over the camera, 0..1 (4 of the 5 rays clear)
		static SLensDroplet	s_rain[RAIN_SLOTS] = {};
		static float	s_rain_spawn = 0.f;
		static int		s_rain_cap = 0;		// how many at once for this rain
		CEnvironment&	env		= g_pGamePersistent->Environment();
		const float		density	= env.CurrentEnv ? env.CurrentEnv->rain_density : 0.f;
		const float		sky		= env.eff_Rain ? env.eff_Rain->SkyFactor() : 0.f;
		const bool		landing	= g_Alive() && density > EPS_L && sky >= RAIN_SKY_OPEN
								&& Device.vCameraDirection.y > RAIN_LOOK_UP && !g_pGamePersistent->m_bLensFrameNow;
		if (landing)
		{
			// how many at once, evenly: rising to RAIN_COUNT_LIGHT at a light rain, then on to RAIN_COUNT_HEAVY
			float	count	= (density < RAIN_LIGHT) ? RAIN_COUNT_LIGHT * density / RAIN_LIGHT
							: RAIN_COUNT_LIGHT + (RAIN_COUNT_HEAVY - RAIN_COUNT_LIGHT) * _min(1.f, (density - RAIN_LIGHT) / (RAIN_HEAVY - RAIN_LIGHT));
			// R1 (static lighting, the weak machines' pick): half as many. Spawned into the first free slot, so they
			// never go past RAIN_FIRST + 9, and its shader walks only those (PP_DROPLETS_USED in the R1 pp_scope.h).
			if (::Render->get_generation() == IRender_interface::GENERATION_R1)
				count		*= 0.5f;
			s_rain_cap		= iCeil(count - 0.01f);
			s_rain_spawn	+= Device.fTimeDelta * count * RAIN_OVERFILL / LD_RAIN.life() * ::Random.randF(0.5f, 1.5f);
		}
		else
			s_rain_spawn	= 0.f;
		int live = 0;
		for (int i = 0; i < RAIN_SLOTS; ++i)	live += s_rain[i].live ? 1 : 0;
		if (s_rain_spawn >= 1.f && live < s_rain_cap)
			for (int i = 0; i < RAIN_SLOTS; ++i)
				if (!s_rain[i].live)
				{
					if (lens_droplet_spawn(s_rain[i], LD_RAIN))	s_rain_spawn -= 1.f;
					break;
				}
		s_rain_spawn = _min(s_rain_spawn, 1.f);		// no room: wait, don't burst out a backlog later
		for (int i = 0; i < RAIN_SLOTS; ++i)
			lens_droplet_step(s_rain[i], LD_RAIN, g_pGamePersistent->pp_droplets[RAIN_FIRST + i], true);
	}

	// THE RAIN ON AN OPTIC'S GLASS (hud_lens_wet, lens_wet.h): the drops the scope's outer glass gathers. The rain falling
	// on it is the weather's density over a heavy rain's, as much as the sky over the camera is open (the rain effect's
	// sky factor, open from LENS_SKY_FROM on, fully at LENS_SKY_FULL), eased over LENS_RAIN_EASE. Wet, the glass gathers
	// drops up to what the rain gives, from dry to soaked in LENS_WET_RISE seconds, and under a roof (or in a rain
	// lighter than it was) loses them, from soaked to dry in LENS_WET_DRY. The clock the drops live by runs only while
	// rain falls on the glass, as fast as it is heavy: they come and go under the rain, and keep still under a roof.
	if (g_pGamePersistent)
	{
		const float		LENS_RAIN_HEAVY		= 1.f;		// rain_density of a heavy rain: all the drops
		const float		LENS_SKY_FROM		= 0.4f;		// the sky factor from which rain reaches the glass...
		const float		LENS_SKY_FULL		= 0.8f;		// ...and all of it (4 of the 5 rays clear)
		const float		LENS_RAIN_EASE		= 1.5f;		// seconds
		const float		LENS_WET_RISE		= 20.f;		// seconds from dry to soaked
		const float		LENS_WET_DRY		= 90.f;		// seconds from soaked to dry
		static float	s_rain = 0.f, s_wet = 0.f, s_clock = 0.f;
		CEnvironment&	env		= g_pGamePersistent->Environment();
		const float		density	= env.CurrentEnv ? env.CurrentEnv->rain_density : 0.f;
		const float		sky		= env.eff_Rain ? env.eff_Rain->SkyFactor() : 0.f;
		const float		dt		= Device.fTimeDelta;
		const float		target	= clampr(density / LENS_RAIN_HEAVY, 0.f, 1.f)
								* clampr((sky - LENS_SKY_FROM) / (LENS_SKY_FULL - LENS_SKY_FROM), 0.f, 1.f);
		s_rain			+= (target - s_rain) * _min(1.f, dt / LENS_RAIN_EASE);
		if (s_wet < s_rain)	s_wet = _min(s_rain, s_wet + dt / LENS_WET_RISE);
		else				s_wet = _max(s_rain, s_wet - dt / LENS_WET_DRY);
		s_clock			= fmodf(s_clock + dt * s_rain, float(IGame_Persistent::HUD_LENS_WET_WRAP));
		// .w: the held weapon's aim -- a collimator's drops fade in it, sitting right before the eye
		CWeapon*		wpn		= smart_cast<CWeapon*>(inventory().ActiveItem());
		g_pGamePersistent->hud_lens_wet.set(s_wet, s_clock, s_rain, wpn ? wpn->GetInertionAimFactor() : 0.f);
	}

	// HIT FLASH: a one-off hit (CActor::Hit -> s_hit_flash_pending) blurs the whole picture for a moment, flushes
	// its edges dark red and darkens its corners, all snapping in over HIT_FLASH_IN and dropping away over
	// HIT_FLASH_OUT. The blur is the pp pass's blur over the finished picture (pp_blur: PP_BLUR_R of the screen
	// height a unit, 12 taps); the red (the injury's radial mask, a darker colour of its own) and the vignette go
	// through pp_hit (pp_hit_flash). A hit during a flash swells it again from where it is, never dips it.
	if (g_pGamePersistent)
	{
		const float		HIT_FLASH_IN		= 0.05f;	// seconds to snap in...
		const float		HIT_FLASH_OUT		= 0.25f;	// ...and to drop back to nothing
		const float		HIT_FLASH_BLUR		= 0.0025f / 0.006f;	// pp_blur units: 0.25% of the screen height (PP_BLUR_R = 0.006)
		const float		HIT_FLASH_RED		= 0.6f;		// the dark red at the edges (the injury red's 0..1 scale)
		const float		HIT_FLASH_VIGNETTE	= 0.4f;		// the light leaving the corners
		static float	s_from = 0.f, s_peak = 0.f, s_t = 1000.f, s_flash = 0.f;
		if (s_hit_flash_pending > 0.f)
		{
			s_from	= s_flash;
			s_peak	= _max(s_hit_flash_pending, s_flash);
			s_t		= 0.f;
			s_hit_flash_pending = 0.f;
		}
		s_t += Device.fTimeDelta;
		auto ease = [](float x) { clamp(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); };
		if (s_t < HIT_FLASH_IN)
			s_flash = s_from + (s_peak - s_from) * ease(s_t / HIT_FLASH_IN);
		else
			s_flash = s_peak * (1.f - ease((s_t - HIT_FLASH_IN) / HIT_FLASH_OUT));
		if (!g_Alive())		s_flash = 0.f;
		if (s_flash > 0.001f)
		{
			g_pGamePersistent->pp_blur	= _max(g_pGamePersistent->pp_blur, HIT_FLASH_BLUR * s_flash);
			g_pGamePersistent->pp_hit.x	= HIT_FLASH_RED * s_flash;
			g_pGamePersistent->pp_hit.y	= HIT_FLASH_VIGNETTE * s_flash;
		}
		else
			g_pGamePersistent->pp_hit.x	= g_pGamePersistent->pp_hit.y = 0.f;	// (z, w: the injury's beat, set above)
	}

	UpdatePlannedMonsterKick	();
	UpdateDelayedDeviceSwitch	();		// fire any pending delayed torch/NV toggle
	UpdateElectronicsProblems	();		// GS blowout: glitch/disable devices during a surge

	if(m_feel_touch_characters>0)
	{
		for(xr_vector<CObject*>::iterator it = feel_touch.begin(); it != feel_touch.end(); it++)
		{
			CPhysicsShellHolder	*sh = smart_cast<CPhysicsShellHolder*>(*it);
			if(sh&&sh->character_physics_support())
			{
				sh->character_physics_support()->movement()->UpdateObjectBox(character_physics_support()->movement()->PHCharacter());
			}
		}
	}
	if(m_holder)
		m_holder->UpdateEx( currentFOV() );

	m_snd_noise -= 0.3f*Device.fTimeDelta;

	inherited::UpdateCL				();
	m_pPhysics_support->in_UpdateCL	();

	// GS: a pending hands change (outfit put on / taken off) waits here until the hands are free,
	// see player_hud::update_pending_load.
	if (this == Level().CurrentViewEntity())
		g_player_hud->update_pending_load();


	if (g_Alive()) 
		UpdateWorldUnload	();		// a USE held near a loaded world gun
	if (g_Alive()) 
		PickupModeUpdate	();	

	PickupModeUpdate_COD();

	SetZoomAimingMode		(false);
	CWeapon* pWeapon		= smart_cast<CWeapon*>(inventory().ActiveItem());	

	cam_Update(float(Device.dwTimeDelta)/1000.0f, currentFOV());

	if(Level().CurrentEntity() && this->ID()==Level().CurrentEntity()->ID() )
	{
		psHUD_Flags.set( HUD_CROSSHAIR_RT2, true );
		psHUD_Flags.set( HUD_DRAW_RT, true );
	}
	if(pWeapon )
	{
		if(pWeapon->IsZoomed())
		{
			float full_fire_disp = pWeapon->GetFireDispersion(true);

			CEffectorZoomInertion* S = smart_cast<CEffectorZoomInertion*>	(Cameras().GetCamEffector(eCEZoom));
			if(S) 
				S->SetParams(full_fire_disp);

			SetZoomAimingMode		(true);
		}

		if(Level().CurrentEntity() && this->ID()==Level().CurrentEntity()->ID() )
		{
			float fire_disp_full = pWeapon->GetFireDispersion(true);
			m_fdisp_controller.SetDispertion(fire_disp_full);
			
			fire_disp_full = m_fdisp_controller.GetCurrentDispertion();

			HUD().SetCrosshairDisp(fire_disp_full, 0.02f);
			// Weapon down -- until it is as far back up as the fire key needs (WeaponLoweredBlocksAction): the
			// dot in the middle of the screen in place of the cross (CHUDTarget::Render keeps the dot there),
			// the cross following the weapon again the moment a shot could leave.
			const bool lowered		= (IsWeaponLowered() && IsLowerable(pWeapon))
									|| pWeapon->LoweredBlocksWeapon();
			HUD().ShowCrosshair(pWeapon->use_crosshair() && !lowered);
			// No crosshair at all while running with the weapon up: the sprint, its enter and the exit that
			// holds the shot back.
			CWeaponMagazined* pWM	= smart_cast<CWeaponMagazined*>(pWeapon);
			const bool no_shot		= pWM && pWM->SprintBlocksFireNow();
#ifdef DEBUG
			HUD().SetFirstBulletCrosshairDisp(pWeapon->GetFirstBulletDisp());
#endif
			
			BOOL B = ! ((mstate_real & mcLookout) && !IsGameTypeSingle());

			psHUD_Flags.set( HUD_WEAPON_RT, B );

			B = B && (lowered || (pWeapon->show_crosshair() && !no_shot));

			psHUD_Flags.set( HUD_CROSSHAIR_RT2, B );
			

			
			psHUD_Flags.set( HUD_DRAW_RT,		pWeapon->show_indicators() );
		}

	}
	else
	{
		if(Level().CurrentEntity() && this->ID()==Level().CurrentEntity()->ID() )
		{
			HUD().SetCrosshairDisp(0.f);
			HUD().ShowCrosshair(false);
		}
	}

	UpdateDefferedMessages();

	// GS-like velocity-proportional footstep cadence (task): stock CS/Gunslinger time footsteps off the
	// actor's SPEED (material_manager's step_time), but IX-Ray drives them off the leg-anim loop via the
	// step manager (2 steps per loop). Those loops are ~as short for walk/crouch as for run, so cadence
	// barely drops on slow gaits. Scale the leg blend by actual/reference speed BEFORE the step manager
	// reads it (get_blend_time = timeTotal/speed), capped at 1.0 so no gait is ever sped up (no regression):
	// slow gaits now play the loop slower -> fewer footsteps + less foot-slide, matching GS. Tunable via
	// [actor] legs_anim_ref_speed / legs_anim_speed_min, no rebuild.
	if (m_current_legs_blend && (mstate_real & mcAnyMove) && !fis_zero(m_current_legs_blend->timeTotal))
	{
		const float ref = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "legs_anim_ref_speed", 4.0f);
		const float lo  = READ_IF_EXISTS(pSettings, r_float, cNameSect(), "legs_anim_speed_min",  0.35f);
		const float spd = character_physics_support()->movement()->GetVelocityActual();
		float k = (ref > 0.001f) ? (spd / ref) : 1.0f;
		clamp(k, lo, 1.0f);
		m_current_legs_blend->speed = k;
	}

	if (g_Alive())
		CStepManager::update();

	spatial.type |=STYPE_REACTTOSOUND;

	if(m_sndShockEffector)
	{
		if (this == Level().CurrentViewEntity())
		{
			m_sndShockEffector->Update();

			if(!m_sndShockEffector->InWork() || !g_Alive())
				xr_delete(m_sndShockEffector);
		}
		else
			xr_delete(m_sndShockEffector);
	}
	Fmatrix							trans;
	if(cam_Active() == cam_FirstEye())
	{
/*
		CCameraBase* C = cam_Active();
		Fvector vRight, vNormal, vDirection, vPosition;

		vNormal					= C->vNormal; 
		vNormal.normalize		();
		vDirection				= C->vDirection;
		vDirection.normalize	();

		vRight.crossproduct		(vNormal,vDirection);
		vNormal.crossproduct	(vDirection,vRight);

		vPosition				= C->vPosition;

		trans.set				(vRight, vNormal, vDirection, vPosition);
*/
		Cameras().hud_camera_Matrix		(trans);
	}else
		Cameras().camera_Matrix			(trans);
	
	
	if(IsFocused())
	{
		// GS hud_move: drag the hands attach toward the per-state offsets BEFORE the hud reads it
		extern void gwr_UpdateHudMove(u32 mreal, u32 mwish, u32 dt);
		gwr_UpdateHudMove				(mstate_real, mstate_wishful, Device.dwTimeDelta);
		g_player_hud->update			(trans);
		// position the laser dot now: the HUD item transform is fresh for THIS render frame, so the dot
		// tracks the gun smoothly instead of lagging a frame (it ran earlier in the weapon's own UpdateCL).
		if (CInventoryItem* aitm = inventory().ActiveItem())
			if (CWeapon* awpn = smart_cast<CWeapon*>(aitm))
			{
				awpn->UpdateLaserDot();
				awpn->gwr_ReloadSmokeUpdate();		// the reload smoke on its hud bone, by this frame's bone and camera
				awpn->UpdateFlashlight();
				awpn->UpdateCollimatorGlitch();		// GS: collimator reticle bone glitches out during an emission
			}
	}
}

float	NET_Jump = 0;
void CActor::shedule_Update	(u32 DT)
{
	setSVU							(OnServer());
//.	UpdateInventoryOwner			(DT);

	if(IsFocused())
	{
		BOOL bHudView				= HUDview();
		if(bHudView)
		{
			CInventoryItem* pInvItem	= inventory().ActiveItem();	
			if( pInvItem )
			{
				CHudItem* pHudItem		= smart_cast<CHudItem*>(pInvItem);	
				if(pHudItem)
				{
					if( pHudItem->IsHidden() )
					{
						g_player_hud->detach_item	(pHudItem);
					}
					else
					{
						g_player_hud->attach_item	(pHudItem);
					}
				}
			}else
			{
					g_player_hud->detach_item_idx	( 0 );
					//Msg("---No active item in inventory(), item 0 detached.");
			}
		}
		else
		{
			g_player_hud->detach_all_items();
			//Msg("---No hud view found, all items detached.");
		}
			
	}

	if(m_holder || !getEnabled() || !Ready())
	{
		m_sDefaultObjAction				= NULL;
		inherited::shedule_Update		(DT);
		return;
	}

	clamp					(DT,0u,100u);
	float	dt	 			=  float(DT)/1000.f;

	// Check controls, create accel, prelimitary setup "mstate_real"
	
	//----------- for E3 -----------------------------
//	if (Local() && (OnClient() || Level().CurrentEntity()==this))
	if (Level().CurrentControlEntity() == this && !Level().IsDemoPlay())
	//------------------------------------------------
	{
		g_cl_CheckControls		(mstate_wishful,NET_SavedAccel,NET_Jump,dt);
		{
			/*
			if (mstate_real & mcJump)
			{
				NET_Packet	P;
				u_EventGen(P, GE_ACTOR_JUMPING, ID());
				P.w_sdir(NET_SavedAccel);
				P.w_float(NET_Jump);
				u_EventSend(P);
			}
			*/
		}
		g_cl_Orientate			(mstate_real,dt);
		g_Orientate				(mstate_real,dt);

		g_Physics				(NET_SavedAccel,NET_Jump,dt);
		
		g_cl_ValidateMState		(dt,mstate_wishful);
		g_SetAnimation			(mstate_real);
		
		// Check for game-contacts
		Fvector C; float R;		
		//m_PhysicMovementControl->GetBoundingSphere	(C,R);
		
		Center( C );
		R = Radius();
		feel_touch_update( C, R );
		Feel_Grenade_Update( m_fFeelGrenadeRadius );

		// Dropping
		if (b_DropActivated)	{
			f_DropPower			+= dt*0.1f;
			clamp				(f_DropPower,0.f,1.f);
		} else {
			f_DropPower			= 0.f;
		}
		if (!Level().IsDemoPlay())
		{		
		//-----------------------------------------------------
		mstate_wishful &=~mcAccel;
		mstate_wishful &=~mcLStrafe;
		mstate_wishful &=~mcRStrafe;
		mstate_wishful &=~mcLLookout;
		mstate_wishful &=~mcRLookout;
		mstate_wishful &=~mcFwd;
		mstate_wishful &=~mcBack;
		extern bool g_bAutoClearCrouch;
		if (g_bAutoClearCrouch)
			mstate_wishful &=~mcCrouch;
		//-----------------------------------------------------
		}
	}
	else 
	{
		make_Interpolation();
	
		if (NET.size())
		{
			
//			NET_SavedAccel = NET_Last.p_accel;
//			mstate_real = mstate_wishful = NET_Last.mstate;

			g_sv_Orientate				(mstate_real,dt			);
			g_Orientate					(mstate_real,dt			);
			g_Physics					(NET_SavedAccel,NET_Jump,dt	);			
			if (!m_bInInterpolation)
				g_cl_ValidateMState			(dt,mstate_wishful);
			g_SetAnimation				(mstate_real);

			if (NET_Last.mstate & mcCrouch)
			{
				if (isActorAccelerated(mstate_real, IsZoomAimingMode()))
					character_physics_support()->movement()->ActivateBox(1, true);
				else
					character_physics_support()->movement()->ActivateBox(2, true);
			}
			else 
				character_physics_support()->movement()->ActivateBox(0, true);
		}	
		mstate_old = mstate_real;
	}

	if (this == Level().CurrentViewEntity())
	{
		UpdateMotionIcon		(mstate_real);
	};

	NET_Jump = 0;


	inherited::shedule_Update	(DT);

	//�������� ���������� ��� ������
	if (!pCamBobbing)
	{
		pCamBobbing = xr_new<CEffectorBobbing>	();
		Cameras().AddCamEffector			(pCamBobbing);
	}
	pCamBobbing->SetState						(mstate_real, conditions().IsLimping(), IsZoomAimingMode());

	//���� �������� ������� ��� �������� � ��������
	if(this==Level().CurrentControlEntity() && !g_dedicated_server )
	{
		if(conditions().IsLimping() && g_Alive()){
			if(!m_HeavyBreathSnd._feedback()){
				m_HeavyBreathSnd.play_at_pos(this, Fvector().set(0,ACTOR_HEIGHT,0), sm_Looped | sm_2D);
			}else{
				m_HeavyBreathSnd.set_position(Fvector().set(0,ACTOR_HEIGHT,0));
			}
		}else if(m_HeavyBreathSnd._feedback()){
			m_HeavyBreathSnd.stop		();
		}

		// -------------------------------
		// the heartbeat: a heavy bleeding or a nearly spent health -- decided in UpdateCL (s_heartbeat), where the
		// screen's pulse locks onto it; one sound for both, so it never plays twice
		float bs;
		if(s_heartbeat)
		{
			Fvector snd_pos;
			snd_pos.set(0,ACTOR_HEIGHT,0);
			if(!m_BloodSnd._feedback())
				m_BloodSnd.play_at_pos(this, snd_pos, sm_Looped | sm_2D);
			else
				m_BloodSnd.set_position(snd_pos);

			m_BloodSnd.set_volume	(s_heartbeat_volume);
		}else{
			if(m_BloodSnd._feedback())
				m_BloodSnd.stop();
		}

		if(!g_Alive()&&m_BloodSnd._feedback())
				m_BloodSnd.stop();
		// -------------------------------
		bs = conditions().GetZoneDanger();
		if ( bs > 0.1f )
		{
			Fvector snd_pos;
			snd_pos.set(0,ACTOR_HEIGHT,0);
			if(!m_DangerSnd._feedback())
				m_DangerSnd.play_at_pos(this, snd_pos, sm_Looped | sm_2D);
			else
				m_DangerSnd.set_position(snd_pos);

			float v = bs+0.25f;
//			Msg( "bs            = %.2f", bs );

			m_DangerSnd.set_volume	(v);
		}
		else
		{
			if(m_DangerSnd._feedback())
				m_DangerSnd.stop();
		}

		if(!g_Alive()&&m_DangerSnd._feedback())
			m_DangerSnd.stop();
	}
	
	//���� � ������ HUD, �� ���� ������ ������ �� ��������
	if(!character_physics_support()->IsRemoved())
		setVisible				(!HUDview	());

	//��� ����� ����� ����� �����
	collide::rq_result& RQ				= HUD().GetCurrentRayQuery();
	

	if(!input_external_handler_installed() && RQ.O && RQ.O->getVisible() &&  RQ.range<2.0f) 
	{
		m_pObjectWeLookingAt			= smart_cast<CGameObject*>(RQ.O);
		
		CGameObject						*game_object = smart_cast<CGameObject*>(RQ.O);
		m_pUsableObject					= smart_cast<CUsableScriptObject*>(game_object);
		m_pInvBoxWeLookingAt			= smart_cast<CInventoryBox*>(game_object);
		m_pPersonWeLookingAt			= smart_cast<CInventoryOwner*>(game_object);
		m_pVehicleWeLookingAt			= smart_cast<CHolderCustom*>(game_object);
		CEntityAlive* pEntityAlive		= smart_cast<CEntityAlive*>(game_object);
		
		if (GameID() == eGameIDSingle )
		{
			if (m_pUsableObject && m_pUsableObject->tip_text())
			{
				m_sDefaultObjAction = CStringTable().translate( m_pUsableObject->tip_text() );
			}
			else
			{
				if (m_pPersonWeLookingAt && pEntityAlive->g_Alive() && m_pPersonWeLookingAt->IsTalkEnabled())
					m_sDefaultObjAction = m_sCharacterUseAction;

				else if (pEntityAlive && !pEntityAlive->g_Alive())
				{
					bool b_allow_drag = !!pSettings->line_exist("ph_capture_visuals",pEntityAlive->cNameVisual());
				
					if(b_allow_drag)
						m_sDefaultObjAction = m_sDeadCharacterUseOrDragAction;
					else
						m_sDefaultObjAction = m_sDeadCharacterUseAction;

				}else if (m_pVehicleWeLookingAt)
					m_sDefaultObjAction = m_sCarCharacterUseAction;

				else if (	m_pObjectWeLookingAt && 
							m_pObjectWeLookingAt->cast_inventory_item() && 
							m_pObjectWeLookingAt->cast_inventory_item()->CanTake() )
				{
					// a loaded gun lying in the world also offers the hold-USE unload (ActorInput.cpp)
					CWeaponMagazined* W = smart_cast<CWeaponMagazined*>(m_pObjectWeLookingAt);
					m_sDefaultObjAction = (W && !W->H_Parent() && W->HasAmmoToUnload())
										? m_sInventoryItemUseUnloadAction : m_sInventoryItemUseAction;
				}
				else 
					m_sDefaultObjAction = NULL;
			}
		}
	}
	else 
	{
		m_pPersonWeLookingAt	= NULL;
		m_sDefaultObjAction		= NULL;
		m_pUsableObject			= NULL;
		m_pObjectWeLookingAt	= NULL;
		m_pVehicleWeLookingAt	= NULL;
		m_pInvBoxWeLookingAt	= NULL;
	}

//	UpdateSleep									();

	//��� ������ ����������, ����������� �� �����
	UpdateArtefactsOnBeltAndOutfit				();
	m_pPhysics_support->in_shedule_Update		(DT);
	Check_for_AutoPickUp						();
};
#include "debug_renderer.h"
// Called from the renderer's NORMAL phase only (IGame_Persistent::RenderFirstPersonLegs ->
// CGamePersistent::RenderFirstPersonLegs), because in first person the actor is invisible and the
// visibility loop skips him. Deliberately NOT part of renderable_Render: that one is reached from
// the SMAP pass, and drawing the legs there would double the silhouette.
void CActor::RenderLegs()
{
	m_legs_controller.render();
}

void CActor::renderable_Render	()
{
	VERIFY(_valid(XFORM()));

	// FIRST-PERSON SHADOW HAS TO STAND WHERE THE BODY YOU SEE STANDS.
	// The silhouette is cast by the REAL actor visual, which sits at the actor origin. What the player
	// actually sees of himself is a different object: the legs model, parked behind the camera by
	// g_legs_body_offset (and the sprint lean, and the pelvis anchor). So the shadow was cast from one
	// place and the body drawn in another, and they did not line up. Borrow the legs transform for the
	// length of this draw -- the weapon and the strapped guns are positioned from XFORM() too, so they
	// follow the body instead of being left behind with it.
	// Borrowing the whole transform rather than applying a fixed offset is deliberate: it carries the
	// sprint lean, the planted-feet yaw lag and the pelvis anchor, none of which are constant, so a
	// constant shift would match standing still and drift the moment the player ran or turned.
	// Only while the legs are actually being drawn: in third person, on a ladder, in the low crouch and
	// with g_legs off, m_draw is false and the actor keeps his own transform, exactly as before.
	// g_legs_shadow: 0 off (the actor casts from his own place, as before this existed), 1 the whole
	// legs transform, 2 its POSITION only with the actor's own heading kept. 2 exists because 1 drags
	// the legs' own stabilisation into the shadow -- the planted-feet yaw lag and the direction vector
	// that snaps when the movement direction changes -- and that reads as a jerk on the ground when the
	// player goes diagonal (user 2026-08-30). Which one looks right is a judgement call, so it is a
	// switch rather than a decision baked in here.
	extern int g_legs_shadow;
	const bool legs_shadow		= (0 != g_legs_shadow) && m_legs_controller.is_drawn();
	const Fmatrix saved_xform	= XFORM();
	Fmatrix att_delta;			att_delta.identity();	// the same move, for things seated on the body
	if (legs_shadow)
	{
		if (1 == g_legs_shadow)	XFORM().set		(m_legs_controller.transform());
		else					XFORM().c.set	(m_legs_controller.transform().c);

		// ATTACHMENTS (the detector in the off hand, and anything else hung on a bone) are NOT
		// positioned from XFORM() at draw time: AttachmentCallback seats them once per frame during
		// the owner's bone update, world = owner * bone * offset, and caches that in the object. So
		// moving the actor here never reached them and the detector went on casting its shadow from
		// where the body is not -- the same miss the held weapon had, one indirection further out.
		// Keep the move as a delta (borrowed after the actor's own is undone) and apply it to each
		// attachment for the length of its draw, below.
		Fmatrix inv_saved;		inv_saved.invert(saved_xform);
		att_delta.mul_43		(XFORM(), inv_saved);

		// The held weapon is seated from the OWNER's transform, but only once per frame and cached --
		// so without dropping that cache it keeps the place it was given before the actor moved, and
		// the gun's shadow stays behind while the body's moves (user 2026-08-30). The strapped guns
		// need no such thing: render_strapped builds its transform on the spot, every call.
		if (CWeapon* aw = smart_cast<CWeapon*>(inventory().ActiveItem()))
			aw->invalidate_xform();
	}

	inherited::renderable_Render			();
	// CInventoryOwner::renderable_Render() draws two different things -- the ACTIVE ITEM and the
	// ATTACHMENTS -- and the self-shadow wants only the first, so they are split here.
	// In first person this whole function is reached ONLY from the SMAP pass (the actor is
	// setVisible(FALSE), so the normal pass never renders him), which makes HUDview() a reliable
	// "this is the shadow" test without plumbing the render phase into the game DLL.
	if (inventory().ActiveItem())
		inventory().ActiveItem()->renderable_Render();		// the held weapon belongs in the silhouette

	// ...and the rifle you are NOT holding rides on your back. CInventoryOwner::renderable_Render draws
	// ONLY the active item, so a weapon parked in the rifle slot while a pistol, a detector or nothing
	// at all is in hand simply was not on the model -- neither in third person nor in the self-shadow.
	// Draw it here, on its own strap bones. Weapons without strap_bone0/strap_bone1 in config (15 of
	// ours still have the pair commented out) return false and are skipped, so this can only ever ADD
	// a gun that was authored to sit on a back, never misplace one.
	{
		// Both weapon slots, not just the first: with interchangeable slots a rifle can sit in either.
		// The second one is seated mirrored so the two do not end up inside each other. A weapon whose
		// config has no strap pose (all our pistols still have the pair commented out) returns false and
		// is simply not drawn, exactly as before.
		const u32 slots[2]	= { RIFLE_SLOT, PISTOL_SLOT };
		for (int s = 0; s < 2; ++s)
		{
			PIItem strapped = inventory().ItemFromSlot(slots[s]);
			if (!strapped || strapped == inventory().ActiveItem())	continue;
			CWeapon* w = smart_cast<CWeapon*>(strapped);
			if (w)	w->render_strapped(s == 1);
		}
	}
	if (legs_shadow)
	{
		XFORM().set				(saved_xform);	// ...and hand the actor his own place back at once
		if (CWeapon* aw = smart_cast<CWeapon*>(inventory().ActiveItem()))
			aw->invalidate_xform();				// ...and let it be recomputed against that, too
	}

	if (!HUDview())
		CAttachmentOwner::renderable_Render();				// third person: everything attached
	else
	{
		// The shadow pass. Only the HEADLAMP is meant to stay out of the silhouette (it sits on
		// bip01_head and its beam geometry made a mess of the shadow); skipping every attachment
		// wholesale also took the DETECTOR out, which is why it cast none. Draw the rest.
		const xr_vector<CAttachableItem*>& att = attached_objects();
		for (xr_vector<CAttachableItem*>::const_iterator I = att.begin(); I != att.end(); ++I)
		{
			CGameObject& o = (*I)->item().object();
			if (smart_cast<CTorch*>(&o))	continue;
			// ...moved onto the legs' body for the draw, exactly like the actor and his weapon above
			const Fmatrix att_saved	= o.XFORM();
			if (legs_shadow)		o.XFORM().mulA_43(att_delta);
			(*I)->renderable_Render();
			if (legs_shadow)		o.XFORM().set(att_saved);
		}
	}
	VERIFY(_valid(XFORM()));
}

BOOL CActor::renderable_ShadowGenerate	() 
{
	if(m_holder)
		return FALSE;
	
	return inherited::renderable_ShadowGenerate();
}



void CActor::g_PerformDrop	( )
{
	b_DropActivated			= FALSE;

	PIItem pItem			= inventory().ActiveItem();
	if (0==pItem)			return;

	if(pItem->IsQuestItem()) return;

	// The hud-only phantoms our item-use animations put in the hands (medkit/eat animator,
	// pda_show_animator, the quick-kick knife) are not inventory items -- dropping one leaves a
	// section on the ground that get_rank cannot resolve ("cannot find rank for medkit_hud_model").
	// The engine already refuses undroppable things (quest items, persistent slots); this is the
	// same idea for the gesture phantoms: while such an animation runs, DROP does nothing.
	{
		extern int g_block_wpn_switch;
		CHudItem* hi = pItem->cast_hud_item();
		if (g_block_wpn_switch || (hi && hi->UsesPdaCursorAnims()))	return;
		// ...and the PDA itself: it is the map/tasks/contacts device, losing it on a stray key is a
		// dead end, and the 3D-PDA phantom is spawned FROM it.
		if (smart_cast<CPda*>(pItem))	return;
	}

	// A persistent slot is one the player is not supposed to empty -- the knife, the bolt, the
	// binoculars. The GRENADE slot is marked persistent too (system.ltx slot_persistent_4), but only
	// so it refills itself from the ruck: grenades are ordinary consumables, and DROP refusing to
	// throw one on the ground while it happily drops any weapon is just this flag catching the wrong
	// case. CInventory::AddAvailableItems already carries exactly this exception.
	u32 s					= inventory().GetActiveSlot();
	if(inventory().m_slots[s].m_bPersistent && s != (u32)GRENADE_SLOT)	return;

	pItem->SetDropManual	(TRUE);
}

// GS PerformDrop called from PsiEffects: the controller makes the victim THROW the weapon away, and
// that must not be stopped by g_block_wpn_switch -- which the suicide scene itself raises to keep the
// weapon in hand. Going through g_PerformDrop meant the launcher was merely holstered by the knife
// activation that follows. Every other refusal (quest item, gesture phantom, PDA, persistent slot)
// still stands: those exist so a drop cannot leave an unresolvable section on the ground.
bool CActor::IsGesturePhantom(PIItem pItem)
{
	if (!pItem)		return false;
	LPCSTR s = pItem->object().cNameSect().c_str();
	// Every item-use animator (medkit/eat, pda_show, quick_kick, the bolt gesture...) inherits
	// gwr_base_usable: it spawns from weapons\gwr_animation and wears the fake visual. Testing
	// `ammo_class` instead -- which is what the drop used to do -- is worthless here, because that base
	// section CARRIES ammo_class, so every phantom read as a real firearm.
	if (pSettings->line_exist(s, "visual") &&
		0 == xr_strcmp(pSettings->r_string(s, "visual"), "gwr\\main\\fake_object"))
		return true;

	// ...and the ones that OVERRIDE the fake visual with a real model: the 3D PDA animator carries
	// dynamics\devices\dev_pda\dev_pda_hud so there is something to see in third person. The visual
	// test alone let it slip past every phantom guard -- including the death drop, where a HUD model
	// with no physics shapes produced a NaN box in correct_spawn_pos and killed the game. What ALL of
	// them share instead is the binder that owns them: script_binding = gwr_eatable.<init*>, and
	// nothing but a phantom is bound to that script (grep of gamedata\configs: init / init_pda /
	// init_kick / init_action, plus init_trash which is a physics object and never an inventory item).
	if (pSettings->line_exist(s, "script_binding"))
	{
		LPCSTR b = pSettings->r_string(s, "script_binding");
		if (b && 0 == strncmp(b, "gwr_eatable.", 12))	return true;
	}
	return false;
}

void CActor::PerformDropForced()
{
	PIItem pItem			= inventory().ActiveItem();
	if (0==pItem)			return;
	if (pItem->IsQuestItem())	return;

	CHudItem* hi			= pItem->cast_hud_item();
	if (hi && hi->UsesPdaCursorAnims())			return;
	if (smart_cast<CPda*>(pItem))				return;
	// ...and no gesture phantom, whatever its config claims. Throwing one on the ground leaves a
	// section on the floor that get_rank cannot resolve ("cannot find rank for quick_kick_animator"):
	// it substring-matches against mp_ranks and asserts. g_PerformDrop is protected from this by the
	// g_block_wpn_switch test the gestures raise -- which this forced version deliberately ignores.
	if (IsGesturePhantom(pItem))				return;
	// ...and never out from under a running HUD gesture. A bayonet stab (or any anm_kick / action anim)
	// is driven by the very hud item we would be destroying, and tearing it down mid-callback is an
	// access violation with no log at all -- the same reason the knife's kill is deferred a frame
	// instead of being dealt from inside its animation callback. The caller retries on the next pulse.
	if (hi && hi->IsPending())					return;

	u32 s					= inventory().GetActiveSlot();
	if (s == NO_ACTIVE_SLOT || inventory().m_slots[s].m_bPersistent)	return;

	b_DropActivated			= FALSE;
	pItem->SetDropManual	(TRUE);
}

bool CActor::use_default_throw_force()
{
	if (!g_Alive())
		return false;
	
	return true;
}

float CActor::missile_throw_force()
{
	return 0.f;
}

#ifdef DEBUG
extern	BOOL	g_ShowAnimationInfo		;
#endif // DEBUG
// HUD

void CActor::OnHUDDraw	(CCustomHUD*)
{
	R_ASSERT						(IsFocused());
	// 3D PiP scope: on a lens frame the scene is captured world-only (no first-person weapon) into $user$scope,
	// so skip the HUD entirely -- otherwise the weapon (and its lens) would appear inside the scope image.
	if (g_pGamePersistent && g_pGamePersistent->m_bLensFrameNow)
		return;
	if(! ( (mstate_real & mcLookout) && !IsGameTypeSingle() ) )
		g_player_hud->render_hud		();

	// drawn unconditionally: the overlay has to stay readable even in the states that skip the hud
	g_player_hud->draw_anim_debug		();


#if 0//ndef NDEBUG
	if (Level().CurrentControlEntity() == this && g_ShowAnimationInfo)
	{
		string128 buf;
		HUD().Font().pFontStat->SetColor	(0xffffffff);
		HUD().Font().pFontStat->OutSet		(170,530);
		HUD().Font().pFontStat->OutNext	("Position:      [%3.2f, %3.2f, %3.2f]",VPUSH(Position()));
		HUD().Font().pFontStat->OutNext	("Velocity:      [%3.2f, %3.2f, %3.2f]",VPUSH(m_PhysicMovementControl->GetVelocity()));
		HUD().Font().pFontStat->OutNext	("Vel Magnitude: [%3.2f]",m_PhysicMovementControl->GetVelocityMagnitude());
		HUD().Font().pFontStat->OutNext	("Vel Actual:    [%3.2f]",m_PhysicMovementControl->GetVelocityActual());
		switch (m_PhysicMovementControl->Environment())
		{
		case CPHMovementControl::peOnGround:	xr_strcpy(buf,"ground");			break;
		case CPHMovementControl::peInAir:		xr_strcpy(buf,"air");				break;
		case CPHMovementControl::peAtWall:		xr_strcpy(buf,"wall");				break;
		}
		HUD().Font().pFontStat->OutNext	(buf);

		if (IReceived != 0)
		{
			float Size = 0;
			Size = HUD().Font().pFontStat->GetSize();
			HUD().Font().pFontStat->SetSize(Size*2);
			HUD().Font().pFontStat->SetColor	(0xffff0000);
			HUD().Font().pFontStat->OutNext ("Input :		[%3.2f]", ICoincidenced/IReceived * 100.0f);
			HUD().Font().pFontStat->SetSize(Size);
		};
	};
#endif
}

void CActor::RenderIndicator			(Fvector dpos, float r1, float r2, const ui_shader &IndShader)
{
	if (!g_Alive()) return;


	UIRender->StartPrimitive(4, IUIRender::ptTriStrip, IUIRender::pttLIT);

	CBoneInstance& BI = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(u16(m_head));
	Fmatrix M;
	smart_cast<IKinematics*>(Visual())->CalculateBones	();
	M.mul						(XFORM(),BI.mTransform);

	Fvector pos = M.c; pos.add(dpos);
	const Fvector& T        = Device.vCameraTop;
	const Fvector& R        = Device.vCameraRight;
	Fvector Vr, Vt;
	Vr.x            = R.x*r1;
	Vr.y            = R.y*r1;
	Vr.z            = R.z*r1;
	Vt.x            = T.x*r2;
	Vt.y            = T.y*r2;
	Vt.z            = T.z*r2;

	Fvector         a,b,c,d;
	a.sub           (Vt,Vr);
	b.add           (Vt,Vr);
	c.invert        (a);
	d.invert        (b);

	UIRender->PushPoint(d.x+pos.x,d.y+pos.y,d.z+pos.z, 0xffffffff, 0.f,1.f);
	UIRender->PushPoint(a.x+pos.x,a.y+pos.y,a.z+pos.z, 0xffffffff, 0.f,0.f);
	UIRender->PushPoint(c.x+pos.x,c.y+pos.y,c.z+pos.z, 0xffffffff, 1.f,1.f);
	UIRender->PushPoint(b.x+pos.x,b.y+pos.y,b.z+pos.z, 0xffffffff, 1.f,0.f);
	//pv->set         (d.x+pos.x,d.y+pos.y,d.z+pos.z, 0xffffffff, 0.f,1.f);        pv++;
	//pv->set         (a.x+pos.x,a.y+pos.y,a.z+pos.z, 0xffffffff, 0.f,0.f);        pv++;
	//pv->set         (c.x+pos.x,c.y+pos.y,c.z+pos.z, 0xffffffff, 1.f,1.f);        pv++;
	//pv->set         (b.x+pos.x,b.y+pos.y,b.z+pos.z, 0xffffffff, 1.f,0.f);        pv++;
	// render	
	//dwCount 				= u32(pv-pv_start);
	//RCache.Vertex.Unlock	(dwCount,hFriendlyIndicator->vb_stride);

	UIRender->CacheSetXformWorld(Fidentity);
	//RCache.set_xform_world		(Fidentity);
	UIRender->SetShader(*IndShader);
	//RCache.set_Shader			(IndShader);
	//RCache.set_Geometry			(hFriendlyIndicator);
	//RCache.Render	   			(D3DPT_TRIANGLESTRIP,dwOffset,0, dwCount, 0, 2);
	UIRender->FlushPrimitive();
};

static float mid_size = 0.097f;
static float fontsize = 15.0f;
static float upsize	= 0.33f;
void CActor::RenderText				(LPCSTR Text, Fvector dpos, float* pdup, u32 color)
{
	if (!g_Alive()) return;
	
	CBoneInstance& BI = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(u16(m_head));
	Fmatrix M;
	smart_cast<IKinematics*>(Visual())->CalculateBones	();
	M.mul						(XFORM(),BI.mTransform);
	//------------------------------------------------
	Fvector v0, v1;
	v0.set(M.c); v1.set(M.c);
	Fvector T        = Device.vCameraTop;
	v1.add(T);

	Fvector v0r, v1r;
	Device.mFullTransform.transform(v0r,v0);
	Device.mFullTransform.transform(v1r,v1);
	float size = v1r.distance_to(v0r);
	CGameFont* pFont = HUD().Font().pFontArial14;
	if (!pFont) return;
//	float OldFontSize = pFont->GetHeight	();	
	float delta_up = 0.0f;
	if (size < mid_size) delta_up = upsize;
	else delta_up = upsize*(mid_size/size);
	dpos.y += delta_up;
	if (size > mid_size) size = mid_size;
//	float NewFontSize = size/mid_size * fontsize;
	//------------------------------------------------
	M.c.y += dpos.y;

	Fvector4 v_res;	
	Device.mFullTransform.transform(v_res,M.c);

	if (v_res.z < 0 || v_res.w < 0)	return;
	if (v_res.x < -1.f || v_res.x > 1.f || v_res.y<-1.f || v_res.y>1.f) return;

	float x = (1.f + v_res.x)/2.f * (Device.dwWidth);
	float y = (1.f - v_res.y)/2.f * (Device.dwHeight);

	pFont->SetAligment	(CGameFont::alCenter);
	pFont->SetColor		(color);
//	pFont->SetHeight	(NewFontSize);
	pFont->Out			(x,y,Text);
	//-------------------------------------------------
//	pFont->SetHeight(OldFontSize);
	*pdup = delta_up;
};

void CActor::SetPhPosition(const Fmatrix &transform)
{
	if(!m_pPhysicsShell){ 
		character_physics_support()->movement()->SetPosition(transform.c);
	}
	//else m_phSkeleton->S
}

void CActor::ForceTransform(const Fmatrix& m)
{
	if( !g_Alive() )
				return;
	VERIFY(_valid(m));
	XFORM().set( m );
	if( character_physics_support()->movement()->CharacterExist() )
			character_physics_support()->movement()->EnableCharacter();
	character_physics_support()->set_movement_position( m.c );
	character_physics_support()->movement()->SetVelocity( 0, 0, 0 );
	const float block_damage_time_seconds = 2.f;
	if(!IsGameTypeSingle())
		character_physics_support()->movement()->BlockDamageSet( u64( block_damage_time_seconds/fixed_step ) );
}

ENGINE_API extern float		psHUD_FOV;
float CActor::Radius()const
{ 
	float R		= inherited::Radius();
	CWeapon* W	= smart_cast<CWeapon*>(inventory().ActiveItem());
	if (W) R	+= W->Radius();
	//	if (HUDview()) R *= 1.f/psHUD_FOV;
	return R;
}

bool		CActor::use_bolts				() const
{
	if (!IsGameTypeSingle()) return false;
	return CInventoryOwner::use_bolts();
};

int		g_iCorpseRemove = 1;

bool  CActor::NeedToDestroyObject() const
{
	if(IsGameTypeSingle())
	{
		return false;
	}
	else 
	{
		if (g_Alive()) return false;
		if (g_iCorpseRemove == -1) return false;
		if (g_iCorpseRemove == 0 && m_bAllowDeathRemove) return true;
		if(TimePassedAfterDeath()>m_dwBodyRemoveTime && m_bAllowDeathRemove)
			return true;
		else
			return false;
	}
}

ALife::_TIME_ID	 CActor::TimePassedAfterDeath()	const
{
	if(!g_Alive())
		return Level().timeServer() - GetLevelDeathTime();
	else
		return 0;
}


void CActor::OnItemTake			(CInventoryItem *inventory_item)
{
	CInventoryOwner::OnItemTake(inventory_item);
	if (OnClient()) return;
}

void CActor::OnItemDrop(CInventoryItem *inventory_item)
{
	CInventoryOwner::OnItemDrop(inventory_item);

	CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
	if(artefact && artefact->m_eItemCurrPlace == eItemPlaceBelt)
		MoveArtefactBelt(artefact, false);

	CCustomOutfit* outfit		= smart_cast<CCustomOutfit*>(inventory_item);
	if(outfit && inventory_item->m_eItemCurrPlace==eItemPlaceSlot)
	{
		outfit->ApplySkinModel	(this, false, false);
	}

	auto wpn = smart_cast<CWeapon*>(inventory_item);

	if (wpn)
	{
		wpn->bReloadKeyPressed = false;
		wpn->bAmmotypeKeyPressed = false;
	}
}


void CActor::OnItemDropUpdate ()
{
	CInventoryOwner::OnItemDropUpdate		();

	TIItemContainer::iterator				I = inventory().m_all.begin();
	TIItemContainer::iterator				E = inventory().m_all.end();
	
	for ( ; I != E; ++I)
		if( !(*I)->IsInvalid() && !attached(*I))
			attach(*I);
}


void CActor::OnItemRuck		(CInventoryItem *inventory_item, EItemPlace previous_place)
{
	CInventoryOwner::OnItemRuck(inventory_item, previous_place);

	CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
	if(artefact && previous_place == eItemPlaceBelt)
		MoveArtefactBelt(artefact, false);
}
void CActor::OnItemBelt		(CInventoryItem *inventory_item, EItemPlace previous_place)
{
	CInventoryOwner::OnItemBelt(inventory_item, previous_place);

	CArtefact* artefact = smart_cast<CArtefact*>(inventory_item);
	if(artefact)
		MoveArtefactBelt(artefact, true);
}


void CActor::MoveArtefactBelt(const CArtefact* artefact, bool on_belt)
{
	VERIFY(artefact);

	//�������� �������� �� ����
	if(on_belt)
	{
		VERIFY(m_ArtefactsOnBelt.end() == std::find(m_ArtefactsOnBelt.begin(), m_ArtefactsOnBelt.end(), artefact));
		m_ArtefactsOnBelt.push_back(artefact);
	}
	else
	{
		xr_vector<const CArtefact*>::iterator it = std::remove(m_ArtefactsOnBelt.begin(), m_ArtefactsOnBelt.end(), artefact);
		VERIFY(it != m_ArtefactsOnBelt.end());
		m_ArtefactsOnBelt.erase(it);
	}	
}

#define ARTEFACTS_UPDATE_TIME 0.100f

void CActor::UpdateArtefactsOnBeltAndOutfit()
{
	static float update_time = 0;

	float f_update_time = 0;

	if(update_time<ARTEFACTS_UPDATE_TIME)
	{
		update_time += conditions().fdelta_time();
		return;
	}
	else
	{
		f_update_time	= update_time;
		update_time		= 0.0f;
	}

	for(TIItemContainer::iterator it = inventory().m_belt.begin(); 
		inventory().m_belt.end() != it; ++it) 
	{
		CArtefact*	artefact = smart_cast<CArtefact*>(*it);
		if(artefact)
		{
			conditions().ChangeBleeding		(artefact->m_fBleedingRestoreSpeed  * f_update_time);
			conditions().ChangeHealth		(artefact->m_fHealthRestoreSpeed    * f_update_time);
			conditions().ChangePower		(artefact->m_fPowerRestoreSpeed     * f_update_time);
			conditions().ChangeSatiety		(artefact->m_fSatietyRestoreSpeed   * f_update_time);
			conditions().ChangeRadiation	(artefact->m_fRadiationRestoreSpeed * f_update_time);
		}
	}
	CCustomOutfit* outfit = GetOutfit();
	if ( outfit )
	{
		conditions().ChangeBleeding		(outfit->m_fBleedingRestoreSpeed  * f_update_time);
		conditions().ChangeHealth		(outfit->m_fHealthRestoreSpeed    * f_update_time);
		conditions().ChangePower		(outfit->m_fPowerRestoreSpeed     * f_update_time);
		conditions().ChangeSatiety		(outfit->m_fSatietyRestoreSpeed   * f_update_time);
		conditions().ChangeRadiation	(outfit->m_fRadiationRestoreSpeed * f_update_time);
	}
	else
	{
		CTorch* pTorch = smart_cast<CTorch*>( inventory().ItemFromSlot(TORCH_SLOT) );
		if ( pTorch && pTorch->GetNightVisionStatus() )
		{
			pTorch->SwitchNightVision(false);
		}
	}

	// The lamp is the suit's, not the actor's: no suit -- or a suit whose flashlight upgrade is not
	// installed -- means no light. Catches every route out of a lit suit (undressing, swapping to a
	// plainer one, a script taking it away), not just the key.
	if ( !outfit || !outfit->m_bTorch )
	{
		CTorch* pTorch = smart_cast<CTorch*>( inventory().ItemFromSlot(TORCH_SLOT) );
		if ( pTorch && pTorch->torch_active() )
		{
			pTorch->Switch(false);
		}
	}
}

float	CActor::HitArtefactsOnBelt(float hit_power, ALife::EHitType hit_type)
{
	// For the anomaly types the belt's *_immunity is in the outfit's units: a flat protection*0.1 off
	// every hit, or the share of it the HUD shows, whichever leaves less (CEntityCondition::
	// AnomalyProtectionShare). For the rest it is still the raw flat cut.
	float protect		= GetProtection_ArtefactsOnBelt( hit_type );
	float res			= hit_power;
	if ( CEntityCondition::IsAnomalyHitType( hit_type ) )
	{
		res				-= protect * 0.1f;
		res				= _min( res, hit_power * (1.0f - CEntityCondition::AnomalyProtectionShare( protect, hit_type )) );
	}
	else
	{
		res				-= protect;
	}
	clamp(res, 0.0f, flt_max);

	return res;

/*
	float res_hit_power_k		= 1.0f;
	float _af_count				= 0.0f;

	for(TIItemContainer::iterator it = inventory().m_belt.begin(); 
		inventory().m_belt.end() != it; ++it) 
	{
		CArtefact*	artefact = smart_cast<CArtefact*>(*it);
		if(artefact){
			res_hit_power_k	+= artefact->m_ArtefactHitImmunities.AffectHit(1.0f, hit_type);
			_af_count		+= 1.0f;
		}
	}
	res_hit_power_k			-= _af_count;

	return					res_hit_power_k * hit_power;
*/
}

float CActor::GetProtection_ArtefactsOnBelt( ALife::EHitType hit_type )
{
	float sum = 0.0f;
	TIItemContainer::iterator it  = inventory().m_belt.begin(); 
	TIItemContainer::iterator ite = inventory().m_belt.end() ;
	for( ; it != ite; ++it )
	{
		CArtefact*	artefact = smart_cast<CArtefact*>(*it);
		if ( artefact )
		{
			sum += artefact->m_ArtefactHitImmunities.AffectHit( 1.0f, hit_type );
		}
	}
	return sum;
}

void	CActor::SetZoomRndSeed		(s32 Seed)
{
	if (0 != Seed) m_ZoomRndSeed = Seed;
	else m_ZoomRndSeed = s32(Level().timeServer_Async());
};

void	CActor::SetShotRndSeed		(s32 Seed)
{
	if (0 != Seed) m_ShotRndSeed = Seed;
	else m_ShotRndSeed = s32(Level().timeServer_Async());
};

Fvector CActor::GetMissileOffset	() const
{
	return m_vMissileOffset;
}

void CActor::SetMissileOffset		(const Fvector &vNewOffset)
{
	m_vMissileOffset.set(vNewOffset);
}

void CActor::spawn_supplies			()
{
	inherited::spawn_supplies		();
	CInventoryOwner::spawn_supplies	();
}


void CActor::AnimTorsoPlayCallBack(CBlend* B)
{
	CActor* actor		= (CActor*)B->CallbackParam;
	actor->m_bAnimTorsoPlayed = FALSE;
}

void CActor::SetActorVisibility(u16 who, float value)
{
	CUIMotionIcon		&motion_icon	= HUD().GetUI()->UIMainIngameWnd->MotionIcon();
	motion_icon.SetActorVisibility		(who, value);
}

void CActor::UpdateMotionIcon(u32 mstate_rl)
{
	CUIMotionIcon		&motion_icon=HUD().GetUI()->UIMainIngameWnd->MotionIcon();
	if(mstate_rl&mcClimb)
	{
		motion_icon.ShowState(CUIMotionIcon::stClimb);
	}
	else
	{
		if(mstate_rl&mcCrouch)
		{
			if (!isActorAccelerated(mstate_rl, IsZoomAimingMode()))
				motion_icon.ShowState(CUIMotionIcon::stCreep);
			else
				motion_icon.ShowState(CUIMotionIcon::stCrouch);
		}
		else
		if(mstate_rl&mcSprint)
				motion_icon.ShowState(CUIMotionIcon::stSprint);
		else
		if(mstate_rl&mcAnyMove && isActorAccelerated(mstate_rl, IsZoomAimingMode()))
			motion_icon.ShowState(CUIMotionIcon::stRun);
		else
			motion_icon.ShowState(CUIMotionIcon::stNormal);
	}

/*
						stNormal, --
						stCrouch, --
						stCreep,  --
						stClimb,  --
						stRun,    --
						stSprint, --
*/
}


CPHDestroyable*	CActor::ph_destroyable	()
{
	return smart_cast<CPHDestroyable*>(character_physics_support());
}

CEntityConditionSimple *CActor::create_entity_condition	(CEntityConditionSimple* ec)
{
	if(!ec)
		m_entity_condition		= xr_new<CActorCondition>(this);
	else
		m_entity_condition		= smart_cast<CActorCondition*>(ec);
	
	return		(inherited::create_entity_condition(m_entity_condition));
}

DLL_Pure *CActor::_construct			()
{
	m_pPhysics_support				=	xr_new<CCharacterPhysicsSupport>(CCharacterPhysicsSupport::etActor,this);
	CEntityAlive::_construct		();
	CInventoryOwner::_construct		();
	CStepManager::_construct		();
	
	return							(this);
}

bool CActor::use_center_to_aim			() const
{
	return							(!!(mstate_real&mcCrouch));
}

bool CActor::can_attach			(const CInventoryItem *inventory_item) const
{
	const CAttachableItem	*item = smart_cast<const CAttachableItem*>(inventory_item);
	if (!item || /*!item->enabled() ||*/ !item->can_be_attached())
		return			(false);

	//����� �� ������������ ������� ������ ����
	if( m_attach_item_sections.end() == std::find(m_attach_item_sections.begin(),m_attach_item_sections.end(),inventory_item->object().cNameSect()) )
		return false;

	//���� ��� ���� �������������� ����� ������ ���� 
	if(attached(inventory_item->object().cNameSect()))
		return false;

	return true;
}

void CActor::OnDifficultyChanged	()
{
	// immunities
	VERIFY(g_SingleGameDifficulty>=egdNovice && g_SingleGameDifficulty<=egdMaster); 
	LPCSTR diff_name				= get_token_name(difficulty_type_token, g_SingleGameDifficulty);
	string128						tmp;
	strconcat						(sizeof(tmp),tmp,"actor_immunities_",diff_name);
	conditions().LoadImmunities		(tmp,pSettings);
	// hit probability
	strconcat						(sizeof(tmp),tmp,"hit_probability_",diff_name);
	m_hit_probability				= pSettings->r_float(*cNameSect(),tmp);
}

CVisualMemoryManager	*CActor::visual_memory	() const
{
	return							(&memory().visual());
}

float		CActor::GetMass				()
{
	return g_Alive()?character_physics_support()->movement()->GetMass():m_pPhysicsShell?m_pPhysicsShell->getMass():0; 
}

bool CActor::is_on_ground()
{
	return (character_physics_support()->movement()->Environment() != CPHMovementControl::peInAir);
}

CCustomOutfit* CActor::GetOutfit() const
{
	PIItem _of	= inventory().m_slots[OUTFIT_SLOT].m_pIItem;
	return _of?smart_cast<CCustomOutfit*>(_of):NULL;
}

bool CActor::is_ai_obstacle				() const
{
	return							(false);//true);
}

float CActor::GetRestoreSpeed( ALife::EConditionRestoreType const& type )
{
	float res = 0.0f;
	switch ( type )
	{
	case ALife::eHealthRestoreSpeed:
	{
		res = conditions().change_v().m_fV_HealthRestore;
		res += conditions().V_SatietyHealth() * ( (conditions().GetSatiety() > 0.0f) ? 1.0f : -1.0f );

		TIItemContainer::iterator itb = inventory().m_belt.begin();
		TIItemContainer::iterator ite = inventory().m_belt.end();
		for( ; itb != ite; ++itb ) 
		{
			CArtefact*	artefact = smart_cast<CArtefact*>( *itb );
			if ( artefact )
			{
				res += artefact->m_fHealthRestoreSpeed;
			}
		}
		CCustomOutfit* outfit = GetOutfit();
		if ( outfit )
		{
			res += outfit->m_fHealthRestoreSpeed;
		}
		break;
	}
	case ALife::eRadiationRestoreSpeed:
	{	
		TIItemContainer::iterator itb = inventory().m_belt.begin();
		TIItemContainer::iterator ite = inventory().m_belt.end();
		for( ; itb != ite; ++itb ) 
		{
			CArtefact*	artefact = smart_cast<CArtefact*>( *itb );
			if ( artefact )
			{
				res += artefact->m_fRadiationRestoreSpeed;
			}
		}
		CCustomOutfit* outfit = GetOutfit();
		if ( outfit )
		{
			res += outfit->m_fRadiationRestoreSpeed;
		}
		break;
	}
	case ALife::eSatietyRestoreSpeed:
	{
		res = conditions().V_Satiety();

		TIItemContainer::iterator itb = inventory().m_belt.begin();
		TIItemContainer::iterator ite = inventory().m_belt.end();
		for( ; itb != ite; ++itb ) 
		{
			CArtefact*	artefact = smart_cast<CArtefact*>( *itb );
			if ( artefact )
			{
				res += artefact->m_fSatietyRestoreSpeed;
			}
		}
		CCustomOutfit* outfit = GetOutfit();
		if ( outfit )
		{
			res += outfit->m_fSatietyRestoreSpeed;
		}
		break;
	}
	case ALife::ePowerRestoreSpeed:
	{
		res = conditions().GetSatietyPower();

		TIItemContainer::iterator itb = inventory().m_belt.begin();
		TIItemContainer::iterator ite = inventory().m_belt.end();
		for( ; itb != ite; ++itb ) 
		{
			CArtefact*	artefact = smart_cast<CArtefact*>( *itb );
			if ( artefact )
			{
				res += artefact->m_fPowerRestoreSpeed;
			}
		}
		CCustomOutfit* outfit = GetOutfit();
		if ( outfit )
		{
			res += outfit->m_fPowerRestoreSpeed;
		}
		break;
	}
	case ALife::eBleedingRestoreSpeed:
	{
		res = conditions().change_v().m_fV_WoundIncarnation;
	
		TIItemContainer::iterator itb = inventory().m_belt.begin();
		TIItemContainer::iterator ite = inventory().m_belt.end();
		for( ; itb != ite; ++itb ) 
		{
			CArtefact*	artefact = smart_cast<CArtefact*>( *itb );
			if ( artefact )
			{
				res += artefact->m_fBleedingRestoreSpeed;
			}
		}
		CCustomOutfit* outfit = GetOutfit();
		if ( outfit )
		{
			res += outfit->m_fBleedingRestoreSpeed;
		}
		break;
	}
	}//switch

	return res;
}


void CActor::On_SetEntity()
{
	prev_cam_inert_value = psCamInert;
	if (this != Level().CurrentControlEntity())
	{
		psCamInert = cam_inert_value;
	}
	CCustomOutfit* pOutfit = GetOutfit();
	if( !pOutfit )
		g_player_hud->load_default();
	else
		pOutfit->ApplySkinModel(this, true, true);
}

void CActor::On_LostEntity()
{
	psCamInert = prev_cam_inert_value;
}
