#include "pch_script.h"
#include "../xrEngine/xr_ioconsole.h"
#include "../xrEngine/xr_ioc_cmd.h"
#include "../xrEngine/customhud.h"
#include "../xrEngine/fdemorecord.h"
#include "../xrEngine/fdemoplay.h"
#include "xrMessages.h"
#include "xrserver.h"
#include "level.h"
#include "script_debugger.h"
#include "ai_debug.h"
#include "alife_simulator.h"
#include "game_cl_base.h"
#include "game_cl_single.h"
#include "game_sv_single.h"
#include "hit.h"
#include "PHDestroyable.h"
#include "actor.h"
#include "ActorCondition.h"
#include "Actor_Flags.h"
#include "customzone.h"
#include "script_engine.h"
#include "script_engine_space.h"
#include "script_process.h"
#include "xrServer_Objects.h"
#include "ui/UIMainIngameWnd.h"
#include "PhysicsGamePars.h"
#include "phworld.h"
#include "string_table.h"
#include "autosave_manager.h"
#include "ai_space.h"
#include "ai/monsters/BaseMonster/base_monster.h"
#include "date_time.h"
#include "alife_time_manager.h"
#include "mt_config.h"
#include "ui/UIOptConCom.h"
#include "UIGameSP.h"
#include "ui/UIActorMenu.h"
#include "zone_effector.h"
#include "GameTask.h"
#include "MainMenu.h"
#include "saved_game_wrapper.h"
#include "level_graph.h"
//#include "../xrEngine/resourcemanager.h"
#include "doug_lea_memory_allocator.h"
#include "cameralook.h"
#include "character_hit_animations_params.h"
#include "inventory_upgrade_manager.h"

#include "GameSpy/GameSpy_Full.h"
#include "GameSpy/GameSpy_Patching.h"

#ifdef DEBUG
#	include "PHDebug.h"
#	include "ui/UIDebugFonts.h" 
#	include "game_graph.h"
#endif // DEBUG

#include "ai_object_location.h"
#include "xrServer_Objects_ALife_Monsters.h"

#include "hudmanager.h"
#include "player_hud.h"
#include "ui/UIMagCheck.h"

string_path		g_last_saved_game;

#ifdef DEBUG
	extern float air_resistance_epsilon;
#endif // #ifdef DEBUG

extern void show_smart_cast_stats		();
extern void clear_smart_cast_stats		();
extern void release_smart_cast_stats	();

extern	u64		g_qwStartGameTime;
extern	u64		g_qwEStartGameTime;

ENGINE_API
extern	float	psHUD_FOV_def;
extern	float	psSqueezeVelocity;
extern	int		psLUA_GCSTEP;

extern	int		x_m_x;
extern	int		x_m_z;
extern	BOOL	net_cl_inputguaranteed	;
extern	BOOL	net_sv_control_hit		;
extern	int		g_dwInputUpdateDelta	;
#ifdef DEBUG
extern	BOOL	g_ShowAnimationInfo		;
#endif // DEBUG
extern	BOOL	g_show_hud_anim_info	;	// hud animation overlay, available in Release (player_hud.cpp)
extern	BOOL	g_snd_shot_overlap	;	// shot sounds ring over each other (WeaponMagazined.cpp)
extern	int		g_snd_overlap_voices	;	// overlapping copies of one sound at full volume (HudSound.cpp)
extern	float	g_snd_overlap_fade	;	// ...and how fast the oldest fades when a new one passes the limit
extern	float	s_fLandingTime1	;	// landing state duration (Actor_Movement.cpp)
extern	float	s_fLandingTime2	;
extern	float	s_fLegsLandingHold	;	// legs hold the landing cycle (Actor_Movement.cpp)
extern	float	g_hud_anim_info_size	;
extern	BOOL	g_bShowHitSectors		;
extern	BOOL	g_bDebugDumpPhysicsStep	;
extern	ESingleGameDifficulty g_SingleGameDifficulty;
extern	BOOL	g_show_wnd_rect2			;
//-----------------------------------------------------------
extern	float	g_fTimeFactor;
extern	BOOL	b_toggle_weapon_aim;
//extern  BOOL	g_old_style_ui_hud;

extern float	g_smart_cover_factor;
extern float	g_actor_torso_yaw;		// ActorAnimation.cpp -- third-person upper-body yaw trim, degrees
extern int		g_actor_legs_relaxed;	// ActorAnimation.cpp -- 0 stock / 1 empty hands / 2 unless aiming / 3 always
extern int		g_dbg_hit_log;			// EntityCondition.cpp -- 0 off / 1 actor's hits / 2 all hits
extern float	g_actor_torso_follow_empty;	// ActorAnimation.cpp -- spine/head chase the camera with empty hands
extern float	g_actor_torso_follow_empty_pitch;	// ...its vertical half alone; -1 = tied to the line above
extern float	g_actor_torso_blend;		// ActorAnimation.cpp -- ease time for the follow-cam constant
extern float	g_actor_torso_yaw_blend;	// ActorAnimation.cpp -- ease time for the yaw correction alone
extern int		g_actor_torso_auto;			// ActorAnimation.cpp -- measured upper-body heading instead of the tables
extern int		g_actor_torso_auto_dbg;		// ActorAnimation.cpp -- log what it measures, once a second
extern int		g_actor_legs_diagonal;		// ActorAnimation.cpp -- diagonal leg cycles when moving + strafing
extern float	g_actor_walk_anim_speed;	// ActorAnimation.cpp -- third-person walk cycle playback speed
extern float	g_actor_legs_blend;			// ActorAnimation.cpp -- cross-fade speed between leg cycles
extern float	g_actor_detector_yaw;		// ActorAnimation.cpp -- live yaw trim for the +detector sets
extern int		g_actor_torso_sync_hud;		// ActorAnimation.cpp -- match the torso motion length to the hud one
extern float	g_actor_torso_sync_part;	// ActorAnimation.cpp -- max torso:legs length ratio esmSyncPart may pair
extern int		g_actor_detector_gesture;	// ActorAnimation.cpp -- play drawdevice/holsterdevice on the torso
extern int		g_actor_detector_torso;		// ActorAnimation.cpp -- "<x>+detector" torso sets while the detector is out
extern int		g_upgrades_log;
extern float	g_smart_cover_animation_speed_factor;

ENGINE_API extern float	g_console_sensitive;

void register_mp_console_commands();
//-----------------------------------------------------------

		BOOL	g_bCheckTime			= FALSE;
		int		net_cl_inputupdaterate	= 50;
		Flags32	g_mt_config				= {mtLevelPath | mtDetailPath | mtObjectHandler | mtSoundPlayer | mtAiVision | mtBullets | mtLUA_GC | mtLevelSounds | mtALife | mtMap};
#ifdef DEBUG
		Flags32	dbg_net_Draw_Flags		= {0};
#endif

#ifdef DEBUG
		BOOL	g_bDebugNode			= FALSE;
		u32		g_dwDebugNodeSource		= 0;
		u32		g_dwDebugNodeDest		= 0;
extern	BOOL	g_bDrawBulletHit;
extern	BOOL	g_bDrawFirstBulletCrosshair;

		float	debug_on_frame_gather_stats_frequency	= 0.f;
#endif
#ifdef DEBUG 
extern LPSTR	dbg_stalker_death_anim;
extern BOOL		b_death_anim_velocity;
extern BOOL		death_anim_debug;
extern BOOL		dbg_imotion_draw_skeleton;
extern BOOL		dbg_imotion_draw_velocity;
extern BOOL		dbg_imotion_collide_debug;
extern float	dbg_imotion_draw_velocity_scale;
#endif
int g_AI_inactive_time = 0;
Flags32 g_uCommonFlags;
enum E_COMMON_FLAGS{
	flAiUseTorchDynamicLights = 1
};

CUIOptConCom g_OptConCom;

#ifndef PURE_ALLOC
#	ifndef USE_MEMORY_MONITOR
#		define SEVERAL_ALLOCATORS
#	endif // USE_MEMORY_MONITOR
#endif // PURE_ALLOC

#ifdef SEVERAL_ALLOCATORS
	extern		u32 game_lua_memory_usage	();
#endif // SEVERAL_ALLOCATORS

// The hip shot's ray of the weapon in hand (player_hud::update_fire_ray): print it, in the form the hud
// section takes (hip_fire_point / hip_fire_dir), or have it taken off the barrel again.
// bake: off the first frame of anm_idle -- the weapon in hand, or every gun into $logs$\hud_fire_rays.ltx.
class CCC_HudFireRay : public IConsole_Command {
	int			m_mode;		// 0 dump, 1 resample, 2 bake, 3 bake all
public:
				CCC_HudFireRay(LPCSTR N, int mode) : IConsole_Command(N), m_mode(mode)	{ bEmptyArgsHandled = true; };
	virtual void	Execute	(LPCSTR args)
	{
		if (!g_player_hud)	return;
		switch (m_mode)
		{
		case 1:		g_player_hud->fire_ray_resample();	break;
		case 2:		g_player_hud->fire_ray_bake();		break;
		case 3:		g_player_hud->fire_ray_bake_all();	break;
		default:	g_player_hud->fire_ray_dump();		break;
		}
	}
};

// configs\ui\mag_check.ltx read again, for tuning the mag check's layout in game
class CCC_MagCheckReload : public IConsole_Command {
public:
				CCC_MagCheckReload(LPCSTR N) : IConsole_Command(N)	{ bEmptyArgsHandled = true; };
	virtual void	Execute	(LPCSTR args)	{ mag_check::Reload(); }
};

class CCC_MemStats : public IConsole_Command
{
public:
	CCC_MemStats(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = TRUE; };
	virtual void Execute(LPCSTR args) {
		Memory.mem_compact		();
		u32		_process_heap	= mem_usage_impl(nullptr, nullptr);
#ifdef SEVERAL_ALLOCATORS
		u32		_game_lua		= game_lua_memory_usage();
		u32		_render			= ::Render->memory_usage();
#endif // SEVERAL_ALLOCATORS
		int		_eco_strings	= (int)g_pStringContainer->stat_economy			();
		int		_eco_smem		= (int)g_pSharedMemoryContainer->stat_economy	();
		u32		m_base=0,c_base=0,m_lmaps=0,c_lmaps=0;
		

		//if (Device.Resources)	Device.Resources->_GetMemoryUsage	(m_base,c_base,m_lmaps,c_lmaps);
		//	Resource check moved to m_pRender
		if (Device.m_pRender) Device.m_pRender->ResourcesGetMemoryUsage(m_base,c_base,m_lmaps,c_lmaps);
		
		log_vminfo	();
		
		Msg		("* [ D3D ]: textures[%d K]", (m_base+m_lmaps)/1024);

#ifndef SEVERAL_ALLOCATORS
		Msg		("* [x-ray]: process heap[%d K]",_process_heap/1024);
#else // SEVERAL_ALLOCATORS
		Msg		("* [x-ray]: process heap[%d K], game lua[%d K], render[%d K]",_process_heap/1024,_game_lua/1024,_render/1024);
#endif // SEVERAL_ALLOCATORS

		Msg		("* [x-ray]: economy: strings[%d K], smem[%d K]",_eco_strings/1024,_eco_smem);

#ifdef DEBUG
		Msg		("* [x-ray]: file mapping: memory[%d K], count[%d]",g_file_mapped_memory/1024,g_file_mapped_count);
		dump_file_mappings	();
#endif // DEBUG
	}
};

// Master leaves the player without a hud: no interface, no crosshair. Gunslinger does the same, by
// refusing to draw the in-game hud at gd_master (ActorUtils.pas, drawingame_conditions). We hold the
// two flags off instead, so the state is honest everywhere -- the options checkboxes and the console
// report exactly what is on screen -- and refuse to let either be turned back on until the
// difficulty drops. What the player had before the lock is remembered and handed back on the way out.
// The two flags do NOT fall at the same difficulty. Gunslinger drops the crosshair one step earlier
// than the rest of the interface: CanDrawCrosshairNow (WeaponUpdate.pas:1097) is >= gd_veteran, while
// drawingame_conditions (ActorUtils.pas:3262) is >= gd_master. So each flag keeps its own threshold
// and its own saved value -- going veteran -> master must not overwrite the crosshair setting that was
// already put aside when veteran was picked.
static bool	 s_hud_lock_saved	= false;
static bool	 s_hud_draw_was		= true;
static bool	 s_xhair_lock_saved	= false;
static bool	 s_crosshair_was	= true;
// hud_info ("������������� NPC") is drawn AT the crosshair and reads the target under it, so it goes
// with the crosshair rather than with the rest of the interface -- same veteran threshold, own saved value.
static bool	 s_info_lock_saved	= false;
static bool	 s_hud_info_was		= true;
// The quick-slot panel is interface, so it follows hud_draw at master: the lock holds the flag
// CLEAR there, the slots really are gone, and the greyed checkbox has to say so. It lives on
// psActorFlags, not psHUD_Flags.
static bool	 s_qslots_lock_saved		= false;
static bool	 s_show_quick_slots_was		= true;

// GS IsTacticHudInstalled (ActorUtils.pas): an outfit upgraded with nearest_enemies_show_dist lifts the master lock
// on the interface -- GS keys it to a helmet, Clear Sky has none, so the suit carries it (Actor.cpp)
extern bool gwr_tactical_hud();

bool gwr_hud_locked_by_difficulty()
{
	return	(g_SingleGameDifficulty >= egdMaster) && !gwr_tactical_hud();
}

bool gwr_crosshair_locked_by_difficulty()
{
	return	(g_SingleGameDifficulty >= egdVeteran);
}

static void gwr_apply_hud_lock()
{
	if (gwr_hud_locked_by_difficulty())
	{
		if (!s_hud_lock_saved)
		{
			s_hud_draw_was		= !!psHUD_Flags.test(HUD_DRAW);
			s_hud_lock_saved	= true;
		}
		psHUD_Flags.set	(HUD_DRAW,		FALSE);
	}
	else if (s_hud_lock_saved)
	{
		psHUD_Flags.set	(HUD_DRAW,		s_hud_draw_was		? TRUE : FALSE);
		s_hud_lock_saved = false;
	}

	if (gwr_crosshair_locked_by_difficulty())
	{
		if (!s_xhair_lock_saved)
		{
			s_crosshair_was		= !!psHUD_Flags.test(HUD_CROSSHAIR);
			s_xhair_lock_saved	= true;
		}
		psHUD_Flags.set	(HUD_CROSSHAIR,	FALSE);
	}
	else if (s_xhair_lock_saved)
	{
		psHUD_Flags.set	(HUD_CROSSHAIR,	s_crosshair_was		? TRUE : FALSE);
		s_xhair_lock_saved = false;
	}

	// Quick slots: master plays with no interface at all, so the icons are held OFF there and the
	// player's own choice is put aside until a lower difficulty.
	if (gwr_hud_locked_by_difficulty())
	{
		if (!s_qslots_lock_saved)
		{
			s_show_quick_slots_was	= !!psActorFlags.test(AF_SHOW_QUICK_SLOTS);
			s_qslots_lock_saved		= true;
		}
		psActorFlags.set	(AF_SHOW_QUICK_SLOTS,	FALSE);
	}
	else if (s_qslots_lock_saved)
	{
		psActorFlags.set	(AF_SHOW_QUICK_SLOTS,	s_show_quick_slots_was	? TRUE : FALSE);
		s_qslots_lock_saved = false;
	}

	// ...and the NPC identification line with it (same threshold, see above).
	if (gwr_crosshair_locked_by_difficulty())
	{
		if (!s_info_lock_saved)
		{
			s_hud_info_was		= !!psHUD_Flags.test(HUD_INFO);
			s_info_lock_saved	= true;
		}
		psHUD_Flags.set	(HUD_INFO,		FALSE);
	}
	else if (s_info_lock_saved)
	{
		psHUD_Flags.set	(HUD_INFO,		s_hud_info_was		? TRUE : FALSE);
		s_info_lock_saved = false;
	}
}

// Re-checked every frame by the actor (CActor::UpdateCL): the lock now also depends on the suit he wears, and
// the suit or its upgrades can change at any moment. Idempotent -- the player's own choices are kept aside and
// put back by the lock itself.
void gwr_refresh_hud_lock()
{
	gwr_apply_hud_lock();
}

// `hud_draw` / `hud_crosshair`: an ordinary mask command that goes deaf while the lock is on, so the
// setting cannot be put back through the console either.
class CCC_HudMask : public CCC_Mask
{
	typedef CCC_Mask inherited;
	bool*	remembered;		// the player's own setting, kept aside while the lock holds the flag off
	bool	(*locked)();	// this flag's own threshold -- hud_draw and hud_crosshair differ, see above
public:
	CCC_HudMask(LPCSTR N, Flags32* V, u32 M, bool* R, bool (*L)()) :
		inherited(N, V, M), remembered(R), locked(L) {}

	virtual void Execute(LPCSTR args)
	{
		if (locked())
		{
			// still take the value down, so turning it on now means it comes back with the difficulty
			if (EQ(args,"on") || EQ(args,"1"))			*remembered = true;
			else if (EQ(args,"off") || EQ(args,"0"))	*remembered = false;
			else										{ InvalidSyntax(); return; }

			Msg("~ [%s] is fixed at this difficulty; your choice is remembered for lower ones", cName);
			return;
		}
		inherited::Execute(args);
	}

