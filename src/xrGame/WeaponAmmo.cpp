#include "stdafx.h"
#include "weaponammo.h"
#include "PhysicsShell.h"
#include "xrserver_objects_alife_items.h"
#include "Actor_Flags.h"
#include "inventory.h"
#include "weapon.h"
#include "level_bullet_manager.h"
#include "ai_space.h"
#include "../xrEngine/gamemtllib.h"
#include "level.h"
#include "string_table.h"

#define BULLET_MANAGER_SECTION "bullet_manager"

CCartridge::CCartridge() 
{
	m_flags.assign			(cfTracer | cfRicochet);
	m_ammoSect = NULL;
	param_s.Init();
	bullet_material_idx = u16(-1);
}

void CCartridge::Load(LPCSTR section, u8 LocalAmmoType) 
{
	m_ammoSect				= section;
	m_LocalAmmoType			= LocalAmmoType;
	param_s.kDist				= pSettings->r_float(section, "k_dist");
	param_s.kDisp				= pSettings->r_float(section, "k_disp");
	param_s.kHit				= pSettings->r_float(section, "k_hit");
	param_s.kCritical			= pSettings->r_float(section, "k_hit_critical");
	param_s.kImpulse			= pSettings->r_float(section, "k_impulse");
	param_s.kPierce				= READ_IF_EXISTS(pSettings, r_float, section, "k_pierce", 0.6f);
	param_s.kAP					= pSettings->r_float(section, "k_ap");
	param_s.kArmorFrac			= READ_IF_EXISTS(pSettings, r_float, section, "k_armor_frac", 1.0f);
	param_s.kSkinFrac			= READ_IF_EXISTS(pSettings, r_float, section, "k_skin_frac", 1.0f);
	param_s.u8ColorID			= READ_IF_EXISTS(pSettings, r_u8, section, "tracer_color_ID", 0);
	
	if (pSettings->line_exist(section, "k_air_resistance"))
		param_s.kAirRes			=  pSettings->r_float(section, "k_air_resistance");
	else
		param_s.kAirRes			= pSettings->r_float(BULLET_MANAGER_SECTION, "air_resistance_k");

	m_flags.set					(cfTracer, pSettings->r_bool(section, "tracer"));
	param_s.buckShot			= pSettings->r_s32(  section, "buck_shot");
	param_s.impair				= pSettings->r_float(section, "impair");
	param_s.fWallmarkSize		= pSettings->r_float(section, "wm_size");

	m_flags.set					(cfCanBeUnlimited | cfRicochet, TRUE);

	if(pSettings->line_exist(section,"can_be_unlimited"))
		m_flags.set(cfCanBeUnlimited, pSettings->r_bool(section, "can_be_unlimited"));

	m_flags.set			(cfExplosive, pSettings->r_bool(section, "explosive"));

	// `bullet_material` on the ammo section: the material belongs to what is fired, so this is its
	// natural home. Absent -> the stock objects\bullet, exactly as before.
	bullet_material_idx		= ResolveBulletMaterial(
		READ_IF_EXISTS(pSettings, r_string, section, "bullet_material", WEAPON_MATERIAL_NAME),
		GMLib.GetMaterialIdx(WEAPON_MATERIAL_NAME));
	VERIFY	(u16(-1)!=bullet_material_idx);
	VERIFY	(param_s.fWallmarkSize>0);

	m_InvShortName			= CStringTable().translate( pSettings->r_string(section, "inv_name_short"));
}

CWeaponAmmo::CWeaponAmmo(void) 
{
	m_bExplosiveRound	= false;
}

CWeaponAmmo::~CWeaponAmmo(void)
{
}

