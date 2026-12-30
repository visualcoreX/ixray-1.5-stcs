#include "stdafx.h"
#include "entitycondition.h"
#include "inventoryowner.h"
#include "customoutfit.h"
#include "inventory.h"
#include "wound.h"
#include "level.h"
#include "game_cl_base.h"
#include "entity_alive.h"
#include "actor.h"
#include "../Include/xrRender/KinematicsAnimated.h"
#include "../Include/xrRender/Kinematics.h"
#include "object_broker.h"
#include "customzone.h"
#include "ai/monsters/BaseMonster/base_monster.h"

#define MAX_HEALTH 1.0f

// Console "dbg_hit_log": 0 off, 1 hits the actor deals or takes, 2 every hit (see ConditionHit).
int g_dbg_hit_log = 0;

// How big a burn wound a burn hit leaves; 0 disables them entirely (stock Clear Sky behaviour).
// Gunslinger's equivalent knob is wound_factor_for_hit_type_0. Read once -- ConditionHit is hot.
float gwr_burn_wound_factor()
{
	static float	s_k		= -1.0f;
	if (s_k < 0.0f)
		s_k = READ_IF_EXISTS(pSettings, r_float, "gwr_burning", "burn_wound_factor", 0.0f);
	return s_k;
}

// Multiplier on the GRADUAL damage a burn wound deals (BleedingSpeed -> UpdateHealth). 1 = stock.
float gwr_burn_damage_factor()
{
	static float	s_k		= -1.0f;
	if (s_k < 0.0f)
		s_k = READ_IF_EXISTS(pSettings, r_float, "gwr_burning", "burn_damage_factor", 1.0f);
	return s_k;
}

// Smallest RAW hit power (what the zone sent, before outfit and immunities) that may set the actor
// alight. A zone hits EVERYTHING inside its radius with
//     Power(dist) = max_start_power * (1 - attenuation*(dist/radius)^2)
// so this is really "how close to the flame you have to be": with the stock fire anomaly
// (max_start_power 1, attenuation 1) 0.5 covers the inner ~70% of the radius. Without it the far
// edge of the aura ignited the actor exactly like the flame in the middle. 0 = that old behaviour.
float gwr_burn_wound_min_power()
{
	static float	s_k		= -1.0f;
	if (s_k < 0.0f)
		s_k = READ_IF_EXISTS(pSettings, r_float, "gwr_burning", "burn_wound_min_power", 0.5f);
	return s_k;
}

// Same gate, but for fire that reaches the actor DIRECTLY instead of as an area effect -- today
// that means a fire poltergeist's flame column (CPolterFlame). It ray-tests the actor before every
// hit, so contact is already proven and there is no aura to gate against; its hit is also far
// weaker than an anomaly's (flame_hit_value 0.3 / 0.7, falling off along the column), so the zone
// threshold above silently made the flamer unable to set anyone alight at all. Raise this to demand
// a hit closer to the flame's root, or put it above flame_hit_value to turn the flamer's ignition off.
float gwr_burn_wound_min_power_direct()
{
	static float	s_k		= flt_max;
	if (s_k == flt_max)
		s_k = READ_IF_EXISTS(pSettings, r_float, "gwr_burning", "burn_wound_min_power_direct", 0.05f);
	return s_k;
}

// How much of a burn hit is taken out of the actor's STAMINA. Stock Clear Sky spends
// power_hit_part (0.1 in actor.ltx) of every hit, whatever its type -- and a fire anomaly hits
// over and over while you are inside it, so stamina sits at the floor and CActor::CanMove()
// (cant_walk_power_begin = 0.01) refuses to move the actor at all, again and again: the
// "he stops on every step" stutter. Actor only; NPCs keep the stock drain.
// -1 = stock behaviour (use power_hit_part), 0 = burning costs no stamina.
float gwr_burn_power_part()
{
	static float	s_k		= -2.0f;
	if (s_k < -1.0f)
		s_k = READ_IF_EXISTS(pSettings, r_float, "gwr_burning", "burn_power_part", 0.0f);
	return s_k;
}
#define MIN_HEALTH -0.01f


#define MAX_POWER 1.0f
#define MAX_RADIATION 1.0f
#define MAX_PSY_HEALTH 1.0f

CEntityConditionSimple::CEntityConditionSimple()
{
	max_health()		= MAX_HEALTH;
	SetHealth			( MAX_HEALTH );
}