	// user.ltx must keep what the PLAYER chose, not the zero the lock is forcing -- otherwise one
	// session on master would silently turn the hud off for every difficulty afterwards.
	virtual void Save(IWriter* F)
	{
		if (locked())
		{
			F->w_printf("%s %s\r\n", cName, *remembered ? "on" : "off");
			return;
		}
		inherited::Save(F);
	}
};

// console commands
class CCC_GameDifficulty : public CCC_Token {
public:
	CCC_GameDifficulty(LPCSTR N) : CCC_Token(N,(u32*)&g_SingleGameDifficulty,difficulty_type_token)  {};
	virtual void Execute(LPCSTR args) {
		CCC_Token::Execute(args);
		gwr_apply_hud_lock();
		if (g_pGameLevel && Level().game){
//#ifndef	DEBUG
			if (GameID() != eGameIDSingle){
				Msg("For this game type difficulty level is disabled.");
				return;
			};
//#endif

			game_cl_Single* game		= smart_cast<game_cl_Single*>(Level().game); VERIFY(game);
			game->OnDifficultyChanged	();
		}
	}
	virtual void	Info	(TInfo& I)		
	{
		xr_strcpy(I,"game difficulty"); 
	}
};





#ifdef DEBUG
class CCC_ALifePath : public IConsole_Command {
public:
	CCC_ALifePath(LPCSTR N) : IConsole_Command(N)  { };
	virtual void Execute(LPCSTR args) {
		if (!ai().get_level_graph())
			Msg("! there is no graph!");
		else {
			int id1=-1, id2=-1;
			sscanf(args ,"%d %d",&id1,&id2);
			if ((-1 != id1) && (-1 != id2))
				if (_max(id1,id2) > (int)ai().game_graph().header().vertex_count() - 1)
					Msg("! there are only %d vertexes!",ai().game_graph().header().vertex_count());
				else
					if (_min(id1,id2) < 0)
						Msg("! invalid vertex number (%d)!",_min(id1,id2));
					else {
//						Sleep				(1);
//						CTimer				timer;
//						timer.Start			();
//						float				fValue = ai().m_tpAStar->ffFindMinimalPath(id1,id2);
//						Msg					("* %7.2f[%d] : %11I64u cycles (%.3f microseconds)",fValue,ai().m_tpAStar->m_tpaNodes.size(),timer.GetElapsed_ticks(),timer.GetElapsed_ms()*1000.f);
					}
			else
				Msg("! not enough parameters!");
		}
	}
};
#endif // DEBUG

class CCC_ALifeTimeFactor : public IConsole_Command {
public:
	CCC_ALifeTimeFactor(LPCSTR N) : IConsole_Command(N)  { };
	virtual void Execute(LPCSTR args) {
		float id1 = 0.0f;
		sscanf(args ,"%f",&id1);
		if (id1 < EPS_L)
			Msg("Invalid time factor! (%.4f)",id1);
		else {
			if (!OnServer())
				return;

			Level().SetGameTimeFactor(id1);
		}
	}
	
	virtual void Save(IWriter *F) {
	};

	virtual void Status(TStatus& S) {
		if (!g_pGameLevel) {
			return;
		}

		float v = Level().GetGameTimeFactor();
		xr_sprintf(S, sizeof(S),"%3.5f", v);
		while (xr_strlen(S) && ('0' == S[xr_strlen(S) - 1])) {
			S[xr_strlen(S)-1] = 0;
		}
	}
	virtual void Info(TInfo& I) {	
		if (!OnServer()) { 
			return;
		}
		float v = Level().GetGameTimeFactor();
		xr_sprintf(I,sizeof(I)," value = %3.5f", v);
	}
	virtual void fill_tips(vecTips& tips, u32 mode) {
		if (!OnServer()) {
			return;
		}

		float v = Level().GetGameTimeFactor();

		TStatus str;
		xr_sprintf(str, sizeof(str), "%3.5f  (current)  [0.0,1000.0]", v);
		tips.push_back(str);
		IConsole_Command::fill_tips(tips, mode);
	}
};

class CCC_ALifeSwitchDistance : public IConsole_Command {
public:
	CCC_ALifeSwitchDistance(LPCSTR N) : IConsole_Command(N)  { };
	virtual void Execute(LPCSTR args) {
		if ((GameID() == eGameIDSingle)  &&ai().get_alife()) {
			float id1 = 0.0f;
			sscanf(args ,"%f",&id1);
			if (id1 < 2.0f)
				Msg("Invalid online distance! (%.4f)",id1);
			else {
				NET_Packet		P;
				P.w_begin		(M_SWITCH_DISTANCE);
				P.w_float		(id1);
				Level().Send	(P,net_flags(TRUE,TRUE));
			}
		}
		else
			Log("!Not a single player game!");
	}
};

class CCC_ALifeProcessTime : public IConsole_Command {
public:
	CCC_ALifeProcessTime(LPCSTR N) : IConsole_Command(N)  { };
	virtual void Execute(LPCSTR args) {
		if ((GameID() == eGameIDSingle)  &&ai().get_alife()) {
			game_sv_Single	*tpGame = smart_cast<game_sv_Single *>(Level().Server->game);
			VERIFY			(tpGame);
			int id1 = 0;
			sscanf(args ,"%d",&id1);
			if (id1 < 1)
				Msg("Invalid process time! (%d)",id1);
			else
				tpGame->alife().set_process_time(id1);
		}
		else
			Log("!Not a single player game!");
	}
};


class CCC_ALifeObjectsPerUpdate : public IConsole_Command {
public:
	CCC_ALifeObjectsPerUpdate(LPCSTR N) : IConsole_Command(N)  { };
	virtual void Execute(LPCSTR args) {
		if ((GameID() == eGameIDSingle)  &&ai().get_alife()) {
			game_sv_Single	*tpGame = smart_cast<game_sv_Single *>(Level().Server->game);
			VERIFY			(tpGame);
			int id1 = 0;
			sscanf(args ,"%d",&id1);
			tpGame->alife().objects_per_update(id1);
		}
		else
			Log("!Not a single player game!");
	}
};

class CCC_ALifeSwitchFactor : public IConsole_Command {
public:
	CCC_ALifeSwitchFactor(LPCSTR N) : IConsole_Command(N)  { };
	virtual void Execute(LPCSTR args) {
		if ((GameID() == eGameIDSingle)  &&ai().get_alife()) {
			game_sv_Single	*tpGame = smart_cast<game_sv_Single *>(Level().Server->game);
			VERIFY			(tpGame);
			float id1 = 0;
			sscanf(args ,"%f",&id1);
			clamp(id1,.1f,1.f);
			tpGame->alife().set_switch_factor(id1);
		}
		else
			Log		("!Not a single player game!");
	}
};

//-----------------------------------------------------------------------
class CCC_DemoRecord : public IConsole_Command
{
public:

	CCC_DemoRecord(LPCSTR N) : IConsole_Command(N) {};
	virtual void Execute(LPCSTR args) {
		#ifndef	DEBUG
		if (GameID() != eGameIDSingle) 
		{
			Msg("For this game type Demo Record is disabled.");
			return;
		};
		#endif
		Console->Hide	();
		string_path		fn_; 
		strconcat		(sizeof(fn_),fn_, args, ".xrdemo");
		string_path		fn;
		FS.update_path	(fn, "$game_saves$", fn_);

		g_pGameLevel->Cameras().AddCamEffector(xr_new<CDemoRecord> (fn));
	}
};

class CCC_DemoRecordSetPos : public CCC_Vector3
{
	static Fvector p;
public:

	CCC_DemoRecordSetPos(LPCSTR N) : CCC_Vector3( N, &p, Fvector().set( -FLT_MAX, -FLT_MAX, -FLT_MAX ),Fvector().set( FLT_MAX, FLT_MAX, FLT_MAX ) ) {};
	virtual void Execute(LPCSTR args) {
		#ifndef	DEBUG
		if (GameID() != eGameIDSingle) 
		{
			Msg("For this game type Demo Record is disabled.");
			return;
		};
		#endif
		CDemoRecord::GetGlobalPosition( p );
		CCC_Vector3::Execute(args);
		CDemoRecord::SetGlobalPosition( p );
	}
	virtual void	Save	(IWriter *F)	{;}

};
Fvector CCC_DemoRecordSetPos::p = {0,0,0};

class CCC_DemoPlay : public IConsole_Command
{
public:
	CCC_DemoPlay(LPCSTR N) : 
	  IConsole_Command(N) 
	  { bEmptyArgsHandled = TRUE; };
	  virtual void Execute(LPCSTR args) {
		#ifndef	DEBUG
		if (GameID() != eGameIDSingle) 
		{
			Msg("For this game type Demo Play is disabled.");
			return;
		};
		#endif
		  if (0==g_pGameLevel)
		  {
			  Msg	("! There are no level(s) started");
		  } else {
			  Console->Hide			();
			  string_path			fn;
			  u32		loops	=	0;
			  LPSTR		comma	=	strchr(const_cast<LPSTR>(args),',');
			  if (comma)	{
				  loops			=	atoi	(comma+1);
				  *comma		=	0;	//. :)
			  }
			  strconcat			(sizeof(fn),fn, args, ".xrdemo");
			  FS.update_path	(fn, "$game_saves$", fn);
			  g_pGameLevel->Cameras().AddCamEffector(xr_new<CDemoPlay> (fn, 1.0f, loops));
		  }
	  }
};

bool valid_saved_game_name(LPCSTR file_name)
{
	LPCSTR		I = file_name;
	LPCSTR		E = file_name + xr_strlen(file_name);
	for ( ; I != E; ++I) {
		if (!strchr("/\\:*?\"<>|^()[]%",*I))
			continue;

		return	(false);
	};

	return		(true);
}

void get_files_list(xr_vector<shared_str>& files, LPCSTR dir, LPCSTR file_ext) {
	VERIFY(dir && file_ext);
	files.clear();

	FS_Path* P = FS.get_path(dir);
	P->m_Flags.set(FS_Path::flNeedRescan, TRUE);
	FS.m_Flags.set(CLocatorAPI::flNeedCheck, TRUE);
	FS.rescan_pathes();

	LPCSTR fext;
	STRCONCAT(fext, "*", file_ext);

	FS_FileSet files_set;
	FS.file_list(files_set, dir, FS_ListFiles, fext);
	u32 len_str_ext = xr_strlen( file_ext );

	FS_FileSetIt itb = files_set.begin();
	FS_FileSetIt ite = files_set.end();

	for( ; itb != ite; ++itb) {
		LPCSTR fn_ext = (*itb).name.c_str();
		VERIFY(xr_strlen(fn_ext) > len_str_ext);
		string_path fn;
		strncpy_s(fn, sizeof(fn), fn_ext, xr_strlen(fn_ext) - len_str_ext);
		files.push_back(fn);
	}
	FS.m_Flags.set(CLocatorAPI::flNeedCheck, FALSE);
}

#include "UIGameCustom.h"
#include "HUDManager.h"
class CCC_ALifeSave : public IConsole_Command {
public:
	CCC_ALifeSave(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR args) {
		
#if 0
		if (!Level().autosave_manager().ready_for_autosave()) {
			Msg		("! Cannot save the game right now!");
			return;
		}
#endif
		if(!IsGameTypeSingle()){
			Msg("for single-mode only");
			return;
		}
		if(!g_actor || !Actor()->g_Alive())
		{
			Msg("cannot make saved game because actor is dead :(");
			return;
		}

		string_path				S,S1;
		S[0]					= 0;
//.		sscanf					(args ,"%s",S);
		xr_strcpy					(S,args);
		
#ifdef DEBUG
		CTimer					timer;
		timer.Start				();
#endif
		if (!xr_strlen(S)){
			// no name = quick save: rotate through the quick save slots
			quick_save_name		(quick_save_slot_to_write(),S);
			NET_Packet			net_packet;
			net_packet.w_begin	(M_SAVE_GAME);
			net_packet.w_stringZ(S);
			net_packet.w_u8		(0);
			Level().Send		(net_packet,net_flags(TRUE));
		}else{
			if(!valid_saved_game_name(S)){
				Msg("! Save failed: invalid file name - %s", S);
				return;
			}

			NET_Packet			net_packet;
			net_packet.w_begin	(M_SAVE_GAME);
			net_packet.w_stringZ(S);
			net_packet.w_u8		(1);
			Level().Send		(net_packet,net_flags(TRUE));
		}
#ifdef DEBUG
		Msg						("Game save overhead  : %f milliseconds",timer.GetElapsed_sec()*1000.f);
#endif
		SDrawStaticStruct* _s		= HUD().GetUI()->UIGame()->AddCustomStatic("game_saved", true);
		_s->m_endTime				= Device.fTimeGlobal+3.0f;// 3sec
		string_path					save_name;
		strconcat					(sizeof(save_name),save_name,*CStringTable().translate("st_game_saved"),": ", S);
		_s->wnd()->SetText			(save_name);

		strcat					(S,".dds");
		FS.update_path			(S1,"$game_saves$",S);
		
#ifdef DEBUG
		timer.Start				();
#endif
		MainMenu()->Screenshot		(IRender_interface::SM_FOR_GAMESAVE,S1);

#ifdef DEBUG
		Msg						("Screenshot overhead : %f milliseconds",timer.GetElapsed_sec()*1000.f);
#endif
	}//virtual void Execute

	virtual void fill_tips(vecTips& tips, u32 mode) {
		get_files_list(tips, "$game_saves$", SAVE_EXTENSION);
	}

};//CCC_ALifeSave

class CCC_ALifeLoadFrom : public IConsole_Command {
public:
	CCC_ALifeLoadFrom(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR args) {
		string_path saved_game;
		strncpy_s(saved_game, sizeof(saved_game), args, _MAX_PATH - 1);

		if (!ai().get_alife()) {
			Log						("! ALife simulator has not been started yet");
			return;
		}

		if (!xr_strlen(saved_game)) {
			Log						("! Specify file name!");
			return;
		}

		if (!CSavedGameWrapper::saved_game_exist(saved_game)) {
			Msg						("! Cannot find saved game %s",saved_game);
			return;
		}

		if (!CSavedGameWrapper::valid_saved_game(saved_game)) {
			Msg						("! Cannot load saved game %s, version mismatch or saved game is corrupted",saved_game);
			return;
		}

		if ( !valid_saved_game_name(saved_game) )
		{
			Msg						("! Cannot load saved game %s, invalid file name",saved_game);
			return;
		}

/*     moved to level_network_messages.cpp
		CSavedGameWrapper			wrapper(args);
		if (wrapper.level_id() == ai().level_graph().level_id()) {
			if (Device.Paused())
				Device.Pause		(FALSE, TRUE, TRUE, "CCC_ALifeLoadFrom");

			Level().remove_objects	();

			game_sv_Single			*game = smart_cast<game_sv_Single*>(Level().Server->game);
			R_ASSERT				(game);
			game->restart_simulator	(saved_game);

			return;
		}
*/
		if(MainMenu()->IsActive())
			MainMenu()->Activate(false);

		if (Device.Paused())
			Device.Pause			(FALSE, TRUE, TRUE, "CCC_ALifeLoadFrom");

		NET_Packet					net_packet;
		net_packet.w_begin			(M_LOAD_GAME);
		net_packet.w_stringZ		(saved_game);
		Level().Send				(net_packet,net_flags(TRUE));
	}
	
	virtual void fill_tips(vecTips& tips, u32 mode) {
		get_files_list(tips, "$game_saves$", SAVE_EXTENSION);
	}

};//CCC_ALifeLoadFrom

class CCC_LoadLastSave : public IConsole_Command {
public:
					CCC_LoadLastSave	(LPCSTR N) : IConsole_Command(N)
	{
		bEmptyArgsHandled		= true;
	}

	virtual void	Execute				(LPCSTR args)
	{
		string_path saved_game = "";
		if (args) {
			strncpy_s(saved_game, sizeof(saved_game), args, _MAX_PATH - 1);
		}
		
		if (saved_game && *saved_game) {
			xr_strcpy(g_last_saved_game, saved_game);
			return;
		}

		if (!*g_last_saved_game) {
			Msg					("! cannot load last saved game since it hasn't been specified");
			return;
		}

		if (!CSavedGameWrapper::saved_game_exist(g_last_saved_game)) {
			Msg						("! Cannot find saved game %s",g_last_saved_game);
			return;
		}

		if (!CSavedGameWrapper::valid_saved_game(g_last_saved_game)) {
			Msg						("! Cannot load saved game %s, version mismatch or saved game is corrupted",g_last_saved_game);
			return;
		}

		if ( !valid_saved_game_name(g_last_saved_game) )
		{
			Msg						("! Cannot load saved game %s, invalid file name",g_last_saved_game);
			return;
		}

		string512				command;
		if (ai().get_alife()) {
			strconcat			(sizeof(command),command,"load ",g_last_saved_game);
			Console->Execute	(command);
			return;
		}

		strconcat				(sizeof(command),command,"start server(",g_last_saved_game,"/single/alife/load)");
		Console->Execute		(command);
	}
	