void CWeaponAmmo::Load(LPCSTR section) 
{
	inherited::Load			(section);

	cartridge_param.kDist		= pSettings->r_float(section, "k_dist");
	cartridge_param.kDisp		= pSettings->r_float(section, "k_disp");
	cartridge_param.kHit		= pSettings->r_float(section, "k_hit");
	cartridge_param.kCritical	= pSettings->r_float(section, "k_hit_critical");
	cartridge_param.kImpulse	= pSettings->r_float(section, "k_impulse");
	cartridge_param.kPierce		= READ_IF_EXISTS(pSettings, r_float, section, "k_pierce", 0.6f);
	cartridge_param.kAP			= pSettings->r_float(section, "k_ap");
	cartridge_param.kArmorFrac	= READ_IF_EXISTS(pSettings, r_float, section, "k_armor_frac", 1.0f);
	cartridge_param.kSkinFrac	= READ_IF_EXISTS(pSettings, r_float, section, "k_skin_frac", 1.0f);
	cartridge_param.u8ColorID	= READ_IF_EXISTS(pSettings, r_u8, section, "tracer_color_ID", 0);

	if (pSettings->line_exist(section, "k_air_resistance"))
		cartridge_param.kAirRes		= pSettings->r_float(section, "k_air_resistance");
	else
		cartridge_param.kAirRes		= pSettings->r_float(BULLET_MANAGER_SECTION, "air_resistance_k");
	m_tracer				= !!pSettings->r_bool(section, "tracer");
	cartridge_param.buckShot		= pSettings->r_s32(  section, "buck_shot");
	cartridge_param.impair			= pSettings->r_float(section, "impair");
	cartridge_param.fWallmarkSize	= pSettings->r_float(section, "wm_size");
	R_ASSERT				(cartridge_param.fWallmarkSize>0);

	m_boxSize				= (u16)pSettings->r_s32(section, "box_size");
	m_boxCurr				= m_boxSize;	

	// GS's "shoot it and it goes off" rule, which used to reach hand grenades only. A round opts in with
	// explosion_on_hit; its blast comes from the fake missile it launches (that section already carries
	// every figure CExplosive::Load wants), so a VOG-25 on the ground makes the same bang as a fired one.
	if (READ_IF_EXISTS(pSettings, r_bool, section, "explosion_on_hit", FALSE) &&
		pSettings->line_exist(section, "fake_grenade_name"))
	{
		CExplosive::Load				(pSettings, pSettings->r_string(section, "fake_grenade_name"));
		CExplosive::LoadExplosionByHit	(section, flt_max);
		m_bExplosiveRound				= true;
	}
}

BOOL CWeaponAmmo::net_Spawn(CSE_Abstract* DC) 
{
	BOOL bResult			= inherited::net_Spawn	(DC);
	CSE_Abstract	*e		= (CSE_Abstract*)(DC);
	CSE_ALifeItemAmmo* l_pW	= smart_cast<CSE_ALifeItemAmmo*>(e);
	m_boxCurr				= l_pW->a_elapsed;
	
	if(m_boxCurr > m_boxSize)
		l_pW->a_elapsed		= m_boxCurr = m_boxSize;

	return					bResult;
}

void CWeaponAmmo::net_Destroy() 
{
	if (m_bExplosiveRound)	CExplosive::net_Destroy();
	inherited::net_Destroy	();
}

void CWeaponAmmo::OnH_B_Chield() 
{
	inherited::OnH_B_Chield	();
}

void CWeaponAmmo::OnH_B_Independent(bool just_before_destroy) 
{
	if(!Useful()) {
		
		if (Local()){
			DestroyObject	();
		}
		m_ready_to_destroy	= true;
	}
	inherited::OnH_B_Independent(just_before_destroy);
}


bool CWeaponAmmo::Useful() const
{
	// Если IItem еще не полностью использованый, вернуть true
	return !!m_boxCurr;
}
/*
s32 CWeaponAmmo::Sort(PIItem pIItem) 
{
	// Если нужно разместить IItem после this - вернуть 1, если
	// перед - -1. Если пофиг то 0.
	CWeaponAmmo *l_pA = smart_cast<CWeaponAmmo*>(pIItem);
	if(!l_pA) return 0;
	if(xr_strcmp(cNameSect(), l_pA->cNameSect())) return 0;
	if(m_boxCurr <= l_pA->m_boxCurr) return 1;
	else return -1;
}
*/
// Declared in ShootingObject.h. Lives here because GameMtlLib.h pulls in render types that do not
// compile in every translation unit -- this one already has GMLib.
u16 ResolveBulletMaterial(LPCSTR name, u16 fallback_idx)
{
	if (!name || !name[0])	return fallback_idx;
	// GetMaterial(LPCSTR) is editor-only in this build; GetMaterialID is the public existence check.
	if (GAMEMTL_NONE_ID == GMLib.GetMaterialID(name))
	{
		Msg("! bullet_material [%s] is not in the material library -- falling back", name);
		return fallback_idx;
	}
	return GMLib.GetMaterialIdx(name);
}