CEntityConditionSimple::~CEntityConditionSimple()
{}

CEntityCondition::CEntityCondition(CEntityAlive *object)
:CEntityConditionSimple()
{
	VERIFY				(object);

	m_object			= object;

	m_use_limping_state = false;
	m_iLastTimeCalled	= 0;
	m_bTimeValid		= false;

	m_fPowerMax			= MAX_POWER;
	m_fRadiationMax		= MAX_RADIATION;
	m_fPsyHealthMax		= MAX_PSY_HEALTH;
	m_fEntityMorale		=  m_fEntityMoraleMax = 1.f;


	m_fPower			= MAX_POWER;
	m_fRadiation		= 0;
	m_fPsyHealth		= MAX_PSY_HEALTH;

	m_fMinWoundSize			= 0.00001f;

	
	m_fHealthHitPart		= 1.0f;
	m_fPowerHitPart			= 0.5f;

	m_fDeltaHealth			= 0;
	m_fDeltaPower			= 0;
	m_fDeltaRadiation		= 0;
	m_fDeltaPsyHealth		= 0;

	m_fHealthLost			= 0.f;
	m_pWho					= NULL;
	m_iWhoID				= 0;

	m_WoundVector.clear		();


	m_fHitBoneScale			= 1.f;
	m_fWoundBoneScale		= 1.f;

	m_bIsBleeding			= false;
	m_bCanBeHarmed			= true;
}

CEntityCondition::~CEntityCondition(void)
{
	ClearWounds				();
}

void CEntityCondition::SetBleedingSpeed(float value)
{
	ClearWounds();
	if (value <= 0.f)	return;
	CWound* w = xr_new<CWound>(BI_NONE);
	w->AddHit(value, ALife::eHitTypeWound);		// no AddWound: it randomises the size by 0.5..1.5
	m_WoundVector.push_back(w);
	m_bIsBleeding = true;
}

void CEntityCondition::ClearWounds()
{
	for(WOUND_VECTOR_IT it = m_WoundVector.begin(); m_WoundVector.end() != it; ++it)
		xr_delete(*it);
	m_WoundVector.clear();

	m_bIsBleeding = false;
}

void CEntityCondition::LoadCondition(LPCSTR entity_section)
{
	LPCSTR				section = READ_IF_EXISTS(pSettings,r_string,entity_section,"condition_sect",entity_section);

	m_change_v.load		(section,"");

	m_fMinWoundSize			= pSettings->r_float(section,"min_wound_size");
	m_fHealthHitPart		= pSettings->r_float(section,"health_hit_part");
	m_fPowerHitPart			= pSettings->r_float(section,"power_hit_part");

	m_use_limping_state		= !!(READ_IF_EXISTS(pSettings,r_bool,section,"use_limping_state",FALSE));
	m_limping_threshold		= READ_IF_EXISTS(pSettings,r_float,section,"limping_threshold",.5f);
}

void CEntityCondition::reinit	()
{
	m_iLastTimeCalled		= 0;
	m_bTimeValid			= false;

	max_health()			= MAX_HEALTH;
	m_fPowerMax				= MAX_POWER;
	m_fRadiationMax			= MAX_RADIATION;
	m_fPsyHealthMax			= MAX_PSY_HEALTH;

	m_fEntityMorale			=  m_fEntityMoraleMax = 1.f;

	//health()				= MAX_HEALTH;
	SetHealth				( MAX_HEALTH );
	m_fPower				= MAX_POWER;
	m_fRadiation			= 0;
	m_fPsyHealth			= MAX_PSY_HEALTH;

	m_fDeltaHealth			= 0;
	m_fDeltaPower			= 0;
	m_fDeltaRadiation		= 0;
	m_fDeltaCircumspection	= 0;
	m_fDeltaEntityMorale	= 0;
	m_fDeltaPsyHealth		= 0;

	m_fHealthLost			= 0.f;
	m_pWho					= NULL;
	m_iWhoID				= NULL;

	ClearWounds				();

}

void CEntityCondition::ChangeHealth(float value)
{
	VERIFY(_valid(value));	
	m_fDeltaHealth += (CanBeHarmed() || (value > 0)) ? value : 0;
}

void CEntityCondition::ChangePower(float value)
{
	m_fDeltaPower += value;
}

void CEntityCondition::ChangeRadiation(float value)
{
	m_fDeltaRadiation += value;
}

void CEntityCondition::ChangePsyHealth(float value)
{
	m_fDeltaPsyHealth += value;
}