	virtual void	Save				(IWriter *F)
	{
		if (!*g_last_saved_game)
			return;

		F->w_printf				("%s %s\r\n",cName,g_last_saved_game); 
	}
};

class CCC_FlushLog : public IConsole_Command {
public:
	CCC_FlushLog(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR /**args/**/) {
		FlushLog();
		Msg		("* Log file has been saved successfully!");
	}
};

class CCC_ClearLog : public IConsole_Command {
public:
	CCC_ClearLog(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR) {
		LogFile->clear();
		FlushLog				();
		Msg						("* Log file has been cleaned successfully!");
	}
};

class CCC_FloatBlock : public CCC_Float {
public:
	CCC_FloatBlock(LPCSTR N, float* V, float _min=0, float _max=1) :
	  CCC_Float(N,V,_min,_max)
	  {};

	  virtual void	Execute	(LPCSTR args)
	  {
#ifdef _DEBUG
		  CCC_Float::Execute(args);
#else
		  if (!g_pGameLevel || GameID() == eGameIDSingle)
			  CCC_Float::Execute(args);
		  else
		  {
			  Msg ("! Command disabled for this type of game");
		  }
#endif
	  }
};



class CCC_Net_CL_InputUpdateRate : public CCC_Integer {
protected:
	int		*value_blin;
public:
	CCC_Net_CL_InputUpdateRate(LPCSTR N, int* V, int _min=0, int _max=999) :
	  CCC_Integer(N,V,_min,_max),
		  value_blin(V)
	  {};

	  virtual void	Execute	(LPCSTR args)
	  {
		  CCC_Integer::Execute(args);
		  if ((*value_blin > 0) && g_pGameLevel)
		  {
			  g_dwInputUpdateDelta = 1000/(*value_blin);
		  };
	  }
};


#ifdef DEBUG

class CCC_DrawGameGraphAll : public IConsole_Command {
public:
				 CCC_DrawGameGraphAll	(LPCSTR N) : IConsole_Command(N)
	{
		bEmptyArgsHandled = true;
	}

	virtual void Execute				(LPCSTR args)
	{
		if (!ai().get_level_graph())
			return;

		ai().level_graph().setup_current_level	(-1);
	}
};

class CCC_DrawGameGraphCurrent : public IConsole_Command {
public:
				 CCC_DrawGameGraphCurrent	(LPCSTR N) : IConsole_Command(N)
	{
		bEmptyArgsHandled = true;
	}

	virtual void Execute					(LPCSTR args)
	{
		if (!ai().get_level_graph())
			return;

		ai().level_graph().setup_current_level	(
			ai().level_graph().level_id()
		);
	}
};

class CCC_DrawGameGraphLevel : public IConsole_Command {
public:
				 CCC_DrawGameGraphLevel	(LPCSTR N) : IConsole_Command(N)
	{
	}

	virtual void Execute					(LPCSTR args)
	{
		if (!ai().get_level_graph())
			return;

		string256			S;
		S[0]				= 0;
		sscanf				(args,"%s",S);

		if (!*S) {
			ai().level_graph().setup_current_level	(-1);
			return;
		}

		const GameGraph::SLevel	*level = ai().game_graph().header().level(S,true);
		if (!level) {
			Msg				("! There is no level %s in the game graph",S);
			return;
		}

		ai().level_graph().setup_current_level	(level->id());
	}
};

#if defined(USE_DEBUGGER) && !defined(USE_LUA_STUDIO)
class CCC_ScriptDbg : public IConsole_Command {
public:
	CCC_ScriptDbg(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR args) {
		
		if(strstr(cName,"script_debug_break")==cName ){
		
		CScriptDebugger* d = ai().script_engine().debugger();
		if(d){
			if(d->Active())
				d->initiateDebugBreak();
			else
				Msg("Script debugger not active.");
		}else
			Msg("Script debugger not present.");
		}
		else if(strstr(cName,"script_debug_stop")==cName ){
			ai().script_engine().stopDebugger();
		}
		else if(strstr(cName,"script_debug_restart")==cName ){
			ai().script_engine().restartDebugger();
		};
	};
	

	virtual void	Info	(TInfo& I)		
	{
		if(strstr(cName,"script_debug_break")==cName )
			xr_strcpy(I,"initiate script debugger [DebugBreak] command"); 

		else if(strstr(cName,"script_debug_stop")==cName )
			xr_strcpy(I,"stop script debugger activity"); 

		else if(strstr(cName,"script_debug_restart")==cName )
			xr_strcpy(I,"restarts script debugger or start if no script debugger presents"); 
	}
};
#endif // #if defined(USE_DEBUGGER) && !defined(USE_LUA_STUDIO)

#if defined(USE_DEBUGGER) && defined(USE_LUA_STUDIO)
class CCC_ScriptLuaStudioConnect : public IConsole_Command {
public:
	CCC_ScriptLuaStudioConnect(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR args)
	{
		ai().script_engine().try_connect_to_debugger	();
	};
};

class CCC_ScriptLuaStudioDisconnect : public IConsole_Command {
public:
	CCC_ScriptLuaStudioDisconnect(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR args)
	{
		ai().script_engine().disconnect_from_debugger	();
	};
};
#endif // #if defined(USE_DEBUGGER) && defined(USE_LUA_STUDIO)

class CCC_DumpInfos : public IConsole_Command {
public:
	CCC_DumpInfos	(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void	Execute				(LPCSTR args) {
		CActor* A =smart_cast<CActor*>(Level().CurrentEntity());
		if(A)
			A->DumpInfo();
	}
	virtual void	Info	(TInfo& I)		
	{
		xr_strcpy(I,"dumps all infoportions that actor have"); 
	}
};
class CCC_DumpTasks : public IConsole_Command {
public:
	CCC_DumpTasks	(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void	Execute				(LPCSTR args) {
		CActor* A =smart_cast<CActor*>(Level().CurrentEntity());
		if(A)
			A->DumpTasks();
	}
	virtual void	Info	(TInfo& I)		
	{
		xr_strcpy(I,"dumps all tasks that actor have"); 
	}
};
#include "map_manager.h"
class CCC_DumpMap : public IConsole_Command {
public:
	CCC_DumpMap	(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void	Execute				(LPCSTR args) {
		Level().MapManager().Dump();
	}
	virtual void	Info	(TInfo& I)		
	{
		xr_strcpy(I,"dumps all currentmap locations"); 
	}

};

#include "alife_graph_registry.h"
class CCC_DumpCreatures : public IConsole_Command {
public:
	CCC_DumpCreatures	(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void	Execute				(LPCSTR args) {
		
		typedef CSafeMapIterator<ALife::_OBJECT_ID,CSE_ALifeDynamicObject>::_REGISTRY::const_iterator const_iterator;

		const_iterator I = ai().alife().graph().level().objects().begin();
		const_iterator E = ai().alife().graph().level().objects().end();
		for ( ; I != E; ++I) {
			CSE_ALifeCreatureAbstract *obj = smart_cast<CSE_ALifeCreatureAbstract *>(I->second);
			if (obj) {
				Msg("\"%s\",",obj->name_replace());
			}
		}		

	}
	virtual void	Info	(TInfo& I)		
	{
		xr_strcpy(I,"dumps all creature names"); 
	}

};



class CCC_DebugFonts : public IConsole_Command {
public:
	CCC_DebugFonts (LPCSTR N) : IConsole_Command(N) {bEmptyArgsHandled = true; }
	virtual void Execute				(LPCSTR args) {
		HUD().GetUI()->StartStopMenu( xr_new<CUIDebugFonts>(), true);		
	}
};

class CCC_DebugNode : public IConsole_Command {
public:
	CCC_DebugNode(LPCSTR N) : IConsole_Command(N)  { };

	virtual void Execute(LPCSTR args) {

		string128 param1, param2;
		_GetItem(args,0,param1,' ');
		_GetItem(args,1,param2,' ');

		u32 value1;
		u32 value2;
		
		sscanf(param1,"%u",&value1);
		sscanf(param2,"%u",&value2);
		
		if ((value1 > 0) && (value2 > 0)) {
			g_bDebugNode		= TRUE;
			g_dwDebugNodeSource	= value1;
			g_dwDebugNodeDest	= value2;
		} else {
			g_bDebugNode = FALSE;
		}
	}
};

class CCC_ShowMonsterInfo : public IConsole_Command {
public:
				CCC_ShowMonsterInfo(LPCSTR N) : IConsole_Command(N)  { };

	virtual void Execute(LPCSTR args) {

		string128 param1, param2;
		_GetItem(args,0,param1,' ');
		_GetItem(args,1,param2,' ');

		CObject			*obj = Level().Objects.FindObjectByName(param1);
		CBaseMonster	*monster = smart_cast<CBaseMonster *>(obj);
		if (!monster)	return;
		
		u32				value2;
		
		sscanf			(param2,"%u",&value2);
		monster->set_show_debug_info (u8(value2));
	}
};

void PH_DBG_SetTrackObject();
extern string64 s_dbg_trace_obj_name;
class CCC_DbgPhTrackObj : public CCC_String {
public:
	CCC_DbgPhTrackObj( LPCSTR N ) : CCC_String( N, s_dbg_trace_obj_name, sizeof(s_dbg_trace_obj_name) )  { };
	virtual void Execute(LPCSTR args/**/) {
		CCC_String::Execute( args );
			if(!xr_strcmp(args,"none"))
			{
				ph_dbg_draw_mask1.set(ph_m1_DbgTrackObject,FALSE);
				return;
			}
			ph_dbg_draw_mask1.set(ph_m1_DbgTrackObject,TRUE);
			PH_DBG_SetTrackObject();
			//CObject* O= Level().Objects.FindObjectByName(args);
			//if(O)
			//{
			//	PH_DBG_SetTrackObject(*(O->cName()));
			//	ph_dbg_draw_mask1.set(ph_m1_DbgTrackObject,TRUE);
			//}

		}
	
	//virtual void	Info	(TInfo& I)		
	//{
	//	xr_strcpy(I,"restart game fast"); 
	//}
};
#endif

class CCC_PHIterations : public CCC_Integer {
public:
		CCC_PHIterations(LPCSTR N) :
		CCC_Integer(N,&phIterations,15,50)
		{};
	  virtual void	Execute	(LPCSTR args)
	  {
		  CCC_Integer::Execute	(args);
		  dWorldSetQuickStepNumIterations(NULL,phIterations);
	  }
};

#ifdef DEBUG
class CCC_PHGravity : public IConsole_Command {
public:
		CCC_PHGravity(LPCSTR N) :
		IConsole_Command(N)
		{};
	  virtual void	Execute	(LPCSTR args)
	  {
		  if(!ph_world)	return;
#ifndef DEBUG
		  if (g_pGameLevel && Level().game && GameID() != eGameIDSingle)
		  {
			  Msg("Command is not available in Multiplayer");
			  return;
		  }
#endif
		  ph_world->SetGravity(float(atof(args)));
	  }
	  virtual void	Status	(TStatus& S)
	{	
		if(ph_world)
			xr_sprintf	(S,"%3.5f",ph_world->Gravity());
		else
			xr_sprintf	(S,"%3.5f",default_world_gravity);
		while	(xr_strlen(S) && ('0'==S[xr_strlen(S)-1]))	S[xr_strlen(S)-1] = 0;
	}
	
};
#endif // DEBUG

class CCC_PHFps : public IConsole_Command {
public:
	CCC_PHFps(LPCSTR N) :
	  IConsole_Command(N)
	  {};
	  virtual void	Execute	(LPCSTR args)
	  {
		  float				step_count = (float)atof(args);
#ifndef		DEBUG
		  clamp				(step_count,50.f,200.f);
#endif
		  CPHWorld::SetStep(1.f/step_count);
	  }
	  virtual void	Status	(TStatus& S)
	  {	
		 	xr_sprintf	(S,"%3.5f",1.f/fixed_step);	  
	  }

};

#ifdef DEBUG
extern void print_help(lua_State *L);

struct CCC_LuaHelp : public IConsole_Command {
	CCC_LuaHelp(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };

	virtual void Execute(LPCSTR args) {
		print_help(ai().script_engine().lua());
	}
};

struct CCC_ShowSmartCastStats : public IConsole_Command {
	CCC_ShowSmartCastStats(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };

	virtual void Execute(LPCSTR args) {
		show_smart_cast_stats();
	}
};

struct CCC_ClearSmartCastStats : public IConsole_Command {
	CCC_ClearSmartCastStats(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };

	virtual void Execute(LPCSTR args) {
		clear_smart_cast_stats();
	}
};
#endif

#	include "game_graph.h"
struct CCC_JumpToLevel : public IConsole_Command {
	CCC_JumpToLevel(LPCSTR N) : IConsole_Command(N)  {};

	virtual void Execute(LPCSTR level) {
		if (!ai().get_alife()) {
			Msg				("! ALife simulator is needed to perform specified command!");
			return;
		}

		GameGraph::LEVEL_MAP::const_iterator	I = ai().game_graph().header().levels().begin();
		GameGraph::LEVEL_MAP::const_iterator	E = ai().game_graph().header().levels().end();
		for ( ; I != E; ++I)
			if (!xr_strcmp((*I).second.name(),level)) {
				ai().alife().jump_to_level(level);
				return;
			}
		Msg							("! There is no level \"%s\" in the game graph!",level);
	}

	virtual void Save(IWriter *F) {
	};
	
	virtual void fill_tips(vecTips& tips, u32 mode) {
		if (!ai().get_alife()) {
			Msg("! ALife simulator is needed to perform specified command!");
			return;
		}

		GameGraph::LEVEL_MAP::const_iterator itb = ai().game_graph().header().levels().begin();
		GameGraph::LEVEL_MAP::const_iterator ite = ai().game_graph().header().levels().end();
		for ( ; itb != ite; ++itb) {
			tips.push_back((*itb).second.name());
		}
	}

};

class CCC_Script : public IConsole_Command {
public:
	CCC_Script(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = false; };
	virtual void Execute(LPCSTR args) {
		if (!xr_strlen(args)) {
			Log("* Specify script name!");
		} else {
			// rescan pathes
			FS_Path* P = FS.get_path("$game_scripts$");
			P->m_Flags.set	(FS_Path::flNeedRescan,TRUE);
			FS.rescan_pathes();
			// run script
			if (ai().script_engine().script_process(ScriptEngine::eScriptProcessorLevel))
				ai().script_engine().script_process(ScriptEngine::eScriptProcessorLevel)->add_script(args, false, true);
		}
	}

	virtual void Status(TStatus& S) {
		xr_strcpy( S, "<script_name> (Specify script name!)" );
	}

	virtual void Save(IWriter* F) {
	}

	virtual void fill_tips(vecTips& tips, u32 mode) {
		get_files_list(tips, "$game_scripts$", ".script");
	}
};

class CCC_ScriptCommand : public IConsole_Command {
public:
	CCC_ScriptCommand	(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void	Execute				(LPCSTR args) {
		if (!xr_strlen(args))
			Log("* Specify string to run!");
		else {
			if (ai().script_engine().script_process(ScriptEngine::eScriptProcessorLevel)) {
				ai().script_engine().script_process(ScriptEngine::eScriptProcessorLevel)->add_script(args,true,true);
				return;
			}

			string4096		S;
			shared_str		m_script_name = "console command";
			xr_sprintf			(S,"%s\n",args);
			int				l_iErrorCode = luaL_loadbuffer(ai().script_engine().lua(),S,xr_strlen(S),"@console_command");
			if (!l_iErrorCode) {
				l_iErrorCode = lua_pcall(ai().script_engine().lua(),0,0,0);
				if (l_iErrorCode) {
					ai().script_engine().print_output	(ai().script_engine().lua(),*m_script_name,l_iErrorCode);
					ai().script_engine().on_error		(ai().script_engine().lua());
					return;
				}
			}

			ai().script_engine().print_output	(ai().script_engine().lua(),*m_script_name,l_iErrorCode);
		}
	}//void	Execute

	virtual void Status(TStatus& S) {
		xr_strcpy(S, "<script_name.function()> (Specify script and function name!)");
	}
	
	virtual void Save( IWriter* F ) {
	}

	virtual void fill_tips(vecTips& tips, u32 mode) {
		if (mode == 1) {
			get_files_list( tips, "$game_scripts$", ".script" );
			return;
		}

		IConsole_Command::fill_tips(tips, mode);
	}
};

class CCC_TimeFactor : public IConsole_Command {
public:
					CCC_TimeFactor	(LPCSTR N) : IConsole_Command(N) {}
	virtual void	Execute			(LPCSTR args)
	{
		float				time_factor = (float)atof(args);
		clamp				(time_factor,EPS,1000.f);
		Device.time_factor	(time_factor);
	}
	virtual void	Status			(TStatus &S)
	{
		xr_sprintf	(S,sizeof(S),"%f",Device.time_factor());
	}

	virtual void	Info	(TInfo& I)
	{
		xr_strcpy				(I,"[0.001 - 1000.0]");
	}

