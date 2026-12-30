////////////////////////////////////////////////////////////////////////////
//	Module 		: damage_manager.h
//	Created 	: 02.10.2001
//  Modified 	: 19.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Damage manager
////////////////////////////////////////////////////////////////////////////

#pragma once

class CDamageManager {
protected:
	float				m_default_hit_factor;
	float				m_default_wound_factor;
	CObject				*m_object;

public:
						CDamageManager	();
	virtual				~CDamageManager	();
	virtual	DLL_Pure	*_construct		();
	virtual	void		reload			(LPCSTR section,CInifile* ini);
	virtual	void		reload			(LPCSTR section,LPCSTR sub_section,CInifile* ini);
	
	virtual	void		HitScale		(const int bone_num, float& hit_scale, float& wound_scale, bool aim_bullet=false);

	// Bone "thickness": the k_ap a bullet must beat to go on through that bone, used by
	// CBulletManager::ObjectHit in place of the bone material's shoot factor (0.75 for every
	// creatures\* material). Read from the section the creature names in its `thickness` line:
	// "bone = value" lines, `default` for every bone not listed (0.5 when the line is absent).
	// No `thickness` line -- the bone material decides, as in stock. Returns false (and leaves
	// `thickness` alone) when this object has no such section.
			void		reload_bone_thickness(LPCSTR section, CInifile* ini);
	IC		bool		BoneThickness	(u16 bone_id, float& thickness) const
	{
		if (m_bone_thickness.empty())
			return				(false);
		thickness				= (bone_id < m_bone_thickness.size()) ? m_bone_thickness[bone_id] : m_default_thickness;
		return					(true);
	}

private:
	xr_vector<float>	m_bone_thickness;		// by bone ID; empty = no `thickness` section
	float				m_default_thickness;

private:
			void		load_section	(LPCSTR section,CInifile* ini);
			// init default params
			void		init_bones		(LPCSTR section,CInifile* ini);
};

#include "damage_manager_inline.h"