void CEntityCondition::ChangeCircumspection(float value)
{
	m_fDeltaCircumspection += value;
}
void CEntityCondition::ChangeEntityMorale(float value)
{
	m_fDeltaEntityMorale += value;
}


// How much of the wound load is of this hit type (burn, for the fire anomaly). >0 = still burning.
float CEntityCondition::BleedingSpeedByType(ALife::EHitType hit_type) const
{
	float sz = 0.0f;
	for(WOUND_VECTOR::const_iterator it = m_WoundVector.begin(); m_WoundVector.end() != it; ++it)
		sz += (*it)->TypeSize(hit_type);
	return sz;
}

float CEntityCondition::BleedingSpeedExcept(ALife::EHitType skip_hit_type) const
{
	if(m_WoundVector.empty())	return 0.0f;
	float sum = 0.0f;
	for(WOUND_VECTOR::const_iterator it = m_WoundVector.begin(); m_WoundVector.end() != it; ++it)
		sum += ((*it)->TotalSize() - (*it)->TypeSize(skip_hit_type));
	return sum / m_WoundVector.size();
}

// Same shape as ChangeBleeding, but only the given hit type is touched -- see the header note.
// Positive percent heals, exactly as the caller of ChangeBleeding expects.
void CEntityCondition::ChangeBleedingByType(float percent, ALife::EHitType hit_type)
{
	for(WOUND_VECTOR_IT it = m_WoundVector.begin(); m_WoundVector.end() != it; ++it)
	{
		(*it)->IncarnationByType	(percent, m_fMinWoundSize, hit_type);
		if(0 == (*it)->TotalSize	())
			(*it)->SetDestroy		(true);
	}
}

void CEntityCondition::ChangeBleeding(float percent)
{
	// gwr: on the ACTOR, leave the burn out of it -- this is what bandages and the natural wound
	// regen call, and a bandage putting a fire out makes the whole thing pointless. Fire has its own
	// way out (beat it with your hands). NPCs keep stock behaviour, and so does everyone when the
	// feature is off. Gunslinger hooks this very function and masks burn off for the actor exactly so.
	int skip = (gwr_burn_wound_factor() > 0.0f && smart_cast<CActor*>(m_object))
					? int(ALife::eHitTypeBurn) : -1;

	//�������� ����
	for(WOUND_VECTOR_IT it = m_WoundVector.begin(); m_WoundVector.end() != it; ++it)
	{
		(*it)->Incarnation			(percent, m_fMinWoundSize, skip);
		if(0 == (*it)->TotalSize	())
			(*it)->SetDestroy		(true);
	}
}

bool RemoveWoundPred(CWound* pWound)
{
	if(pWound->GetDestroy())
	{
		xr_delete		(pWound);
		return			true;
	}
	return				false;
}

void  CEntityCondition::UpdateWounds		()
{
	//������ ��� �������� ���� �� ������
	m_WoundVector.erase(
		std::remove_if(
			m_WoundVector.begin(),
			m_WoundVector.end(),
			&RemoveWoundPred
		),
		m_WoundVector.end()
	);
}

void CEntityCondition::UpdateConditionTime()
{
	u64 _cur_time = (GameID() == eGameIDSingle) ? Level().GetGameTime() : Level().timeServer();

	if(m_bTimeValid)
	{
		if (_cur_time > m_iLastTimeCalled){
			float x					= float(_cur_time-m_iLastTimeCalled)/1000.0f;
			SetConditionDeltaTime	(x);

		}else 
			SetConditionDeltaTime(0.0f);
	}
	else
	{
		SetConditionDeltaTime	(0.0f);
		m_bTimeValid			= true;

		m_fDeltaHealth			= 0;
		m_fDeltaPower			= 0;
		m_fDeltaRadiation		= 0;
		m_fDeltaCircumspection	= 0;
		m_fDeltaEntityMorale	= 0;
	}

	m_iLastTimeCalled			= _cur_time;
}