	virtual void fill_tips(vecTips& tips, u32 mode) {
		TStatus str;
		xr_sprintf(str, sizeof(str), "%3.3f  (current)  [0.001 - 1000.0]", Device.time_factor());
		tips.push_back(str);
		IConsole_Command::fill_tips(tips, mode);
	}
};

class CCC_UI_Reload : public IConsole_Command
{
public:
	CCC_UI_Reload(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = TRUE; };
	virtual void Execute(LPCSTR args)
	{
		if (g_pGamePersistent && g_pGameLevel && Level().game)
			HUD().OnScreenRatioChanged();// перезагружаем UI через эту команду
	}
};

#include "GamePersistent.h"


class CCC_MainMenu : public IConsole_Command {
public:
	CCC_MainMenu(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR args) {

		bool bWhatToDo = TRUE;
		if( 0==xr_strlen(args) ){
			bWhatToDo = !MainMenu()->IsActive();
		};

		if( EQ(args,"on")||EQ(args,"1") )
			bWhatToDo = TRUE;

		if( EQ(args,"off")||EQ(args,"0") )
			bWhatToDo = FALSE;

		MainMenu()->Activate( bWhatToDo );
	}
};

struct CCC_StartTimeSingle : public IConsole_Command {
	CCC_StartTimeSingle(LPCSTR N) : IConsole_Command(N) {};
	virtual void	Execute	(LPCSTR args)
	{
		u32 year = 1, month = 1, day = 1, hours = 0, mins = 0, secs = 0, milisecs = 0;
		sscanf				(args,"%d.%d.%d %d:%d:%d.%d",&year,&month,&day,&hours,&mins,&secs,&milisecs);
		year				= _max(year,1);
		month				= _max(month,1);
		day					= _max(day,1);
		g_qwStartGameTime	= generate_time	(year,month,day,hours,mins,secs,milisecs);

		if (!g_pGameLevel)
			return;

		if (!Level().Server)
			return;

		if (!Level().Server->game)
			return;

//		Level().Server->game->SetGameTimeFactor(g_qwStartGameTime,g_fTimeFactor);
		Level().SetGameTimeFactor(g_qwStartGameTime,g_fTimeFactor);
	}

	virtual void	Status	(TStatus& S)
	{
		u32 year = 1, month = 1, day = 1, hours = 0, mins = 0, secs = 0, milisecs = 0;
		split_time	(g_qwStartGameTime, year, month, day, hours, mins, secs, milisecs);
		xr_sprintf		(S,"%d.%d.%d %d:%d:%d.%d",year,month,day,hours,mins,secs,milisecs);
	}
};

struct CCC_TimeFactorSingle : public CCC_Float {
	CCC_TimeFactorSingle(LPCSTR N, float* V, float _min=0.f, float _max=1.f) : CCC_Float(N,V,_min,_max) {};

	virtual void	Execute	(LPCSTR args)
	{
		CCC_Float::Execute	(args);
		
		if (!g_pGameLevel)
			return;

		if (!Level().Server)
			return;

		if (!Level().Server->game)
			return;

//		Level().Server->game->SetGameTimeFactor(g_fTimeFactor);
		Level().SetGameTimeFactor(g_fTimeFactor);
	}
};

#ifdef DEBUG
class CCC_RadioGroupMask2;
class CCC_RadioMask :public CCC_Mask
{
	CCC_RadioGroupMask2		*group;
public:
	CCC_RadioMask(LPCSTR N, Flags32* V, u32 M):
	  CCC_Mask(N,V,M)
	 {
		group=NULL;
	 }
		void	SetGroup	(CCC_RadioGroupMask2		*G)
	{
		group=G													;
	}
virtual	void	Execute		(LPCSTR args)						;
	
IC		void	Set			(BOOL V)
	  {
		  value->set(mask,V)									;
	  }

};

class CCC_RadioGroupMask2 
{
	CCC_RadioMask *mask0;
	CCC_RadioMask *mask1;
public:
	CCC_RadioGroupMask2(CCC_RadioMask *m0,CCC_RadioMask *m1)
	  {
		mask0=m0;mask1=m1;
		mask0->SetGroup(this);
		mask1->SetGroup(this);
	  }
	void	Execute	(CCC_RadioMask& m,LPCSTR args)
	{
		BOOL value=m.GetValue();
		if(value)
		{
			mask0->Set(!value);mask1->Set(!value);
		}
		m.Set(value);
	}
};


void	CCC_RadioMask::Execute	(LPCSTR args)
{
	CCC_Mask::Execute(args);
	VERIFY2(group,"CCC_RadioMask: group not set");
	group->Execute(*this,args);
}

#define CMD_RADIOGROUPMASK2(p1,p2,p3,p4,p5,p6)		\
{\
static CCC_RadioMask x##CCC_RadioMask1(p1,p2,p3);		Console->AddCommand(&x##CCC_RadioMask1);\
static CCC_RadioMask x##CCC_RadioMask2(p4,p5,p6);		Console->AddCommand(&x##CCC_RadioMask2);\
static CCC_RadioGroupMask2 x##CCC_RadioGroupMask2(&x##CCC_RadioMask1,&x##CCC_RadioMask2);\
}

struct CCC_DbgBullets : public CCC_Integer {
	CCC_DbgBullets(LPCSTR N, int* V, int _min=0, int _max=999) : CCC_Integer(N,V,_min,_max) {};

	virtual void	Execute	(LPCSTR args)
	{
		extern FvectorVec g_hit[];
		g_hit[0].clear();
		g_hit[1].clear();
		g_hit[2].clear();
		CCC_Integer::Execute	(args);
	}
};

#include "attachable_item.h"
#include "attachment_owner.h"
class CCC_TuneAttachableItem : public IConsole_Command
{
public		:
	CCC_TuneAttachableItem(LPCSTR N):IConsole_Command(N){};
	virtual void	Execute	(LPCSTR args)
	{
		if( CAttachableItem::m_dbgItem){
			CAttachableItem::m_dbgItem = NULL;	
			Msg("CCC_TuneAttachableItem switched to off");
			return;
		};

		CObject* obj = Level().CurrentViewEntity();	VERIFY(obj);
		CAttachmentOwner* owner = smart_cast<CAttachmentOwner*>(obj);
		shared_str ssss = args;
		CAttachableItem* itm = owner->attachedItem(ssss);
		if(itm){
			CAttachableItem::m_dbgItem = itm;
			Msg("CCC_TuneAttachableItem switched to ON for [%s]",args);
		}else
			Msg("CCC_TuneAttachableItem cannot find attached item [%s]",args);
	}

	virtual void	Info	(TInfo& I)
	{	
		xr_sprintf(I,"allows to change bind rotation and position offsets for attached item, <section_name> given as arguments");
	}
};

class CCC_Crash : public IConsole_Command {
public:
	CCC_Crash(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR /**args/**/) {
		VERIFY3					(false,"This is a test crash","Do not post it as a bug");
		int						*pointer = 0;
		*pointer				= 0;
	}
};

#ifdef DEBUG_MEMORY_MANAGER

class CCC_MemAllocShowStats : public IConsole_Command {
public:
	CCC_MemAllocShowStats(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR) {
		mem_alloc_show_stats	();
	}
};

class CCC_MemAllocClearStats : public IConsole_Command {
public:
	CCC_MemAllocClearStats(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR) {
		mem_alloc_clear_stats	();
	}
};

#endif // DEBUG_MEMORY_MANAGER

class CCC_DumpModelBones : public IConsole_Command {
public:
	CCC_DumpModelBones	(LPCSTR N) : IConsole_Command(N)
	{
	}
	
	virtual void Execute(LPCSTR arguments)
	{
		if (!arguments || !*arguments) {
			Msg					("! no arguments passed");
			return;
		}

		string_path				name;
		string_path				fn;

		if (0==strext(arguments))
			strconcat			(sizeof(name),name,arguments,".ogf");
		else
			xr_strcpy			(name,sizeof(name),arguments);

		if (!FS.exist(arguments) && !FS.exist(fn, "$level$", name) && !FS.exist(fn, "$game_meshes$", name)) {
			Msg					("! Cannot find visual \"%s\"",arguments);
			return;
		}

		IRenderVisual			*visual = Render->model_Create(arguments);
		IKinematics				*kinematics = smart_cast<IKinematics*>(visual);
		if (!kinematics) {
			Render->model_Delete(visual);
			Msg					("! Invalid visual type \"%s\" (not a IKinematics)",arguments);
			return;
		}

		Msg						("bones for model \"%s\"",arguments);
		for (u16 i=0, n=kinematics->LL_BoneCount(); i<n; ++i)
			Msg					("%s",*kinematics->LL_GetData(i).name);
		
		Render->model_Delete	(visual);
	}
};

extern void show_animation_stats	();

class CCC_ShowAnimationStats : public IConsole_Command {
public:
	CCC_ShowAnimationStats(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR)
	{
		show_animation_stats	();
	}
};

class CCC_InvUpgradesHierarchy : public IConsole_Command
{
public:
	CCC_InvUpgradesHierarchy(LPCSTR N) : IConsole_Command(N)	{ bEmptyArgsHandled = TRUE; };
	virtual void Execute( LPCSTR args )
	{
		if ( ai().get_alife() )
		{
			ai().alife().inventory_upgrade_manager().log_hierarchy();
		}
	}

};

class CCC_InvUpgradesCurItem : public IConsole_Command
{
public:
	CCC_InvUpgradesCurItem(LPCSTR N) : IConsole_Command(N)	{ bEmptyArgsHandled = TRUE; };
	virtual void Execute( LPCSTR args )
	{
		if ( !g_pGameLevel )
		{
			return;
		}
		CUIGameSP* ui_game_sp = smart_cast<CUIGameSP*>( HUD().GetUI()->UIGame() );
		if ( !ui_game_sp )
		{
			return;
		}
		PIItem item = ui_game_sp->ActorMenu().get_upgrade_item();
		if ( item )
		{
			item->log_upgrades();
		}
		else
		{
			Msg( "- Current item in ActorMenu is unknown!" );
		}
	}
};

class CCC_InvDropAllItems : public IConsole_Command
{
public:
	CCC_InvDropAllItems(LPCSTR N) : IConsole_Command(N)	{ bEmptyArgsHandled = TRUE; };
	virtual void Execute( LPCSTR args )
	{
		if ( !g_pGameLevel )
		{
			return;
		}
		CUIGameSP* ui_game_sp = smart_cast<CUIGameSP*>( HUD().GetUI()->UIGame() );
		if ( !ui_game_sp )
		{
			return;
		}
		int d = 0;
		sscanf( args, "%d", &d );
		if ( ui_game_sp->ActorMenu().DropAllItemsFromRuck( d == 1 ) )
		{
			Msg( "- All items from ruck of Actor is dropping now." );
		}
		else
		{
			Msg( "! ActorMenu is not in state `Inventory`" );
		}
	}
}; // CCC_InvDropAllItems

#endif // DEBUG

class CCC_DumpObjects : public IConsole_Command {
public:
	CCC_DumpObjects(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR)
	{
		Level().Objects.dump_all_objects();
	}
};

class CCC_GSCheckForUpdates : public IConsole_Command {
public:
	CCC_GSCheckForUpdates(LPCSTR N) : IConsole_Command(N)  { bEmptyArgsHandled = true; };
	virtual void Execute(LPCSTR arguments)
	{
		if (!MainMenu()) return;
		/*
		CGameSpy_Available GSA;
		shared_str result_string;
		if (!GSA.CheckAvailableServices(result_string))
		{
			Msg(*result_string);
//			return;
		};
		CGameSpy_Patching GameSpyPatching;
		*/
		bool InformOfNoPatch = true;
		if (arguments && *arguments) {
			int bInfo = 1;
			sscanf	(arguments,"%d", &bInfo);
			InformOfNoPatch = (bInfo != 0);
		}
		
//		GameSpyPatching.CheckForPatch(InformOfNoPatch);
		
		MainMenu()->GetGS()->m_pGS_Patching->CheckForPatch(InformOfNoPatch);
	}
};



class CCC_Net_SV_GuaranteedPacketMode : public CCC_Integer {
protected:
	int		*value_blin;
public:
	CCC_Net_SV_GuaranteedPacketMode(LPCSTR N, int* V, int _min=0, int _max=2) :
	  CCC_Integer(N,V,_min,_max),
		  value_blin(V)
	  {};

	  virtual void	Execute	(LPCSTR args)
	  {
		  CCC_Integer::Execute(args);
	  }
};
#ifdef	DEBUG
void DBG_CashedClear();
class CCC_DBGDrawCashedClear : public IConsole_Command {
public:
	CCC_DBGDrawCashedClear(LPCSTR N) :IConsole_Command(N)  { bEmptyArgsHandled =true; }
private:
	 virtual void	Execute	(LPCSTR args)
	 {
		
		 DBG_CashedClear();
	 }
};

#endif

class CCC_SetWeather : public IConsole_Command {
public:
	CCC_SetWeather(LPCSTR N) : IConsole_Command(N) {
	}

	virtual void Execute(LPCSTR weather_name) {
		if(!g_pGamePersistent && !OnServer()) {
			return;
		}

		if(weather_name && weather_name[0]) {
			g_pGamePersistent->Environment().SetWeather(weather_name, IsGameTypeSingle());
		}
	}

	virtual void fill_tips(vecTips &tips, u32 mode) {
		auto& cycles = g_pGamePersistent->Environment().WeatherCycles;
		for (auto& cycle : cycles) {
			tips.push_back(cycle.first);
		}

		IConsole_Command::fill_tips(tips, mode);
	}

	virtual void Info(TInfo &I) {
		xr_strcpy(I, "Set new weather");
	}
};

// set_time HH.MM (or HH:MM, or just HH): the clock forward to the next such time of day -- today if it is still ahead,
// otherwise tomorrow. Forward only, the way sleeping moves it (level.change_game_time): A-Life, the weather
// and the quests' timers all see time pass, nothing is taken back.
class CCC_SetTime : public IConsole_Command {
public:
	CCC_SetTime(LPCSTR N) : IConsole_Command(N) {}

	virtual void Execute(LPCSTR args) {
		if (!g_pGameLevel || !ai().get_alife()) {
			Msg("! set_time: no game running");
			return;
		}
		game_sv_Single* game = smart_cast<game_sv_Single*>(Level().Server ? Level().Server->game : nullptr);
		if (!game) {
			Msg("! set_time: single player only");
			return;
		}
		int h = -1, m = 0;
		char tail = 0;
		const bool parsed	= sscanf(args, "%d.%d", &h, &m) == 2 || sscanf(args, "%d:%d", &h, &m) == 2 ||
							  (sscanf(args, "%d%c", &h, &tail) == 1 && (m = 0, true));	// just the hour: "12"
		if (!parsed || h < 0 || h > 23 || m < 0 || m > 59) {
			Msg("! set_time: expected HH.MM or HH, e.g. set_time 06.30 / set_time 12");
			return;
		}
		u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, ms = 0;
		split_time(Level().GetGameTime(), year, month, day, hours, mins, secs, ms);
		const u32 now_ms	= ((hours * 60 + mins) * 60 + secs) * 1000 + ms;
		const u32 want_ms	= u32(h * 60 + m) * 60 * 1000;
		const u32 day_ms	= 24 * 60 * 60 * 1000;
		const u32 delta		= (want_ms + day_ms - now_ms) % day_ms;
		if (!delta)
			return;
		g_pGamePersistent->Environment().ChangeGameTime(float(delta) / 1000.f);
		game->alife().time_manager().change_game_time(delta);
		Msg("- set_time: %02d.%02d (+%u min)", h, m, (delta + 30000) / 60000);
	}

	virtual void Status(TStatus& S) {
		if (!g_pGameLevel || !Level().game) {
			xr_strcpy(S, "no game");
			return;
		}
		u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, ms = 0;
		split_time(Level().GetGameTime(), year, month, day, hours, mins, secs, ms);
		xr_sprintf(S, "%02d.%02d", hours, mins);
	}

	virtual void Info(TInfo& I) {
		xr_strcpy(I, "set the time of day, HH.MM or HH (moves forward, to tomorrow if already past)");
	}
};

class CCC_ReceiveInfo : public IConsole_Command {
public:
	CCC_ReceiveInfo(LPCSTR N) : IConsole_Command(N) {
	}

	virtual void Execute(LPCSTR info_id) override {
		if (g_pGameLevel == nullptr) {
			return;
		}

		auto actor = smart_cast<CActor*>(Level().CurrentEntity());
		if (actor != nullptr) {
			actor->OnReceiveInfo(info_id);
		}
	}
};

class CCC_DisableInfo : public IConsole_Command {
public:
	CCC_DisableInfo(LPCSTR N) : IConsole_Command(N) {
	}

	virtual void Execute(LPCSTR info_id) override {
		if (g_pGameLevel == nullptr) {
			return;
		}

		auto actor = smart_cast<CActor*>(Level().CurrentEntity());
		if (actor != nullptr) {
			actor->OnDisableInfo(info_id);
		}
	}
};

class CCC_GiveMoney : public IConsole_Command {
public:
	CCC_GiveMoney(LPCSTR N) : IConsole_Command(N) {
	}