bool CWeaponAmmo::Get(CCartridge &cartridge) 
{
	if(!m_boxCurr) return false;
	cartridge.m_ammoSect = cNameSect();
	
	cartridge.param_s = cartridge_param;

	cartridge.m_flags.set(CCartridge::cfTracer ,m_tracer);
	cartridge.bullet_material_idx = ResolveBulletMaterial(
		READ_IF_EXISTS(pSettings, r_string, cNameSect().c_str(), "bullet_material", WEAPON_MATERIAL_NAME),
		GMLib.GetMaterialIdx(WEAPON_MATERIAL_NAME));
	cartridge.m_InvShortName = NameShort();
	--m_boxCurr;
	if(m_pInventory)m_pInventory->InvalidateState();
	return true;
}

void CWeaponAmmo::renderable_Render() 
{
	if(!m_ready_to_destroy)
		inherited::renderable_Render();
}

void CWeaponAmmo::UpdateCL() 
{
	// drives the explosion once it has been started (light, particles, the blast wave)
	if (m_bExplosiveRound)	CExplosive::UpdateCL();
	VERIFY2								(_valid(renderable.xform),*cName());
	inherited::UpdateCL	();
	VERIFY2								(_valid(renderable.xform),*cName());
	
	if(!IsGameTypeSingle())
		make_Interpolation	();

	VERIFY2								(_valid(renderable.xform),*cName());

}


void CWeaponAmmo::net_Relcase(CObject* O)
{
	if (m_bExplosiveRound)	CExplosive::net_Relcase(O);
	inherited::net_Relcase(O);
}

void CWeaponAmmo::OnEvent(NET_Packet& P, u16 type)
{
	// GE_GRENADE_EXPLODE arrives here -- this is what turns the queued event into an actual blast
	if (m_bExplosiveRound)	CExplosive::OnEvent(P, type);
	inherited::OnEvent(P, type);
}

// Shot while lying in the world -> cook off, on exactly the terms a hand grenade uses (CGrenade::Hit).
// The guard is CExplosive::Useful() spelled out: this class has a Useful() of its own about the box
// count, and a second hit in the same frame must not queue the explode event twice.
void CWeaponAmmo::Hit(SHit* pHDS)
{
	if (m_bExplosiveRound && CExplosive::Useful() && pHDS->who && CheckExplosionByHit(pHDS))
	{
		CExplosive::SetCurrentParentID	(pHDS->who->ID());
		Fvector normal;
		CExplosive::FindNormal			(normal);
		CExplosive::GenExplodeEvent		(Position(), normal);
	}
	inherited::Hit(pHDS);
}

void CWeaponAmmo::net_Export(NET_Packet& P) 
{
	inherited::net_Export	(P);
	
	P.w_u16					(m_boxCurr);
}

void CWeaponAmmo::net_Import(NET_Packet& P) 
{
	inherited::net_Import	(P);

	P.r_u16					(m_boxCurr);
}

CInventoryItem *CWeaponAmmo::can_make_killing	(const CInventory *inventory) const
{
	VERIFY					(inventory);

	TIItemContainer::const_iterator	I = inventory->m_all.begin();
	TIItemContainer::const_iterator	E = inventory->m_all.end();
	for ( ; I != E; ++I) {
		CWeapon		*weapon = smart_cast<CWeapon*>(*I);
		if (!weapon)
			continue;
		xr_vector<shared_str>::const_iterator	i = std::find(weapon->m_ammoTypes.begin(),weapon->m_ammoTypes.end(),cNameSect());
		if (i != weapon->m_ammoTypes.end())
			return			(weapon);
	}

	return					(0);
}

float CWeaponAmmo::Weight()
{
	float res = inherited::Weight();

	res *= (float)m_boxCurr/(float)m_boxSize;

	return res;
}