//���������� ���������� � ����� �������� �������
void CEntityCondition::UpdateCondition()
{
	if(GetHealth()<=0)			return;
	//-----------------------------------------
	bool CriticalHealth			= false;

	if (m_fDeltaHealth+GetHealth() <= 0)
	{
		CriticalHealth			= true;
		m_object->OnCriticalHitHealthLoss();
	}
	else
	{
		if (m_fDeltaHealth<0) m_object->OnHitHealthLoss(GetHealth()+m_fDeltaHealth);
	}
	//-----------------------------------------
	UpdateHealth				();
	//-----------------------------------------
	if (!CriticalHealth && m_fDeltaHealth+GetHealth() <= 0)
	{
		CriticalHealth			= true;
		m_object->OnCriticalWoundHealthLoss();
	};
	//-----------------------------------------
	UpdatePower					();
	UpdateRadiation				();
	//-----------------------------------------
	if (!CriticalHealth && m_fDeltaHealth+GetHealth() <= 0)
	{
		CriticalHealth = true;
		m_object->OnCriticalRadiationHealthLoss();
	};
	//-----------------------------------------
	UpdatePsyHealth				();

	UpdateEntityMorale			();

	//health()					+= m_fDeltaHealth;
	SetHealth					( GetHealth() + m_fDeltaHealth );
	m_fPower					+= m_fDeltaPower;
	m_fPsyHealth				+= m_fDeltaPsyHealth;
	m_fEntityMorale				+= m_fDeltaEntityMorale;
	m_fRadiation				+= m_fDeltaRadiation;
	
	m_fDeltaHealth				= 0;
	m_fDeltaPower				= 0;
	m_fDeltaRadiation			= 0;
	m_fDeltaPsyHealth			= 0;
	m_fDeltaCircumspection		= 0;
	m_fDeltaEntityMorale		= 0;
	float	l_health			= GetHealth() ;
	clamp						(l_health,			MIN_HEALTH, max_health());
	SetHealth					(l_health);
	clamp						(m_fPower,			0.0f,		m_fPowerMax);
	clamp						(m_fRadiation,		0.0f,		m_fRadiationMax);
	clamp						(m_fEntityMorale,	0.0f,		m_fEntityMoraleMax);
	clamp						(m_fPsyHealth,		0.0f,		m_fPsyHealthMax);
}



float CEntityCondition::HitOutfitEffect( float hit_power, ALife::EHitType hit_type, s16 element, float ap, float armor_frac, float pierce, bool& add_wound )
{
    CInventoryOwner* pInvOwner		= smart_cast<CInventoryOwner*>(m_object);
	if(!pInvOwner)					return hit_power;

	CCustomOutfit* pOutfit			= (CCustomOutfit*)pInvOwner->inventory().m_slots[OUTFIT_SLOT].m_pIItem;
	if(!pOutfit)					return hit_power;

	//VERIFY( m_object != (CEntityAlive*)Actor() );

	float new_hit_power				= hit_power;

	if ( hit_type == ALife::eHitTypeFireWound )
	{
		new_hit_power				= pOutfit->HitThroughArmor( hit_power, element, ap, armor_frac, pierce, add_wound );
	}
	else
	{
		float one					= 0.1f;	// == void CRadioactiveZone::Affect(SZoneObjectInfo* O)
		if ( hit_type == ALife::eHitTypeWound || hit_type == ALife::eHitTypeWound_2 || hit_type == ALife::eHitTypeExplosion )
		{
			one = 1.0f;
		}

		float protect				= pOutfit->GetHitTypeProtection(hit_type,element);
		new_hit_power				-= protect * one;
		// ...or, for the anomaly types, the share of the hit it shows as -- whichever leaves less
		new_hit_power				= _min(new_hit_power, hit_power * (1.0f - AnomalyProtectionShare(protect, hit_type)));
		if( new_hit_power < 0.0f ) { new_hit_power = 0.0f; }
		
		//��������� ������������ �������
		pOutfit->Hit				(new_hit_power, hit_type);
	}
	if( bDebug )	Msg( "new_hit_power = %.3f  hit_type = %s  ap = %.3f", new_hit_power, ALife::g_cafHitType2String(hit_type), ap );

	return							new_hit_power;
}

bool CEntityCondition::IsAnomalyHitType(ALife::EHitType hit_type)
{
	return hit_type == ALife::eHitTypeRadiation || hit_type == ALife::eHitTypeBurn || hit_type == ALife::eHitTypeChemicalBurn
		|| hit_type == ALife::eHitTypeTelepatic || hit_type == ALife::eHitTypeShock;
}