	virtual void Execute(LPCSTR money) override {
		if (g_pGameLevel == nullptr) {
			return;
		}

		auto actor = smart_cast<CActor*>(Level().CurrentEntity());
		if (actor != nullptr) {
			actor->set_money(actor->get_money() + atoi(money), true);
		}
	}
};

// Testing the actor's condition and the screen effects that follow it: g_set_health / g_set_stamina /
// g_set_bleed <value> set the health, the stamina and the bleeding (the BleedingSpeed() scale: one wound of
// that size) outright. No argument prints the current value.
class CCC_SetActorCondition : public IConsole_Command {
public:
	enum EWhat { eHealth, eStamina, eBleed };
	CCC_SetActorCondition(LPCSTR N, EWhat what) : IConsole_Command(N), m_what(what) {
		bEmptyArgsHandled = true;
	}

	virtual void Execute(LPCSTR args) override {
		CActor* actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentEntity()) : nullptr;
		if (!actor) {
			Msg("! %s: no actor", cName);
			return;
		}
		CActorCondition& c = actor->conditions();
		if (!args || !*args) {
			Msg("%s = %.3f", cName, current(c));
			return;
		}
		float v = (float)atof(args);
		switch (m_what) {
		case eHealth:	clamp(v, 0.f, c.GetMaxHealth());	c.SetHealth(v);				break;
		case eStamina:	clamp(v, 0.f, 1.f);					c.ChangePower(v - c.GetPower());	break;
		case eBleed:	clamp(v, 0.f, 10.f);				c.SetBleedingSpeed(v);		break;
		}
		Msg("%s = %.3f", cName, current(c));
	}

	virtual void Info(TInfo& I) override {
		xr_strcpy(I, m_what == eBleed ? "bleeding speed, 0 = none (0.75 = the full screen effect)" : "0..1");
	}

private:
	float current(CActorCondition& c) const {
		return m_what == eHealth ? c.GetHealth() : m_what == eStamina ? c.GetPower() : c.BleedingSpeed();
	}
	EWhat m_what;
};

class CCC_GSpawn : public IConsole_Command {
public:
	CCC_GSpawn(LPCSTR N) : IConsole_Command(N) {
	}

	virtual void Execute(LPCSTR args) override {
		if (g_pGameLevel == nullptr) {
			return;
		}

		auto actor = smart_cast<CActor*>(Level().CurrentEntity());
		if (actor == nullptr) {
			return;
		}

		if (!pSettings->section_exist(args)) {
			Msg("! Can't find section: %s", args);
			return;
		}

		Fvector3 point = point.mad(Device.vCameraPosition, Device.vCameraDirection, HUD().GetCurrentRayQuery().range);
		auto tpGame = smart_cast<game_sv_Single*>(Level().Server->game);
		if (tpGame != nullptr) {
			auto item = tpGame->alife().spawn_item(args, point, 0, actor->ai_location().game_vertex_id(), u16(-1));
			item->cast_alife_object()->use_ai_locations(false);

			auto anomaly = item->cast_anomalous_zone();
			if (anomaly != nullptr) {
				CShapeData::shape_def _shape{};
				_shape.data.sphere.P.set(0.0f, 0.0f, 0.0f);
				_shape.data.sphere.R = 3;
				_shape.type = CShapeData::cfSphere;

				anomaly->assign_shapes(&_shape, 1);
				anomaly->m_owner_id = u32(-1);
				anomaly->m_space_restrictor_type = RestrictionSpace::eRestrictorTypeNone;
			}
		}
	}

	virtual void fill_tips(vecTips& tips, u32 mode) override {
		if (!ai().get_alife()) {
			Msg("! ALife simulator is needed to perform specified command!");
			return;
		}

		for (const auto& section : pSettings->sections()) {
			if (section->line_exist("class")) {
				tips.push_back(section->Name.c_str());
			}
		}
		std::sort(tips.begin(), tips.end());
	}
};

extern CSE_Abstract* CALifeSimulator__spawn_item2(CALifeSimulator* self_, LPCSTR section, const Fvector& position,
	u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id, ALife::_OBJECT_ID id_parent);

class CCC_GSpawnToInventory : public IConsole_Command {
public:
	CCC_GSpawnToInventory(LPCSTR N) : IConsole_Command(N) {
	}

	virtual void Execute(LPCSTR args) override {
		if (g_pGameLevel == nullptr) {
			return;
		}

		auto actor = smart_cast<CActor*>(Level().CurrentEntity());
		if (actor == nullptr) {
			return;
		}

		if (!pSettings->section_exist(args)) {
			Msg("! Can't find section: %s", args);
			return;
		}

		auto tpGame = smart_cast<game_sv_Single*>(Level().Server->game);
		if (tpGame != nullptr) {
			CALifeSimulator__spawn_item2(&tpGame->alife(), args, actor->Position(), actor->ai_location().level_vertex_id(),
				actor->ai_location().game_vertex_id(), actor->ID());
		}
	}