// The anomaly protections -- an outfit's burn/shock/chemical_burn/radiation/telepatic_protection, the
// belt's summed *_immunity -- are a flat cut off every hit, tuned against the field anomalies (Z_RADIO),
// which hit 10 times a second with power*0.1: protection*0.1 comes off each tick. Against a one-off
// anomaly hit (an electra or fuzz burst, power 0.15..2) that same flat cut is next to nothing. So they
// also count as a SHARE of the hit: protection over the strongest field's power (the actor condition's
// *_zone_max_power, 0.166 -- what the inventory and the HUD already show them as), which right at that
// field's centre takes off exactly the flat cut. The caller keeps whichever leaves less of the hit: the
// fields play as they always did, a burst loses the share the HUD shows.
float CEntityCondition::AnomalyProtectionShare(float protection, ALife::EHitType hit_type)
{
	ALife::EInfluenceType infl;
	switch (hit_type)
	{
	case ALife::eHitTypeRadiation:		infl = ALife::infl_rad;		break;
	case ALife::eHitTypeBurn:			infl = ALife::infl_fire;	break;
	case ALife::eHitTypeChemicalBurn:	infl = ALife::infl_acid;	break;
	case ALife::eHitTypeTelepatic:		infl = ALife::infl_psi;		break;
	case ALife::eHitTypeShock:			infl = ALife::infl_electra;	break;
	default:							return 0.0f;
	}

	// read once, from the same section CActorCondition takes them from (NPC outfits use the actor's too)
	static float	s_max_power[ALife::infl_max_count];
	static bool		s_read		= false;
	if (!s_read)
	{
		LPCSTR keys[ALife::infl_max_count] = { "radio_zone_max_power", "fire_zone_max_power", "acid_zone_max_power", "psi_zone_max_power", "electra_zone_max_power" };
		LPCSTR sect		= READ_IF_EXISTS(pSettings, r_string, "actor", "condition_sect", "actor");
		for (int i = 0; i < ALife::infl_max_count; ++i)
			s_max_power[i]	= READ_IF_EXISTS(pSettings, r_float, sect, keys[i], 1.0f);
		s_read			= true;
	}

	if (s_max_power[infl] < EPS)
		return 0.0f;
	float share			= protection / s_max_power[infl];
	clamp				(share, 0.0f, 1.0f);
	return share;
}

float CEntityCondition::HitPowerEffect(float power_loss)
{
	CInventoryOwner* pInvOwner		 = smart_cast<CInventoryOwner*>(m_object);
	if(!pInvOwner)					 return power_loss;

	CCustomOutfit* pOutfit			= (CCustomOutfit*)pInvOwner->inventory().m_slots[OUTFIT_SLOT].m_pIItem;
	if(!pOutfit)					return power_loss;

	float new_power_loss			= power_loss*pOutfit->GetPowerLoss();

	return							new_power_loss;
}

CWound* CEntityCondition::AddWound(float hit_power, ALife::EHitType hit_type, u16 element)
{
	//������������ ����� �������� 64
	VERIFY(element  < 64 || BI_NONE == element);

	//��������� ����� �� ������� ������� � ���� �����
	WOUND_VECTOR_IT it = m_WoundVector.begin();
	for(;it != m_WoundVector.end(); it++)
	{
		if((*it)->GetBoneNum() == element)
			break;
	}
	
	CWound* pWound = NULL;

	//����� ����
	if (it == m_WoundVector.end())
	{
		pWound = xr_new<CWound>(element);
		pWound->AddHit(hit_power*::Random.randF(0.5f,1.5f), hit_type);
		m_WoundVector.push_back(pWound);
	}
	//������ 
	else
	{
		pWound = *it;
		pWound->AddHit(hit_power*::Random.randF(0.5f,1.5f), hit_type);
	}

	VERIFY(pWound);
	return pWound;
}

CWound* CEntityCondition::ConditionHit(SHit* pHDS)
{
	//��� ����� ��������� ���
	m_pWho = pHDS->who;
	m_iWhoID = (NULL != pHDS->who) ? pHDS->who->ID() : 0;

	bool bAddWound = pHDS->add_wound;
	
	float hit_power_org = pHDS->damage();
	float hit_power = hit_power_org;
	hit_power = HitOutfitEffect( hit_power_org, pHDS->hit_type, pHDS->boneID, pHDS->armor_piercing, pHDS->armor_frac, pHDS->pierce, bAddWound );

	// A mutant's damage to the actor, scaled by its actor_hit_damage_factor once the suit has had
	// its share. The suit takes its wound protection OFF the blow (HitOutfitEffect), so scaling the
	// blow itself would cut what gets through by far more in a good suit than in a bad one.
	if ( smart_cast<CActor*>(m_object) )
	{
		if ( const CBaseMonster* monster = smart_cast<const CBaseMonster*>(pHDS->who) )
		{
			hit_power *= monster->m_actor_hit_damage_factor;
		}
	}

	switch(pHDS->hit_type)
	{
	case ALife::eHitTypeTelepatic:
		hit_power *= m_HitTypeK[pHDS->hit_type];
		ChangePsyHealth(-hit_power);
		m_fHealthLost = hit_power*m_fHealthHitPart;
		m_fDeltaHealth -= CanBeHarmed() ? m_fHealthLost : 0;
		m_fDeltaPower -= hit_power*m_fPowerHitPart;
		bAddWound		=  false;
		break;
	case ALife::eHitTypeBurn:
		hit_power *= m_HitTypeK[pHDS->hit_type];
		m_fHealthLost = hit_power*m_fHealthHitPart*m_fHitBoneScale;
		m_fDeltaHealth -= CanBeHarmed() ? m_fHealthLost : 0;
		// Stamina share of a burn hit, config-gated for the actor (see gwr_burn_power_part).
		{
			float power_part = m_fPowerHitPart;
			if (gwr_burn_power_part() >= 0.0f && smart_cast<CActor*>(m_object))
				power_part = gwr_burn_power_part();
			m_fDeltaPower -= hit_power*power_part;
		}
		// Stock Clear Sky refuses a wound for burn hits, so the fire anomaly only ever drained health
		// -- nothing was left burning afterwards. The burn WOUND is what "the actor is on fire" means
		// (both to us and to [entity_fire_particles]), so let it through, config-gated the way
		// Gunslinger does it (its wound_factor_for_hit_type_0). 0 = stock behaviour.
		// Actor only: this whole burning feature is his. NPCs keep stock Clear Sky (no burn wound, just
		// the health tick above), so nothing about their fire behaviour or balance changes.
		// ...and only from a hit strong enough to BE the flame. The zone hits everything inside its
		// radius with a power that falls off with distance, so without this the aura's outermost,
		// nearly harmless tick set the actor on fire just like standing in the fire column did.
		// A fire poltergeist is not a zone: it aims a flame column and ray-tests the actor before each
		// hit, so it gets the direct threshold instead -- otherwise the anomaly gate above swallowed its
		// attack, which is weaker than any anomaly, and its fire never ignited anybody. The zone may hit
		// under an owner's id (an artefact-deployed anomaly), so look at weaponID too -- CCustomZone
		// always puts itself there.
		{
			CObject*	hit_source	= pHDS->who;
			CCustomZone* zone		= smart_cast<CCustomZone*>(hit_source);
			if (!zone && pHDS->weaponID && (pHDS->weaponID != u16(-1)))
				zone	= smart_cast<CCustomZone*>(Level().Objects.net_Find(pHDS->weaponID));

			float		min_power	= zone ? gwr_burn_wound_min_power() : gwr_burn_wound_min_power_direct();
			// A FRACTION OF *THIS* ANOMALY'S OWN PEAK, not an absolute number. The zone hits with
			// max_start_power * RelativePower(dist), so a share of max_start_power is what actually means
			// "how close to the flame" -- which is what this gate is for. Held as an absolute it silently
			// depended on the anomaly being a full-strength one: the WEAK thermal mines
			// (mar_zone_mine_thermal_weak, and the other _weak variants) never reach 0.5 anywhere inside
			// them, not even dead centre, so they could not set the actor alight at all.
			if (zone && zone->GetMaxPower() > EPS_S)
				min_power	*= zone->GetMaxPower();

			bAddWound		=  (gwr_burn_wound_factor() > 0.0f) && (smart_cast<CActor*>(m_object) != NULL)
							&& (hit_power_org >= min_power);
		}
		hit_power		*= (bAddWound ? gwr_burn_wound_factor() : 1.0f);
		break;
	case ALife::eHitTypeChemicalBurn:
		hit_power *= m_HitTypeK[pHDS->hit_type];
		m_fHealthLost = hit_power*m_fHealthHitPart;
		m_fDeltaHealth -= CanBeHarmed() ? m_fHealthLost : 0;
		m_fDeltaPower -= hit_power*m_fPowerHitPart;
		break;
	case ALife::eHitTypeShock:
		hit_power		*= m_HitTypeK[pHDS->hit_type];
		m_fHealthLost	=  hit_power*m_fHealthHitPart;
		m_fDeltaHealth -= CanBeHarmed() ? m_fHealthLost : 0;
		m_fDeltaPower	-= hit_power*m_fPowerHitPart;
		bAddWound		=  false;
		break;
	case ALife::eHitTypeRadiation:
		m_fDeltaRadiation += hit_power;
		return NULL;
		break;
	case ALife::eHitTypeExplosion:
	case ALife::eHitTypeStrike:
	case ALife::eHitTypePhysicStrike:
		hit_power *= m_HitTypeK[pHDS->hit_type];
		m_fHealthLost = hit_power*m_fHealthHitPart;
		m_fDeltaHealth -= CanBeHarmed() ? m_fHealthLost : 0;
		m_fDeltaPower -= hit_power*m_fPowerHitPart;
		break;
	case ALife::eHitTypeFireWound:
	case ALife::eHitTypeWound:
		hit_power *= m_HitTypeK[pHDS->hit_type];
		m_fHealthLost = hit_power*m_fHealthHitPart*m_fHitBoneScale;
		m_fDeltaHealth -= CanBeHarmed() ? m_fHealthLost : 0;
		m_fDeltaPower -= hit_power*m_fPowerHitPart;
		break;
	default:
		{
			R_ASSERT2(0,"unknown hit type");
		}break;
	}

	if (bDebug) Msg("%s hitted in %s with %f[%f]", m_object->Name(), smart_cast<IKinematics*>(m_object->Visual())->LL_BoneName_dbg(pHDS->boneID), m_fHealthLost*100.0f, hit_power_org);

	// Temporary balance aid: "dbg_hit_log 1" logs every hit the actor deals or takes, 2 every hit.
	// power is what reached the condition (a monster's skin or a stalker's bone armour has already
	// cut it); lost is the health it takes after the hit-type immunity and bone scale; the last pair
	// is the health before this frame's hits and what is left after them (several hits from one
	// bullet in a frame each print the running total). Radiation returned above and never prints.
	if (g_dbg_hit_log > 0)
	{
		CObject*	actor		= Actor();
		bool		involved	= actor && (pHDS->who == actor || m_object == actor);
		if (g_dbg_hit_log > 1 || involved)
		{
			IKinematics*	K		= smart_cast<IKinematics*>(m_object->Visual());
			LPCSTR			bone	= (K && pHDS->boneID != BI_NONE && pHDS->boneID < K->LL_BoneCount())
										? K->LL_BoneName_dbg(pHDS->boneID) : "-";
			Msg("~ hit %s [%s] by %s | %s bone %s x%.2f | ap %.2f af %.2f power %.3f | lost %.3f | health %.3f -> %.3f",
				m_object->Name(), m_object->cNameSect().c_str(),
				pHDS->who ? pHDS->who->cName().c_str() : "-",
				ALife::g_cafHitType2String(pHDS->hit_type), bone, m_fHitBoneScale,
				pHDS->armor_piercing, pHDS->armor_frac, hit_power_org, m_fHealthLost,
				GetHealth(), GetHealth() + m_fDeltaHealth);
		}
	}
	//���� ����������� ������ ������
	if( bAddWound && GetHealth()>0 )
	{
		return AddWound(hit_power*m_fWoundBoneScale, pHDS->hit_type, pHDS->boneID);
	}else{
		return NULL;
	}
}