	virtual void fill_tips(vecTips& tips, u32 mode) override {
		if (!ai().get_alife()) {
			Msg("! ALife simulator is needed to perform specified command!");
			return;
		}

		for (const auto& section : pSettings->sections()) {
			if (section->line_exist("cost") && section->line_exist("inv_weight")) {
				tips.push_back(section->Name.c_str());
			}
		}

		std::sort(tips.begin(), tips.end());
	}
};

// A runtime-only integer console command: same as CCC_Integer but its Save() is a no-op, so it is NEVER
// written to user.ltx (for temporary debug toggles the player sets by hand each session).
class CCC_DbgInteger : public CCC_Integer
{
public:
	CCC_DbgInteger(LPCSTR N, int* V, int _min, int _max) : CCC_Integer(N, V, _min, _max) {}
	virtual void Save(IWriter*) {}		// debug-only: not persisted
};

// Where am I, and what am I looking at? Prints the camera position and the point where the crosshair
// meets STATIC geometry. Compiled levels keep no object names -- only geometry -- so a world position
// is the only address a level surface has: it is what the level tools take to pick the visual out of
// level/level.geom (baked hemi patching, see the black-surface work).
bool dbg_queue_tutorial(LPCSTR name);	// GamePersistent.cpp

// dbg_tutorial <name>: show a tutorial / on-screen hint from game_tutorials.xml (e.g. squad_order_hint)
// as soon as the console is closed, without playing up to the moment that shows it.
class CCC_DbgTutorial : public IConsole_Command
{
public:
	CCC_DbgTutorial(LPCSTR N) : IConsole_Command(N) {}
	virtual void Save(IWriter*)	{}		// not something to replay from user.ltx at startup
	virtual void Execute(LPCSTR args)
	{
		string256	name;
		name[0]		= 0;
		sscanf		(args, "%255s", name);
		if (!name[0])					{ Msg("~ dbg_tutorial: give a name from game_tutorials.xml, e.g. squad_order_hint"); return; }
		if (!g_pGameLevel)				{ Msg("~ dbg_tutorial: no level"); return; }
		if (!dbg_queue_tutorial(name))	{ Msg("! dbg_tutorial: no tutorial '%s' in game_tutorials.xml", name); return; }
		Msg			("~ dbg_tutorial: '%s' starts when the console is closed", name);
	}
	virtual void Info(TInfo& I)	{ xr_strcpy(I, "show a tutorial from game_tutorials.xml, e.g. squad_order_hint"); }
};

class CCC_LookAt : public IConsole_Command
{
public:
	CCC_LookAt(LPCSTR N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
	virtual void Save(IWriter*)	{}		// a diagnostic has no business being written into user.ltx and replayed at startup
	virtual void Execute(LPCSTR)
	{
		// g_pGameLevel first: user.ltx is replayed at startup, long before a level exists, and
		// Level() would dereference nothing.
		if (!g_pGameLevel || !Level().bReady || !Actor())	{ Msg("~ look_at: no level"); return; }
		const Fvector& P = Device.vCameraPosition;
		const Fvector& D = Device.vCameraDirection;
		// BOTH kinds, and say which: a black object under the crosshair may well be a dynamic one,
		// and those take no part in the level's baked lighting -- they are lit through the hemi cube
		// / light track instead, so pointing the level tools at the static surface behind them is a
		// wild goose chase (it happened once).
		collide::rq_result	RQ;
		// ...ignoring the actor: the camera sits inside his own collision, so every trace would end
		// on him at 0.00 m otherwise.
		if (Level().ObjectSpace.RayPick(P, D, 500.f, collide::rqtBoth, RQ, Actor()))
		{
			Fvector hit;	hit.mad(P, D, RQ.range);
			CGameObject* GO = smart_cast<CGameObject*>(RQ.O);
			Msg("~ look_at: hit (%.2f, %.2f, %.2f)  dist %.2f m  %s%s%s   camera (%.2f, %.2f, %.2f)  actor (%.2f, %.2f, %.2f)",
				hit.x, hit.y, hit.z, RQ.range,
				RQ.O ? "DYNAMIC " : "static geometry",
				GO ? GO->cName().c_str() : (RQ.O ? "<object>" : ""),
				GO ? GO->cNameSect().c_str() : "",
				P.x, P.y, P.z,
				Actor()->Position().x, Actor()->Position().y, Actor()->Position().z);
		}
		else
			Msg("~ look_at: nothing within 500 m; camera (%.2f, %.2f, %.2f)", P.x, P.y, P.z);
	}
};

// THE SCOPE MODE (the video options' list): 0 = real PiP -- the 3D lens, the world drawn again at the optic's
// power (AF_LENS_3D, CWeapon::IsLensedScope); 1 = fake 3D -- the lens-off prism mode, the weapon stays and the
// eyepiece shows the zoomed world (CWeapon::IsScopePrismCfg); 2 = the stock full-screen 2D picture. R1 has the
// render target for neither 3D way: there it reads 2D, while the choice itself is kept for the other renderers
// (Save writes it, not what R1 reports).
u32			g_scope_mode		= 0;
xr_token	scope_mode_token[]	= {
	{ "ui_mm_scope_pip",	0 },
	{ "ui_mm_scope_fake3d",	1 },
	{ "ui_mm_scope_2d",		2 },
	{ 0,					0 }
};

static bool scope_mode_r1_running()
{
	return	::Render && ::Render->get_generation() == IRender_interface::GENERATION_R1;
}

class CCC_ScopeMode : public CCC_Token
{
public:
	CCC_ScopeMode(LPCSTR N) : CCC_Token(N, &g_scope_mode, scope_mode_token) {}
	virtual void	Execute	(LPCSTR args)
	{
		CCC_Token::Execute	(args);
		psActorFlags.set	(AF_LENS_3D, g_scope_mode == 0);
	}
	virtual void	Status	(TStatus& S)
	{
		if (scope_mode_r1_running())	{ xr_strcpy(S, "ui_mm_scope_2d"); return; }
		CCC_Token::Status	(S);
	}
	virtual void	Save	(IWriter* F)
	{
		TStatus		S;
		CCC_Token::Status	(S);
		F->w_printf			("%s %s\r\n", cName, S);
	}
};

// The old switch (lens_enabled on / off), for a user.ltx written before the list: on = real PiP, off = fake 3D.
// Not saved -- scope_mode is, and comes after it in the file, so it has the last word.
class CCC_LensEnabledCompat : public IConsole_Command
{
public:
	CCC_LensEnabledCompat(LPCSTR N) : IConsole_Command(N) {}
	virtual void	Execute	(LPCSTR args)
	{
		const bool on		= (0 == xr_strcmp(args, "on")) || (0 == xr_strcmp(args, "1"));
		g_scope_mode		= on ? 0 : 1;
		psActorFlags.set	(AF_LENS_3D, on);
	}
	virtual void	Status	(TStatus& S)	{ xr_strcpy(S, (g_scope_mode == 0) ? "on" : "off"); }
	virtual void	Info	(TInfo& I)		{ xr_strcpy(I, "on/off -- old name, use scope_mode"); }
	virtual void	Save	(IWriter* F)	{}
};

void CCC_RegisterCommands()
{
	// options
	g_OptConCom.Init();

	CMD1(CCC_LookAt,	"look_at");
	CMD1(CCC_DbgTutorial,	"dbg_tutorial");

	CMD1(CCC_SetWeather, "set_weather");
	CMD1(CCC_SetTime, "set_time");
	CMD1(CCC_ReceiveInfo, "g_info");
	CMD1(CCC_DisableInfo, "d_info");
	CMD1(CCC_GiveMoney, "g_money");
	CMD2(CCC_SetActorCondition, "g_set_health",	CCC_SetActorCondition::eHealth);
	CMD2(CCC_SetActorCondition, "g_set_stamina",	CCC_SetActorCondition::eStamina);
	CMD2(CCC_SetActorCondition, "g_set_bleed",	CCC_SetActorCondition::eBleed);

	CMD1(CCC_GSpawn, "g_spawn");
	CMD1(CCC_GSpawnToInventory, "g_spawn_inv");

	CMD1(CCC_MemStats,			"stat_memory"			);
	// game
	psActorFlags.set(AF_ALWAYSRUN, true);
	// Defaults below were taken from the working user.ltx (2026-08-09) so a fresh profile comes up
	// the way the mod is actually played, instead of depending on a saved console state.
	// The 3D PDA is what this mod ships; the option falls back to the stock full-screen one. It
	// reopens in whatever state it was left (savezoom) rather than always jumping to the face.
	psActorFlags.set(AF_PDA_3D, true);
	psActorFlags.set(AF_PDA_AUTOZOOM, false);
	psActorFlags.set(AF_PDA_SAVEZOOM, true);
	// NPC laser sights and the 3D PiP scope lens both on -- the lens is a headline feature of this
	// mod; the options checkbox falls back to the stock full-screen 2D scope picture.
	psActorFlags.set(AF_NPC_LASERS, true);
	psActorFlags.set(AF_LENS_3D, true);
	// CoP's press-any-key gate at the end of a load ships OFF here; the options checkbox turns it on.
	psActorFlags.set(AF_KEYPRESS_ON_START, false);
	// Discord Rich Presence on by default -- it costs nothing when Discord is not installed
	// (the dll is simply never found) and the video options carry the switch.
	psActorFlags.set(AF_DISCORD_RPC, true);
	// Shot queue ON by default = the stock behaviour: a trigger pull that lands inside the post-shot gap
	// is REMEMBERED and fires the moment the gap ends, instead of being thrown away. Dropping it made
	// click-firing a semi-auto slower than its own rpm -- a press even slightly early was eaten and the
	// player waited out another whole cycle (user 2026-08-29, tt33 / vintorez_nimble). Weapons that must
	// NOT queue -- a long gap would let the round out seconds after the click, i.e. the gauss with
	// recharge_time = 3 -- opt out per weapon in config with `shot_queue = false`.
	psActorFlags.set(AF_WPN_SHOT_QUEUE, true);
	CMD3(CCC_Mask,				"g_always_run",			&psActorFlags,	AF_ALWAYSRUN);
	CMD1(CCC_GameDifficulty,	"g_game_difficulty"		);

	CMD3(CCC_Mask,				"g_backrun",			&psActorFlags,	AF_RUN_BACKWARD);

	// alife
#ifdef DEBUG
	CMD1(CCC_ALifePath,			"al_path"				);		// build path
#endif // DEBUG
	
	CMD1(CCC_ALifeSave,			"save"					);		// save game
	CMD1(CCC_ALifeLoadFrom,		"load"					);		// load game from ...
	CMD1(CCC_LoadLastSave,		"load_last_save"		);		// load last saved game from ...

	CMD1(CCC_FlushLog,			"flush"					);		// flush log
	CMD1(CCC_ClearLog,			"clear_log"				);
	CMD1(CCC_UI_Reload,			"ui_reload"				);	// перезагрузка UI

#ifndef MASTER_GOLD
	CMD1(CCC_ALifeTimeFactor,		"al_time_factor"		);		// set time factor
	CMD1(CCC_ALifeSwitchDistance,	"al_switch_distance"	);		// set switch distance
	CMD1(CCC_ALifeProcessTime,		"al_process_time"		);		// set process time
	CMD1(CCC_ALifeObjectsPerUpdate,	"al_objects_per_update"	);		// set process time
	CMD1(CCC_ALifeSwitchFactor,		"al_switch_factor"		);		// set switch factor
#endif // MASTER_GOLD


	CMD3(CCC_Mask,				"hud_weapon",			&psHUD_Flags,	HUD_WEAPON);
	{ static CCC_HudMask x_hud_info("hud_info", &psHUD_Flags, HUD_INFO, &s_hud_info_was, gwr_crosshair_locked_by_difficulty);
	  Console->AddCommand(&x_hud_info); }

	// these two are held off by difficulty and refuse to be switched back on -- see CCC_HudMask.
	// hud_draw goes at master, hud_crosshair already at veteran (Gunslinger's own two thresholds).
	// (registered by hand: CMD4 takes exactly four arguments and the predicate is a fifth)
	{ static CCC_HudMask x_hud_draw("hud_draw", &psHUD_Flags, HUD_DRAW, &s_hud_draw_was, gwr_hud_locked_by_difficulty);
	  Console->AddCommand(&x_hud_draw); }
	// hud
	psHUD_Flags.set(HUD_CROSSHAIR,		true);
	psHUD_Flags.set(HUD_WEAPON,			true);
	psHUD_Flags.set(HUD_DRAW,			true);
	psHUD_Flags.set(HUD_INFO,			true);

	{ static CCC_HudMask x_hud_crosshair("hud_crosshair", &psHUD_Flags, HUD_CROSSHAIR, &s_crosshair_was, gwr_crosshair_locked_by_difficulty);
	  Console->AddCommand(&x_hud_crosshair); }
	CMD3(CCC_Mask,				"hud_crosshair_dist",	&psHUD_Flags,	HUD_CROSSHAIR_DIST);

	CMD4(CCC_Float,				"hud_fov",				&psHUD_FOV_def,	0.1f,	1.0f);
	CMD4(CCC_Float,				"fov",					&g_fov,			5.0f,	180.0f);

	// global trim on top of the per-set [actor_torso_yaw] correction, degrees -- for dialling the
	// third-person upper-body twist in without a rebuild (see torso_yaw_fix in ActorAnimation.cpp)
	CMD4(CCC_Float,				"actor_torso_yaw",		&g_actor_torso_yaw,	-90.0f,	90.0f);
	// third-person stance, legs AND torso together: 0 = stock braced, 1 = relaxed with nothing in
	// hand, 2 = relaxed until aiming, 3 = relaxed always. No effect without a pack that ships it.
	CMD4(CCC_Integer,			"actor_legs_relaxed",	&g_actor_legs_relaxed,	0,	3);
	// temporary balance aid: one log line per hit (victim, bone, ap, power, health lost and left);
	// 1 = hits the actor deals or takes, 2 = every hit
	CMD4(CCC_Integer,			"dbg_hit_log",			&g_dbg_hit_log,			0,	2);
	// how much the spine/head chase the camera with NOTHING in hand (0 = not at all, current default)
	CMD4(CCC_Float,				"actor_torso_follow_empty",	&g_actor_torso_follow_empty,	0.0f,	1.0f);
	CMD4(CCC_Float,				"actor_torso_follow_empty_pitch",&g_actor_torso_follow_empty_pitch,	-1.0f,	1.0f);
	// seconds to ease the upper-body constants when they change (0 = snap, i.e. stock behaviour)
	CMD4(CCC_Float,				"actor_torso_blend",	&g_actor_torso_blend,	0.0f,	2.0f);
	// separate, much shorter ease for the yaw correction (0 = snap); sharing the one above made
	// every per-action correction roll in and out over a second, which reads as a swing
	CMD4(CCC_Float,				"actor_torso_yaw_blend",&g_actor_torso_yaw_blend,	0.0f,	1.0f);
	CMD4(CCC_Integer,			"actor_torso_auto_dbg",	&g_actor_torso_auto_dbg,	0,	1);
	// 1 = the third-person barrel (or face) is turned onto the view by measurement every frame, 0 = the old
	// per-set [actor_torso_yaw] table
	CMD4(CCC_Integer,			"actor_torso_auto",		&g_actor_torso_auto,	0,	1);
	// diagonal leg cycles while moving + strafing: 0 = off (stock), 1 = relaxed stance only, 2 = always
	CMD4(CCC_Integer,			"actor_legs_diagonal",	&g_actor_legs_diagonal,	0,	2);
	// playback speed of the third-person WALK cycles, legs and torso together (1.0 = as authored)
	CMD4(CCC_Float,				"actor_walk_anim_speed",&g_actor_walk_anim_speed,	0.25f,	4.0f);
	// cross-fade between leg cycles: 0 = the speed baked into the motion (stock), lower = longer
	CMD4(CCC_Float,				"actor_legs_blend",		&g_actor_legs_blend,		0.0f,	10.0f);
	// degrees, applied only while a "<x>+detector" torso set is playing -- for dialling it in game
	CMD4(CCC_Float,				"actor_detector_yaw",	&g_actor_detector_yaw,	-90.0f,	90.0f);
	// scale the third-person torso motion so it ends with the first-person one (1 = on)
	CMD4(CCC_Integer,			"actor_torso_sync_hud",	&g_actor_torso_sync_hud,	0,	1);
	// esmSyncPart pairs the torso phase to the legs: largest torso:legs length ratio still treated as
	// a pair (0 = stock, sync whatever the flags say -- that is what made the aim stance vibrate)
	CMD4(CCC_Float,				"actor_torso_sync_part",&g_actor_torso_sync_part,	0.0f,	100.0f);
	// play the device draw/holster torso gesture at all (0 = hold the idle through it)
	CMD4(CCC_Integer,			"actor_detector_gesture",&g_actor_detector_gesture,	0,	1);
	// third-person torso sets for "weapon + detector in the other hand" (0 = weapon's own set)
	CMD4(CCC_Integer,			"actor_detector_torso",	&g_actor_detector_torso,	0,	1);

	// Demo
	CMD1(CCC_DemoPlay,			"demo_play"				);
	CMD1(CCC_DemoRecord,		"demo_record"			);
	CMD1(CCC_DemoRecordSetPos,	"demo_set_cam_position"	);
	
#ifndef MASTER_GOLD
	// ai
	CMD3(CCC_Mask,				"mt_ai_vision",			&g_mt_config,	mtAiVision);
	CMD3(CCC_Mask,				"mt_level_path",		&g_mt_config,	mtLevelPath);
	CMD3(CCC_Mask,				"mt_detail_path",		&g_mt_config,	mtDetailPath);
	CMD3(CCC_Mask,				"mt_object_handler",	&g_mt_config,	mtObjectHandler);
	CMD3(CCC_Mask,				"mt_sound_player",		&g_mt_config,	mtSoundPlayer);
	CMD3(CCC_Mask,				"mt_bullets",			&g_mt_config,	mtBullets);
	CMD3(CCC_Mask,				"mt_script_gc",			&g_mt_config,	mtLUA_GC);
	CMD3(CCC_Mask,				"mt_level_sounds",		&g_mt_config,	mtLevelSounds);
	CMD3(CCC_Mask,				"mt_alife",				&g_mt_config,	mtALife);
	CMD3(CCC_Mask,				"mt_map",				&g_mt_config,	mtMap);
#endif // MASTER_GOLD

#ifndef MASTER_GOLD
	CMD3(CCC_Mask,				"ai_obstacles_avoiding",		&psAI_Flags,			aiObstaclesAvoiding);
	CMD3(CCC_Mask,				"ai_obstacles_avoiding_static",	&psAI_Flags,			aiObstaclesAvoidingStatic);
	CMD3(CCC_Mask,				"ai_use_smart_covers",			&psAI_Flags,			aiUseSmartCovers);
	CMD3(CCC_Mask,				"ai_use_smart_covers_animation_slots", &psAI_Flags,		(u32)aiUseSmartCoversAnimationSlot);
	CMD4(CCC_Float,				"ai_smart_factor",				&g_smart_cover_factor,	0.f, 1000000.f);
	CMD3(CCC_Mask,				"ai_dbg_lua",					&psAI_Flags,			aiLua);
#endif // MASTER_GOLD

	// weapon/slot-switch block for animated item-use (must be OUTSIDE #ifdef DEBUG so it exists in Release)
	{
		extern int g_block_wpn_switch;
		CMD4(CCC_Integer,		"g_block_wpn_switch",	&g_block_wpn_switch,	0, 1);
		extern int g_surge_active;
		CMD4(CCC_Integer,		"g_surge_active",		&g_surge_active,		0, 1);
		// camera-recoil diagnostic: logs the recoil block and every per-frame pitch delta (degrees)
		extern int g_ctrl_dbg;
		CMD4(CCC_Integer,		"g_ctrl_dbg",			&g_ctrl_dbg,			0, 1);
		extern int g_recoil_dbg;
		CMD4(CCC_Integer,		"g_recoil_dbg",			&g_recoil_dbg,			0, 1);
		extern float g_surge_time;
		CMD4(CCC_Float,			"g_surge_time",			&g_surge_time,			1.f, 600.f);
		// 0 = don't draw the (full-screen) PDA window, so the 3D PDA hud model is visible
		extern int g_pda_draw_ui;
		CMD4(CCC_Integer,		"g_pda_draw_ui",		&g_pda_draw_ui,			0, 1);
		// 3D PDA cursor "joystick": how often the mouse travel is classified into a direction, and
		// how much travel is needed before the hand leaves the centred idle
		extern int g_pda_cursor_period;
		CMD4(CCC_Integer,		"g_pda_cursor_period",	&g_pda_cursor_period,	1, 500);
		extern int g_pda_cursor_treshold;
		CMD4(CCC_Integer,		"g_pda_cursor_treshold",&g_pda_cursor_treshold,	1, 200);
		extern int g_pda_dbg;
		CMD4(CCC_Integer,		"g_pda_dbg",			&g_pda_dbg,				0, 1);
		extern int g_pda_use_clicks;
		CMD4(CCC_Integer,		"g_pda_use_clicks",		&g_pda_use_clicks,		0, 1);
		// 3D PDA screen aspect: map icons and the map canvas are pre-narrowed for the MONITOR,
		// but the model screen shows the capture at its own proportion, so that is walked back
		// there. 0.75 = no compensation, 1.0 = full undo; 0.87 matched by eye.
		extern float g_pda_map_kx;
		CMD4(CCC_Float,			"g_pda_map_kx",			&g_pda_map_kx,			0.1f, 4.0f);
		// same, but for the map CANVAS and the spacing between icons (0.75 = leave it alone)
		extern float g_pda_map_body_kx;
		CMD4(CCC_Float,			"g_pda_map_body_kx",	&g_pda_map_body_kx,		0.1f, 4.0f);
		// trim for the active side-quest highlight ring: it already follows g_pda_map_kx, this is
		// a multiplier ON TOP of that, so 1.0 = exactly as wide as the icon it wraps
		extern float g_pda_border_kx;
		CMD4(CCC_Float,			"g_pda_border_kx",		&g_pda_border_kx,		0.1f, 4.0f);
		// GS options (gunsl_config.pas): pda_autozoom = the PDA opens already at the face rather than
		// held down in the hand; pda_savezoomstate = ignore that and reopen it the way it was last left.
		// Names kept GS's so the two mods' user.ltx read the same. CCC_Mask, not CCC_Integer -- that is
		// what an options-menu checkbox binds to (same as g_autoreload / hud_crosshair right below).
		CMD3(CCC_Mask,			"pda_autozoom",			&psActorFlags,	AF_PDA_AUTOZOOM);
		CMD3(CCC_Mask,			"pda_savezoomstate",	&psActorFlags,	AF_PDA_SAVEZOOM);
		// master switch: 1 = the 3D PDA in the hands, 0 = the stock full-screen window.
		// The two options above only mean anything while this is on.
		CMD3(CCC_Mask,			"pda_3d",				&psActorFlags,	AF_PDA_3D);
		// GS npc_lasers: on = an NPC-carried weapon keeps its laser beam lit, off = it goes out when the
		// weapon changes hands. The mounted flashlight is always killed for NPCs (no GS option for it).
		// CCC_Mask, not CCC_Integer -- that is what the options-menu checkbox binds to.
		CMD3(CCC_Mask,			"npc_lasers",			&psActorFlags,	AF_NPC_LASERS);
		// GS lens_enabled / lens_render_factor (gunsl_config.pas:1177/1183), console names kept.
		// The factor is a DIVISOR: 1 lens frame out of every N, so a bigger number means a smoother
		// main view and a choppier lens. Our lens frame IS the frame (the screen re-presents the
		// previous one), so N=1 would freeze the view -- hence a floor of 2, where GS allows 1.
		// CONSOLE ONLY, deliberately: GS puts this on a "3D-lens FPS" slider because there a lens
		// frame is a SECOND scene render, i.e. a real performance knob. Ours renders the scene once
		// either way, so the framerate does not move and the slider read as broken -- it only trades
		// main-view smoothness against lens refresh rate. Left here for tuning.
		CMD1(CCC_ScopeMode,			"scope_mode");			// the video options' list: real PiP / fake 3D / 2D
		CMD1(CCC_LensEnabledCompat,	"lens_enabled");		// its old switch, for an older user.ltx
		extern int g_lens_render_factor;
		CMD4(CCC_Integer,		"lens_render_factor",	&g_lens_render_factor,	1, 4);
		// how close the 3D PDA is held: lowered / at the face. 0 = use the config value.
		// SMALLER = narrower hud fov = the PDA looks BIGGER (engine default is 0.45)
		extern float g_pda_hud_fov;
		CMD4(CCC_Float,			"g_pda_hud_fov",		&g_pda_hud_fov,			0.0f, 1.0f);
		extern float g_pda_hud_fov_aim;
		CMD4(CCC_Float,			"g_pda_hud_fov_aim",	&g_pda_hud_fov_aim,		0.0f, 1.0f);


		extern int g_torch_switch_delay;
		CMD4(CCC_Integer,		"g_torch_switch_delay",	&g_torch_switch_delay,	0, 5000);
		extern int g_torch_action_time;
		CMD4(CCC_Integer,		"g_torch_action_time",	&g_torch_action_time,	0, 5000);
		// how many files the quick save key cycles through before it starts overwriting them
		CMD4(CCC_Integer,		"g_quick_save_count",	&g_quick_save_count,	1, 10);
	}

#ifdef DEBUG
	CMD4(CCC_Integer,			"lua_gcstep",			&psLUA_GCSTEP,	1, 1000);
	CMD3(CCC_Mask,				"ai_debug",				&psAI_Flags,	aiDebug);
	CMD3(CCC_Mask,				"ai_dbg_brain",			&psAI_Flags,	aiBrain);
	CMD3(CCC_Mask,				"ai_dbg_motion",		&psAI_Flags,	aiMotion);
	CMD3(CCC_Mask,				"ai_dbg_frustum",		&psAI_Flags,	aiFrustum);
	CMD3(CCC_Mask,				"ai_dbg_funcs",			&psAI_Flags,	aiFuncs);
	CMD3(CCC_Mask,				"ai_dbg_alife",			&psAI_Flags,	aiALife);
	CMD3(CCC_Mask,				"ai_dbg_goap",			&psAI_Flags,	aiGOAP);
	CMD3(CCC_Mask,				"ai_dbg_goap_script",	&psAI_Flags,	aiGOAPScript);
	CMD3(CCC_Mask,				"ai_dbg_goap_object",	&psAI_Flags,	aiGOAPObject);
	CMD3(CCC_Mask,				"ai_dbg_cover",			&psAI_Flags,	aiCover);
	CMD3(CCC_Mask,				"ai_dbg_anim",			&psAI_Flags,	aiAnimation);
	CMD3(CCC_Mask,				"ai_dbg_vision",		&psAI_Flags,	aiVision);
	CMD3(CCC_Mask,				"ai_dbg_monster",		&psAI_Flags,	aiMonsterDebug);
	CMD3(CCC_Mask,				"ai_dbg_stalker",		&psAI_Flags,	aiStalker);
	CMD3(CCC_Mask,				"ai_stats",				&psAI_Flags,	aiStats);
	CMD3(CCC_Mask,				"ai_dbg_destroy",		&psAI_Flags,	aiDestroy);
	CMD3(CCC_Mask,				"ai_dbg_serialize",		&psAI_Flags,	aiSerialize);
	CMD3(CCC_Mask,				"ai_dbg_dialogs",		&psAI_Flags,	aiDialogs);
	CMD3(CCC_Mask,				"ai_dbg_infoportion",	&psAI_Flags,	aiInfoPortion);

	CMD3(CCC_Mask,				"ai_draw_game_graph",				&psAI_Flags,	aiDrawGameGraph				);
	CMD3(CCC_Mask,				"ai_draw_game_graph_stalkers",		&psAI_Flags,	aiDrawGameGraphStalkers		);
	CMD3(CCC_Mask,				"ai_draw_game_graph_objects",		&psAI_Flags,	aiDrawGameGraphObjects		);

	CMD3(CCC_Mask,				"ai_nil_object_access",	&psAI_Flags,	aiNilObjectAccess);

	CMD3(CCC_Mask,				"ai_draw_visibility_rays",	&psAI_Flags,	aiDrawVisibilityRays);
	CMD3(CCC_Mask,				"ai_animation_stats",		&psAI_Flags,	aiAnimationStats);

/////////////////////////////////////////////HIT ANIMATION////////////////////////////////////////////////////
//float						power_factor				= 2.f;
//float						rotational_power_factor		= 3.f;
//float						side_sensitivity_threshold	= 0.2f;
//float						anim_channel_factor			= 3.f;

CMD4(CCC_Float,				"hit_anims_power",						&ghit_anims_params.power_factor,					0.0f, 100.0f);
CMD4(CCC_Float,				"hit_anims_rotational_power",			&ghit_anims_params.rotational_power_factor,			0.0f, 100.0f);
CMD4(CCC_Float,				"hit_anims_side_sensitivity_threshold",	&ghit_anims_params.side_sensitivity_threshold,		0.0f, 10.0f);
CMD4(CCC_Float,				"hit_anims_channel_factor",				&ghit_anims_params.anim_channel_factor,				0.0f, 100.0f);
//float	block_blend					= 0.1f;
//float	reduce_blend				= 0.5f;
//float	reduce_power_factor			= 0.5f;
CMD4(CCC_Float,				"hit_anims_block_blend",				&ghit_anims_params.block_blend,			0.f,	1.f);
CMD4(CCC_Float,				"hit_anims_reduce_blend",				&ghit_anims_params.reduce_blend,		0.f, 1.f);
CMD4(CCC_Float,				"hit_anims_reduce_blend_factor",		&ghit_anims_params.reduce_power_factor, 0.0f,	1.0f);
CMD4(CCC_Integer,			"hit_anims_tune",						&tune_hit_anims,		0, 1);
/////////////////////////////////////////////HIT ANIMATION END////////////////////////////////////////////////////

#ifdef DEBUG_MEMORY_MANAGER
	CMD3(CCC_Mask,				"debug_on_frame_gather_stats",				&psAI_Flags,	aiDebugOnFrameAllocs);
	CMD4(CCC_Float,				"debug_on_frame_gather_stats_frequency",	&debug_on_frame_gather_stats_frequency, 0.f, 1.f);
	CMD1(CCC_MemAllocShowStats,	"debug_on_frame_show_stats");
	CMD1(CCC_MemAllocClearStats,"debug_on_frame_clear_stats");
#endif // DEBUG_MEMORY_MANAGER

	CMD1(CCC_DumpModelBones,	"debug_dump_model_bones");

	CMD1(CCC_DrawGameGraphAll,		"ai_draw_game_graph_all");
	CMD1(CCC_DrawGameGraphCurrent,	"ai_draw_game_graph_current_level");
	CMD1(CCC_DrawGameGraphLevel,	"ai_draw_game_graph_level");

	CMD4(CCC_Integer,			"ai_dbg_inactive_time",	&g_AI_inactive_time, 0, 1000000);
	
	CMD1(CCC_DebugNode,			"ai_dbg_node");
#if defined(USE_DEBUGGER) && !defined(USE_LUA_STUDIO)
	CMD1(CCC_ScriptDbg,			"script_debug_break");
	CMD1(CCC_ScriptDbg,			"script_debug_stop");
	CMD1(CCC_ScriptDbg,			"script_debug_restart");
#endif // #if defined(USE_DEBUGGER) && !defined(USE_LUA_STUDIO)

#if defined(USE_DEBUGGER) && defined(USE_LUA_STUDIO)
	CMD1(CCC_ScriptLuaStudioConnect,	"lua_studio_connect");
	CMD1(CCC_ScriptLuaStudioDisconnect,	"lua_studio_disconnect");
#endif // #if defined(USE_DEBUGGER) && defined(USE_LUA_STUDIO)
	
	CMD1(CCC_ShowMonsterInfo,	"ai_monster_info");
	CMD1(CCC_DebugFonts,		"debug_fonts");
	CMD1(CCC_TuneAttachableItem,"dbg_adjust_attachable_item");


	CMD1(CCC_ShowAnimationStats,"ai_show_animation_stats");
#endif // DEBUG
	
#ifndef MASTER_GOLD
	CMD3(CCC_Mask,				"ai_ignore_actor",		&psAI_Flags,	aiIgnoreActor);
#endif // MASTER_GOLD

	// Physics
	CMD1(CCC_PHFps,				"ph_frequency"																					);
	CMD1(CCC_PHIterations,		"ph_iterations"																					);

#ifdef DEBUG
	CMD1(CCC_PHGravity,			"ph_gravity"																					);
	CMD4(CCC_FloatBlock,		"ph_timefactor",				&phTimefactor				,			0.000001f	,1000.f			);
	CMD4(CCC_FloatBlock,		"ph_break_common_factor",		&phBreakCommonFactor		,			0.f		,1000000000.f	);
	CMD4(CCC_FloatBlock,		"ph_rigid_break_weapon_factor",	&phRigidBreakWeaponFactor	,			0.f		,1000000000.f	);
	CMD4(CCC_Integer,			"ph_tri_clear_disable_count",	&ph_tri_clear_disable_count	,			0,		255				);
	CMD4(CCC_FloatBlock,		"ph_tri_query_ex_aabb_rate",	&ph_tri_query_ex_aabb_rate	,			1.01f	,3.f			);
#endif // DEBUG

	CMD1(CCC_JumpToLevel,	"jump_to_level"		);
	CMD3(CCC_Mask,			"g_god",			&psActorFlags,	AF_GODMODE	);
	CMD3(CCC_Mask,			"g_autoreload",		&psActorFlags,	AF_AUTORELOAD	);
	CMD3(CCC_Mask,			"g_unlimitedammo",	&psActorFlags,	AF_UNLIMITEDAMMO);
	// 0 (default) = a fire press made during the post-shot delay is DROPPED; 1 = stock behaviour, the
	// press is queued and the shot comes out the moment the delay expires. CCC_Mask so it can also be
	// bound to an options checkbox later (same as g_autoreload above).
	CMD3(CCC_Mask,			"wpn_shot_queue",	&psActorFlags,	AF_WPN_SHOT_QUEUE);
	// CoP: hold the finished loading screen until the player presses something. Bound to the
	// "Ожидание нажатия клавиши" checkbox in the gameplay options.
	CMD3(CCC_Mask,			"keypress_on_start",&psActorFlags,	AF_KEYPRESS_ON_START);
	// TEMPORARY: why a stalker sits beside a smart cover instead of in it. Prints the requested
	// point vs the one the engine substitutes. Remove once the Red Forest mechanic is sorted.
	{
		extern int g_smartcover_dbg;
		CMD4(CCC_Integer, "smartcover_dbg", &g_smartcover_dbg, 0, 1);
	}
	// Show the quick-use slot icons on the hud. Display only -- the slots keep working either way.
	// ON by default, which is what the hud has always looked like.
	psActorFlags.set(AF_SHOW_QUICK_SLOTS, true);
	{ static CCC_HudMask x_show_quick_slots("hud_show_quick_slots", &psActorFlags, AF_SHOW_QUICK_SLOTS,
											&s_show_quick_slots_was, gwr_hud_locked_by_difficulty);
	  Console->AddCommand(&x_show_quick_slots); }
	// "Discord Rich Presence" checkbox in the video options (see discord_rpc.cpp).
	CMD3(CCC_Mask,			"discord_rpc",		&psActorFlags,	AF_DISCORD_RPC);
	// GS medicine intoxication, the checkbox of that name in the gameplay options. OFF by
	// default, i.e. the vanilla behaviour: a medkit has no aftermath at all. Setting it turns on
	// the Gunslinger rules, where medicine taken in a hurry poisons the actor. Nothing in the
	// engine reads this -- gunsl_peredoz.script asks the console for it, the same way the rest of
	// the Gunslinger script systems take their switches.
	psActorFlags.set(AF_INTOXICATION, false);
	CMD3(CCC_Mask,			"g_intoxication",	&psActorFlags,	AF_INTOXICATION);
	// GS sprint: hold the key instead of toggling it, and no new sprint until the sprint-out
	// animation ends. OFF by default -- the stock toggle. See CActor::IR_OnKeyboardHold.
	psActorFlags.set(AF_GS_SPRINT, false);
	CMD3(CCC_Mask,			"g_sprint_on_hold",	&psActorFlags,	AF_GS_SPRINT);
	// Reload while sprinting. ON by default = what the game already did; clearing it makes a reload
	// end the sprint. Independent of the mode above: it answers in both.
	psActorFlags.set(AF_RELOAD_IN_SPRINT, true);
	CMD3(CCC_Mask,			"g_reload_in_sprint",	&psActorFlags,	AF_RELOAD_IN_SPRINT);
	// "First-person death" checkbox in the gameplay options. ON by default.
	psActorFlags.set(AF_FIRST_PERSON_DEATH, true);
	extern float g_hud_width;
	CMD4(CCC_Float, "hud_width", &g_hud_width, 0.f, 1.f);
	CMD3(CCC_Mask,			"g_first_person_death",	&psActorFlags,	AF_FIRST_PERSON_DEATH);
	// "First-person body" checkbox in the ADVANCED video options. OFF by default.
	psActorFlags.set(AF_LEGS, false);
	CMD3(CCC_Mask,			"g_legs",			&psActorFlags,	AF_LEGS);
	// First-person legs (player_legs.cpp). OFF by default -- it needs a per-outfit legs_visual to
	// look right, and the offsets below are what you tune it with.
	{
		extern float	g_legs_fwd_offset;
		// how the first-person shadow follows the body: 0 off, 1 whole transform, 2 position only
		extern int		g_legs_shadow;
		CMD4(CCC_Integer,	"g_legs_shadow",			&g_legs_shadow,				0, 2);
		extern float	g_legs_spine_offset_y;
		extern BOOL		g_legs_attach_to_camera;
		extern BOOL		g_legs_in_low_crouch;
		extern BOOL		g_legs_arms;
		extern BOOL		g_legs_anchor_pelvis;
		extern float	g_legs_body_offset;
		extern float	g_legs_align_speed;
		extern BOOL		g_legs_yaw_hold;
		extern float	g_legs_yaw_deadzone;
		extern float	g_legs_yaw_speed;
		extern float	g_legs_yaw_max_lag;
		extern float	g_legs_torso_max_lag;
		extern float	g_legs_sprint_offset;
		extern float	g_legs_sprint_speed;
		CMD4(CCC_Integer,	"g_legs_arms",				&g_legs_arms,				0, 1);
		CMD4(CCC_Integer,	"g_legs_anchor_pelvis",		&g_legs_anchor_pelvis,		0, 1);
		CMD4(CCC_Float,		"g_legs_body_offset",		&g_legs_body_offset,		-2.0f, 2.0f);
		CMD4(CCC_Float,		"g_legs_align_speed",		&g_legs_align_speed,		0.f, 30.0f);
		CMD4(CCC_Integer,	"g_legs_yaw_hold",			&g_legs_yaw_hold,			0, 1);
		CMD4(CCC_Float,		"g_legs_yaw_deadzone",		&g_legs_yaw_deadzone,		0.f, 180.f);
		CMD4(CCC_Float,		"g_legs_yaw_speed",			&g_legs_yaw_speed,			10.f, 1440.f);
		CMD4(CCC_Float,		"g_legs_yaw_max_lag",		&g_legs_yaw_max_lag,		0.f, 180.f);
		CMD4(CCC_Float,		"g_legs_torso_max_lag",		&g_legs_torso_max_lag,		0.f, 180.f);
		CMD4(CCC_Float,		"g_legs_sprint_offset",		&g_legs_sprint_offset,		-2.f, 2.f);
		CMD4(CCC_Float,		"g_legs_sprint_speed",		&g_legs_sprint_speed,		0.5f, 30.f);
		CMD4(CCC_Float,		"g_legs_fwd_offset",		&g_legs_fwd_offset,			-2.0f, 2.0f);
		CMD4(CCC_Float,		"g_legs_spine_offset_y",	&g_legs_spine_offset_y,		-1.0f, 1.0f);
		CMD4(CCC_Integer,	"g_legs_attach_to_camera",	&g_legs_attach_to_camera,	0, 1);
		CMD4(CCC_Integer,	"g_legs_in_low_crouch",		&g_legs_in_low_crouch,		0, 1);
		extern BOOL		g_legs_lean;
		extern float	g_legs_lean_margin;
		extern float	g_legs_lean_max;
		extern float	g_legs_lean_speed_in;
		extern float	g_legs_lean_speed_out;
		CMD4(CCC_Integer,	"g_legs_lean",				&g_legs_lean,				0, 1);
		CMD4(CCC_Float,		"g_legs_lean_margin",		&g_legs_lean_margin,		-1.f, 1.f);
		CMD4(CCC_Float,		"g_legs_lean_max",			&g_legs_lean_max,			0.f, 90.f);
		CMD4(CCC_Float,		"g_legs_lean_speed_in",		&g_legs_lean_speed_in,		0.5f, 60.f);
		CMD4(CCC_Float,		"g_legs_lean_speed_out",	&g_legs_lean_speed_out,		0.5f, 60.f);

		// ...and the same turn smoothing for the WORLD model in third person (Actor_Movement.cpp
		// g_Orientate). Visual only -- movement still uses the instant heading.
		extern BOOL		g_actor_yaw_smooth;
		extern float	g_actor_yaw_speed;
		extern float	g_actor_yaw_snap;
		CMD4(CCC_Integer,	"g_actor_yaw_smooth",		&g_actor_yaw_smooth,		0, 1);
		CMD4(CCC_Float,		"g_actor_yaw_speed",		&g_actor_yaw_speed,			10.f, 1440.f);
		CMD4(CCC_Float,		"g_actor_yaw_snap",			&g_actor_yaw_snap,			10.f, 180.f);
		// the diagonal body turn's spring (g_Orientate): higher = snappier, 0 = stock 720 deg/s slide.
		// First and third person both: in first person it is what the shadow turns with.
		extern float	g_actor_strafe_yaw_omega;
		CMD4(CCC_Float,		"g_actor_strafe_yaw_omega",	&g_actor_strafe_yaw_omega,	0.f, 60.f);
		// how much of that diagonal turn is kept while sprinting: 1 = as walking, 0 = none
		extern float	g_actor_sprint_strafe_yaw_k;
		CMD4(CCC_Float,		"g_actor_sprint_strafe_yaw_k",	&g_actor_sprint_strafe_yaw_k,	0.f, 1.f);
	}
	// Top-left overlay for every playing hud blend: source .omf, motion name, time and state.
	// Registered here rather than in the DEBUG block so it works in a Release build.
	CMD4(CCC_Integer,		"hud_dbg_anim",		&g_show_hud_anim_info,	0, 1);
	// the crosshair where the shot lands (1) or in the middle of the screen (0) -- HUDTarget.cpp
	extern int g_hud_crosshair_detailed;
	CMD4(CCC_Integer,		"hud_crosshair_detailed",	&g_hud_crosshair_detailed,	0, 1);
	// the hip shot's aim and the crosshair's share of the sway -- player_hud.cpp (aim_hip_ray)
	extern float g_hud_fire_zero_dist, g_hud_fire_slide_time, g_hud_crosshair_sway;
	CMD4(CCC_Float,			"hud_fire_zero_dist",		&g_hud_fire_zero_dist,		0.f, 50.f);
	CMD4(CCC_Float,			"hud_fire_slide_time",		&g_hud_fire_slide_time,		0.f, 1.f);
	CMD4(CCC_Float,			"hud_crosshair_sway",		&g_hud_crosshair_sway,		0.f, 1.f);
	CMD1(CCC_MagCheckReload,	"mag_check_reload");
	CMD2(CCC_HudFireRay,		"hud_fire_ray_dump",		0);
	CMD2(CCC_HudFireRay,		"hud_fire_ray_resample",	1);
	CMD2(CCC_HudFireRay,		"hud_fire_ray_bake",		2);
	CMD2(CCC_HudFireRay,		"hud_fire_ray_bake_all",	3);
	CMD4(CCC_Integer,		"snd_shot_overlap",	&g_snd_shot_overlap,		0, 1);
	CMD4(CCC_Integer,		"snd_overlap_voices",	&g_snd_overlap_voices,	0, 32);
	CMD4(CCC_Float,			"snd_overlap_fade",		&g_snd_overlap_fade,	0.f, 2.f);
	CMD4(CCC_Float,			"actor_landing_time",		&s_fLandingTime1,	0.05f, 1.0f);
	CMD4(CCC_Float,			"actor_landing_time_hard",	&s_fLandingTime2,	0.05f, 1.0f);
	CMD4(CCC_Float,			"actor_landing_legs_time",	&s_fLegsLandingHold,	0.f, 1.0f);
	CMD4(CCC_Float,			"hud_dbg_anim_size",&g_hud_anim_info_size,	0.5f, 6.0f);
	CMD1(CCC_Script,		"run_script");
	CMD1(CCC_ScriptCommand,	"run_string");
	CMD1(CCC_TimeFactor,	"time_factor");		

	CMD3(CCC_Mask,		"g_autopickup",			&psActorFlags,	AF_AUTOPICKUP);
	CMD3(CCC_Mask,		"g_dynamic_music",		&psActorFlags,	AF_DYNAMIC_MUSIC);


#ifdef DEBUG
	CMD1(CCC_LuaHelp,				"lua_help");
	CMD1(CCC_ShowSmartCastStats,	"show_smart_cast_stats");
	CMD1(CCC_ClearSmartCastStats,	"clear_smart_cast_stats");

	CMD3(CCC_Mask,		"dbg_draw_actor_alive",		&dbg_net_Draw_Flags,	dbg_draw_actor_alive);
	CMD3(CCC_Mask,		"dbg_draw_actor_dead",		&dbg_net_Draw_Flags,	dbg_draw_actor_dead );
	CMD3(CCC_Mask,		"dbg_draw_customzone",		&dbg_net_Draw_Flags,	dbg_draw_customzone );
	CMD3(CCC_Mask,		"dbg_draw_teamzone",		&dbg_net_Draw_Flags,	dbg_draw_teamzone);
	CMD3(CCC_Mask,		"dbg_draw_invitem",			&dbg_net_Draw_Flags,	dbg_draw_invitem);
	CMD3(CCC_Mask,		"dbg_draw_actor_phys",		&dbg_net_Draw_Flags,	dbg_draw_actor_phys);
	CMD3(CCC_Mask,		"dbg_draw_customdetector",	&dbg_net_Draw_Flags,	dbg_draw_customdetector);
	CMD3(CCC_Mask,		"dbg_destroy",				&dbg_net_Draw_Flags,	dbg_destroy);
	CMD3(CCC_Mask,		"dbg_draw_autopickupbox",	&dbg_net_Draw_Flags,	dbg_draw_autopickupbox);
	CMD3(CCC_Mask,		"dbg_draw_rp",				&dbg_net_Draw_Flags,	dbg_draw_rp);
	CMD3(CCC_Mask,		"dbg_draw_climbable",		&dbg_net_Draw_Flags,	dbg_draw_climbable);
	CMD3(CCC_Mask,		"dbg_draw_skeleton",		&dbg_net_Draw_Flags,	dbg_draw_skeleton);


	CMD3(CCC_Mask,		"dbg_draw_ph_contacts",			&ph_dbg_draw_mask,	phDbgDrawContacts);
	CMD3(CCC_Mask,		"dbg_draw_ph_enabled_aabbs",	&ph_dbg_draw_mask,	phDbgDrawEnabledAABBS);
	CMD3(CCC_Mask,		"dbg_draw_ph_intersected_tries",&ph_dbg_draw_mask,	phDBgDrawIntersectedTries);
	CMD3(CCC_Mask,		"dbg_draw_ph_saved_tries",		&ph_dbg_draw_mask,	phDbgDrawSavedTries);
	CMD3(CCC_Mask,		"dbg_draw_ph_tri_trace",		&ph_dbg_draw_mask,	phDbgDrawTriTrace);
	CMD3(CCC_Mask,		"dbg_draw_ph_positive_tries",	&ph_dbg_draw_mask,	phDBgDrawPositiveTries);
	CMD3(CCC_Mask,		"dbg_draw_ph_negative_tries",	&ph_dbg_draw_mask,	phDBgDrawNegativeTries);
	CMD3(CCC_Mask,		"dbg_draw_ph_tri_test_aabb",	&ph_dbg_draw_mask,	phDbgDrawTriTestAABB);
	CMD3(CCC_Mask,		"dbg_draw_ph_tries_changes_sign",&ph_dbg_draw_mask,	phDBgDrawTriesChangesSign);
	CMD3(CCC_Mask,		"dbg_draw_ph_tri_point"			,&ph_dbg_draw_mask,	phDbgDrawTriPoint);
	CMD3(CCC_Mask,		"dbg_draw_ph_explosion_position",&ph_dbg_draw_mask,	phDbgDrawExplosionPos);
	CMD3(CCC_Mask,		"dbg_draw_ph_statistics"		,&ph_dbg_draw_mask,	phDbgDrawObjectStatistics);
	CMD3(CCC_Mask,		"dbg_draw_ph_mass_centres"		,&ph_dbg_draw_mask,	phDbgDrawMassCenters);
	CMD3(CCC_Mask,		"dbg_draw_ph_death_boxes"		,&ph_dbg_draw_mask,	phDbgDrawDeathActivationBox);
	CMD3(CCC_Mask,		"dbg_draw_ph_hit_app_pos"		,&ph_dbg_draw_mask,	phHitApplicationPoints);
	CMD3(CCC_Mask,		"dbg_draw_ph_cashed_tries_stats",&ph_dbg_draw_mask,	phDbgDrawCashedTriesStat);
	CMD3(CCC_Mask,		"dbg_draw_ph_car_dynamics"		,&ph_dbg_draw_mask,	phDbgDrawCarDynamics);
	CMD3(CCC_Mask,		"dbg_draw_ph_car_plots"			,&ph_dbg_draw_mask,	phDbgDrawCarPlots);
	CMD3(CCC_Mask,		"dbg_ph_ladder"					,&ph_dbg_draw_mask,	phDbgLadder);
	CMD3(CCC_Mask,		"dbg_draw_ph_explosions"		,&ph_dbg_draw_mask,	phDbgDrawExplosions);
	CMD3(CCC_Mask,		"dbg_draw_car_plots_all_trans"	,&ph_dbg_draw_mask,	phDbgDrawCarAllTrnsm);
	CMD3(CCC_Mask,		"dbg_draw_ph_zbuffer_disable"	,&ph_dbg_draw_mask,	phDbgDrawZDisable);
	CMD3(CCC_Mask,		"dbg_ph_obj_collision_damage"	,&ph_dbg_draw_mask,	phDbgDispObjCollisionDammage);
	CMD_RADIOGROUPMASK2("dbg_ph_ai_always_phmove",&ph_dbg_draw_mask,phDbgAlwaysUseAiPhMove,"dbg_ph_ai_never_phmove",&ph_dbg_draw_mask,phDbgNeverUseAiPhMove);
	CMD3(CCC_Mask,		"dbg_ph_ik"						,&ph_dbg_draw_mask,	phDbgIK);
	CMD3(CCC_Mask,		"dbg_ph_ik_off"					,&ph_dbg_draw_mask1,phDbgIKOff);
	CMD3(CCC_Mask,		"dbg_draw_ph_ik_goal"			,&ph_dbg_draw_mask,	phDbgDrawIKGoal);
	CMD3(CCC_Mask,		"dbg_ph_ik_limits"				,&ph_dbg_draw_mask,	phDbgIKLimits);
	CMD3(CCC_Mask,		"dbg_ph_character_control"		,&ph_dbg_draw_mask,	phDbgCharacterControl);
	CMD3(CCC_Mask,		"dbg_draw_ph_ray_motions"		,&ph_dbg_draw_mask,	phDbgDrawRayMotions);
	CMD4(CCC_Float,		"dbg_ph_vel_collid_damage_to_display",&dbg_vel_collid_damage_to_display,	0.f, 1000.f);
	CMD4(CCC_DbgBullets,"dbg_draw_bullet_hit",			&g_bDrawBulletHit,	0, 1)	;
	CMD4(CCC_Integer,	"dbg_draw_fb_crosshair",		&g_bDrawFirstBulletCrosshair, 0, 1);
	CMD1(CCC_DbgPhTrackObj,"dbg_track_obj");
	CMD3(CCC_Mask,		"dbg_ph_actor_restriction"		,&ph_dbg_draw_mask1, ph_m1_DbgActorRestriction);
	CMD3(CCC_Mask,		"dbg_draw_ph_hit_anims"			,&ph_dbg_draw_mask1, phDbgHitAnims);
	CMD3(CCC_Mask,		"dbg_draw_ph_ik_limits"			,&ph_dbg_draw_mask1, phDbgDrawIKLimits);
	CMD3(CCC_Mask,		"dbg_draw_ph_ik_predict"		,&ph_dbg_draw_mask1, phDbgDrawIKPredict);
	CMD3(CCC_Mask,		"dbg_draw_ph_ik_collision"		,&ph_dbg_draw_mask1, phDbgDrawIKCollision);
	CMD3(CCC_Mask,		"dbg_draw_ph_ik_shift_object"	,&ph_dbg_draw_mask1, phDbgDrawIKSHiftObject);
	CMD3(CCC_Mask,		"dbg_draw_ph_ik_blending"		,&ph_dbg_draw_mask1, phDbgDrawIKBlending);
	CMD1(CCC_DBGDrawCashedClear, "dbg_ph_cashed_clear");
extern BOOL dbg_draw_character_bones			;
extern BOOL dbg_draw_character_physics			;
extern BOOL dbg_draw_character_binds			;
extern BOOL dbg_draw_character_physics_pones	;

	CMD4(CCC_Integer,	"dbg_draw_character_bones"			,&dbg_draw_character_bones,	FALSE,	TRUE );
	CMD4(CCC_Integer,	"dbg_draw_character_physics"		,&dbg_draw_character_physics,	FALSE,	TRUE );
	CMD4(CCC_Integer,	"dbg_draw_character_binds"			,&dbg_draw_character_binds,	FALSE,	TRUE );
	CMD4(CCC_Integer,	"dbg_draw_character_physics_pones"	,&dbg_draw_character_physics_pones,	FALSE,	TRUE );
/*
extern int ik_allign_free_foot;
extern int ik_local_blending;
extern int ik_blend_free_foot;
extern int ik_collide_blend;
	CMD4(CCC_Integer,	"ik_allign_free_foot"			,&ik_allign_free_foot,	0,	1);
	CMD4(CCC_Integer,	"ik_local_blending"				,&ik_local_blending,	0,	1);
	CMD4(CCC_Integer,	"ik_blend_free_foot"			,&ik_blend_free_foot,	0,	1);
	CMD4(CCC_Integer,	"ik_collide_blend"				,&ik_collide_blend,	0,	1);
*/
extern 	BOOL dbg_draw_ragdoll_spawn;
	CMD4(CCC_Integer,	"dbg_draw_ragdoll_spawn"	,&dbg_draw_ragdoll_spawn,	FALSE,	TRUE );
extern BOOL debug_step_info;
extern BOOL debug_step_info_load;
	CMD4(CCC_Integer,	"debug_step_info"		,&debug_step_info,	FALSE,	TRUE );
	CMD4(CCC_Integer,	"debug_step_info_load"	,&debug_step_info_load,	FALSE,	TRUE );
extern BOOL debug_character_material_load;
	CMD4(CCC_Integer,	"debug_character_material_load"	,&debug_character_material_load,	FALSE,	TRUE );
extern BOOL dbg_draw_camera_collision;
	CMD4(CCC_Integer,	"dbg_draw_camera_collision"	,&dbg_draw_camera_collision,	FALSE,	TRUE );
extern BOOL	dbg_draw_animation_movement_controller;
	CMD4(CCC_Integer,	"dbg_draw_animation_movement_controller"	,&dbg_draw_animation_movement_controller,	FALSE,	TRUE );

/*
enum 
{
	dbg_track_obj_blends_bp_0			= 1<< 0,
	dbg_track_obj_blends_bp_1			= 1<< 1,
	dbg_track_obj_blends_bp_2			= 1<< 2,
	dbg_track_obj_blends_bp_3			= 1<< 3,
	dbg_track_obj_blends_motion_name	= 1<< 4,
	dbg_track_obj_blends_time			= 1<< 5,
	dbg_track_obj_blends_ammount		= 1<< 6,
	dbg_track_obj_blends_mix_params		= 1<< 7,
	dbg_track_obj_blends_flags			= 1<< 8,
	dbg_track_obj_blends_state			= 1<< 9,
	dbg_track_obj_blends_dump			= 1<< 10
};
*/
extern Flags32	dbg_track_obj_flags	;
CMD3(CCC_Mask,		"dbg_track_obj_blends_bp_0"			,&dbg_track_obj_flags, dbg_track_obj_blends_bp_0);
CMD3(CCC_Mask,		"dbg_track_obj_blends_bp_1"			,&dbg_track_obj_flags, dbg_track_obj_blends_bp_1);
CMD3(CCC_Mask,		"dbg_track_obj_blends_bp_2"			,&dbg_track_obj_flags, dbg_track_obj_blends_bp_2);
CMD3(CCC_Mask,		"dbg_track_obj_blends_bp_3"			,&dbg_track_obj_flags, dbg_track_obj_blends_bp_3);
CMD3(CCC_Mask,		"dbg_track_obj_blends_motion_name"	,&dbg_track_obj_flags, dbg_track_obj_blends_motion_name);
CMD3(CCC_Mask,		"dbg_track_obj_blends_time"			,&dbg_track_obj_flags, dbg_track_obj_blends_time);

CMD3(CCC_Mask,		"dbg_track_obj_blends_ammount"		,&dbg_track_obj_flags	,dbg_track_obj_blends_ammount		);
CMD3(CCC_Mask,		"dbg_track_obj_blends_mix_params"	,&dbg_track_obj_flags	,dbg_track_obj_blends_mix_params	);
CMD3(CCC_Mask,		"dbg_track_obj_blends_flags"		,&dbg_track_obj_flags	,dbg_track_obj_blends_flags			);
CMD3(CCC_Mask,		"dbg_track_obj_blends_state"		,&dbg_track_obj_flags	,dbg_track_obj_blends_state			);
CMD3(CCC_Mask,		"dbg_track_obj_blends_dump"			,&dbg_track_obj_flags	,dbg_track_obj_blends_dump			);

extern float	dbg_text_height_scale;													
CMD4(CCC_FloatBlock,		"dbg_text_height_scale",	&dbg_text_height_scale	,			0.2f	,5.f	);
#endif



#ifdef DEBUG
	CMD4(CCC_Integer,	"string_table_error_msg",	&CStringTable::m_bWriteErrorsToLog,	0,	1);

	CMD1(CCC_DumpInfos,				"dump_infos");
	CMD1(CCC_DumpTasks,				"dump_tasks");
	CMD1(CCC_DumpMap,				"dump_map");
	CMD1(CCC_DumpCreatures,			"dump_creatures");

#endif

	CMD3(CCC_Mask,			"cl_dynamiccrosshair",	&psHUD_Flags,	HUD_CROSSHAIR_DYNAMIC);
	CMD1(CCC_MainMenu,		"main_menu"				);

#ifndef MASTER_GOLD
	CMD1(CCC_StartTimeSingle,	"start_time_single");
	CMD4(CCC_TimeFactorSingle,	"time_factor_single", &g_fTimeFactor, 0.f,flt_max);
#endif // MASTER_GOLD


	g_uCommonFlags.zero();
	g_uCommonFlags.set(flAiUseTorchDynamicLights, TRUE);

	CMD3(CCC_Mask,		"ai_use_torch_dynamic_lights",	&g_uCommonFlags, flAiUseTorchDynamicLights);

#ifndef MASTER_GOLD
	CMD4(CCC_Vector3,		"psp_cam_offset",				&CCameraLook2::m_cam_offset, Fvector().set(-1000,-1000,-1000),Fvector().set(1000,1000,1000));
#endif // MASTER_GOLD

	CMD1(CCC_GSCheckForUpdates, "check_for_updates");
#ifdef DEBUG
	CMD1(CCC_Crash,		"crash"						);
	CMD1(CCC_DumpObjects,"dump_all_objects"			);
	CMD3(CCC_String,    "stalker_death_anim",				dbg_stalker_death_anim, 32);
	CMD4(CCC_Integer,   "death_anim_debug",					&death_anim_debug, FALSE,	TRUE );
	CMD4(CCC_Integer,   "death_anim_velocity",				&b_death_anim_velocity, FALSE,	TRUE );
	CMD4(CCC_Integer,   "dbg_imotion_draw_velocity",		&dbg_imotion_draw_velocity, FALSE,	TRUE );
	CMD4(CCC_Integer,   "dbg_imotion_collide_debug",		&dbg_imotion_collide_debug, FALSE,	TRUE );

	CMD4(CCC_Integer,   "dbg_imotion_draw_skeleton",		&dbg_imotion_draw_skeleton, FALSE,	TRUE );
	CMD4(CCC_Float,		"dbg_imotion_draw_velocity_scale",	&dbg_imotion_draw_velocity_scale, 0.0001f, 100.0f );

	CMD4(CCC_Integer,	"show_wnd_rect_all",		&g_show_wnd_rect2, 0, 1);
	CMD4(CCC_Integer,	"dbg_show_ani_info",		&g_ShowAnimationInfo,	0, 1)	;
	CMD4(CCC_Integer,	"dbg_dump_physics_step",	&g_bDebugDumpPhysicsStep, 0, 1);
	CMD1(CCC_InvUpgradesHierarchy,	"inv_upgrades_hierarchy");
	CMD1(CCC_InvUpgradesCurItem,	"inv_upgrades_cur_item");
	CMD4(CCC_Integer,	"inv_upgrades_log",	&g_upgrades_log, 0, 1);
	CMD1(CCC_InvDropAllItems,	"inv_drop_all_items");

extern BOOL dbg_moving_bones_snd_player;
	CMD4(CCC_Integer,   "dbg_bones_snd_player",		&dbg_moving_bones_snd_player, FALSE, TRUE );
#endif
	CMD4(CCC_Float,		"con_sensitive",			&g_console_sensitive,	0.01f, 1.0f );
	CMD4(CCC_Integer,	"wpn_aim_toggle",			&b_toggle_weapon_aim, 0, 1);
//	CMD4(CCC_Integer,	"hud_old_style",			&g_old_style_ui_hud, 0, 1);

	// --- runtime-only debug toggles (not saved to user.ltx) ---
	{	extern int g_dbg_zoom_hide_crosshair;		// -1=per-weapon config, 0=force show crosshair while aiming, 1=force hide (all weapons)
		static CCC_DbgInteger cc_xhair("dbg_zoom_hide_crosshair", &g_dbg_zoom_hide_crosshair, -1, 1);	Console->AddCommand(&cc_xhair);	}

	// Medicine intoxication: print the level once a second while it is above zero, and every
	// dose as it lands. Read by gunsl_peredoz.script, not by anything here.
	{	static int g_intoxication_dbg = 0;
		static CCC_DbgInteger cc_intox("g_intoxication_dbg", &g_intoxication_dbg, 0, 1);	Console->AddCommand(&cc_intox);	}

#ifdef DEBUG
	CMD4(CCC_Float,		"ai_smart_cover_animation_speed_factor",	&g_smart_cover_animation_speed_factor,	.1f, 10.f);
	CMD4(CCC_Float,		"air_resistance_epsilon",	&air_resistance_epsilon,	.0f, 1.f);
#endif // #ifdef DEBUG
	
	
	*g_last_saved_game	= 0;

	register_mp_console_commands					();
}