float CEntityCondition::BleedingSpeed()
{
	float bleeding_speed		=0;

	// gwr: the burn part of a wound can pull harder than the rest. This is the gradual damage --
	// UpdateHealth turns this into the health drain -- not the anomaly's hit, which is untouched.
	// k=1 (or the feature off) leaves the stock sum exactly as it was.
	float burn_k				= (gwr_burn_wound_factor() > 0.0f && smart_cast<CActor*>(m_object))
									? gwr_burn_damage_factor() : 1.0f;

	for(WOUND_VECTOR_IT it = m_WoundVector.begin(); m_WoundVector.end() != it; ++it)
	{
		bleeding_speed			+= (*it)->TotalSize();
		if(!fsimilar(burn_k, 1.0f))
			bleeding_speed		+= (*it)->TypeSize(ALife::eHitTypeBurn) * (burn_k - 1.0f);
	}

	return (m_WoundVector.empty() ? 0.f : bleeding_speed / m_WoundVector.size());
}


void CEntityCondition::UpdateHealth()
{
	float bleeding_speed		= BleedingSpeed() * m_fDeltaTime * m_change_v.m_fV_Bleeding;
	m_bIsBleeding				= fis_zero(bleeding_speed)?false:true;
	m_fDeltaHealth				-= CanBeHarmed() ? bleeding_speed : 0;
	m_fDeltaHealth				+= m_fDeltaTime * m_change_v.m_fV_HealthRestore;
	
	VERIFY						(_valid(m_fDeltaHealth));
	ChangeBleeding				(m_change_v.m_fV_WoundIncarnation * m_fDeltaTime);
}

void CEntityCondition::UpdatePower()
{
}

void CEntityCondition::UpdatePsyHealth()
{
	m_fDeltaPsyHealth += m_change_v.m_fV_PsyHealth*m_fDeltaTime;
}

void CEntityCondition::UpdateRadiation()
{
	if(m_fRadiation>0)
	{
		m_fDeltaRadiation -= m_change_v.m_fV_Radiation*
							m_fDeltaTime;

		m_fDeltaHealth -= CanBeHarmed() ? m_change_v.m_fV_RadiationHealth*m_fRadiation*m_fDeltaTime : 0.0f;
	}
}

void CEntityCondition::UpdateEntityMorale()
{
	if(m_fEntityMorale<m_fEntityMoraleMax)
	{
		m_fDeltaEntityMorale += m_change_v.m_fV_EntityMorale*m_fDeltaTime;
	}
}


bool CEntityCondition::IsLimping() const
{
	if (!m_use_limping_state)
		return	(false);
	return (m_fPower*GetHealth() <= m_limping_threshold);
}

void CEntityCondition::save	(NET_Packet &output_packet)
{
	u8 is_alive	= (GetHealth()>0.f)?1:0;
	
	output_packet.w_u8	(is_alive);
	if(is_alive)
	{
		save_data						(m_fPower,output_packet);
		save_data						(m_fRadiation,output_packet);
		save_data						(m_fEntityMorale,output_packet);
		save_data						(m_fPsyHealth,output_packet);

		output_packet.w_u8				((u8)m_WoundVector.size());
		for(WOUND_VECTOR_IT it = m_WoundVector.begin(); m_WoundVector.end() != it; it++)
			(*it)->save(output_packet);
	}
}

void CEntityCondition::load	(IReader &input_packet)
{
	m_bTimeValid = false;

	u8 is_alive				= input_packet.r_u8	();
	if(is_alive)
	{
		load_data						(m_fPower,input_packet);
		load_data						(m_fRadiation,input_packet);
		load_data						(m_fEntityMorale,input_packet);
		load_data						(m_fPsyHealth,input_packet);

		ClearWounds();
		m_WoundVector.resize(input_packet.r_u8());
		if(!m_WoundVector.empty())
			for(u32 i=0; i<m_WoundVector.size(); i++)
			{
				CWound* pWound = xr_new<CWound>(BI_NONE);
				pWound->load(input_packet);
				m_WoundVector[i] = pWound;
			}
	}
}

void CEntityCondition::SConditionChangeV::load(LPCSTR sect, LPCSTR prefix)
{
	string256				str;
	m_fV_Circumspection		= 0.01f;

	strconcat				(sizeof(str),str,"radiation_v",prefix);
	m_fV_Radiation			= pSettings->r_float(sect,str);
	strconcat				(sizeof(str),str,"radiation_health_v",prefix);
	m_fV_RadiationHealth	= pSettings->r_float(sect,str);
	strconcat				(sizeof(str),str,"morale_v",prefix);
	m_fV_EntityMorale		= pSettings->r_float(sect,str);
	strconcat				(sizeof(str),str,"psy_health_v",prefix);
	m_fV_PsyHealth			= pSettings->r_float(sect,str);	
	strconcat				(sizeof(str),str,"bleeding_v",prefix);
	m_fV_Bleeding			= pSettings->r_float(sect,str);
	strconcat				(sizeof(str),str,"wound_incarnation_v",prefix);
	m_fV_WoundIncarnation	= pSettings->r_float(sect,str);
	strconcat				(sizeof(str),str,"health_restore_v",prefix);
	m_fV_HealthRestore		= READ_IF_EXISTS(pSettings,r_float,sect, str,0.0f);
}

void CEntityCondition::remove_links	(const CObject *object)
{
	if (m_pWho != object)
		return;

	m_pWho					= m_object;
	m_iWhoID				= m_object->ID();
}
