////////////////////////////////////////////////////////////////////////////
//	Module 		: damage_manager.cpp
//	Created 	: 02.10.2001
//  Modified 	: 19.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Damage manager
////////////////////////////////////////////////////////////////////////////


#include "stdafx.h"
#include "damage_manager.h"
#include "../xrEngine/xr_object.h"
#include "../Include/xrRender/Kinematics.h"
#include "../xrEngine/bone.h"

CDamageManager::CDamageManager			()
{
	m_default_thickness	= 0.5f;
}

CDamageManager::~CDamageManager			()
{
}

DLL_Pure *CDamageManager::_construct	()
{
	m_object				= smart_cast<CObject*>(this);
	VERIFY					(m_object);
	return					(m_object);
}

void CDamageManager::reload				(LPCSTR section,CInifile* ini)
{
	m_default_hit_factor	= 1.f;
	m_default_wound_factor	= 1.f;

	bool section_exist		= ini && ini->section_exist(section);
	
	// прочитать дефолтные параметры
	if (section_exist) {
		string32 buffer;
		if (ini->line_exist(section,"default")) {
			LPCSTR value			= ini->r_string(section,"default");
			m_default_hit_factor	= (float)atof(_GetItem(value,0,buffer));
			m_default_wound_factor  = (float)atof(_GetItem(value,2,buffer));
		}
	}

	//инициализировать default параметрами
	init_bones		(section,ini);

	// записать поверху прописанные параметры
	if (section_exist) {
		load_section	(section,ini);
	}
}

void CDamageManager::reload(LPCSTR section,LPCSTR line,CInifile* ini)
{
	if (ini && ini->section_exist(section) && ini->line_exist(section,line)) 
		reload(ini->r_string(section,line),ini);	
	else 
		reload(section,0);
}

void CDamageManager::init_bones(LPCSTR section,CInifile* ini)
{
	IKinematics				*kinematics = smart_cast<IKinematics*>(m_object->Visual());
	VERIFY					(kinematics);
	for(u16 i = 0; i<kinematics->LL_BoneCount(); i++)
	{
		CBoneInstance			&bone_instance = kinematics->LL_GetBoneInstance(i);
		bone_instance.set_param	(0,m_default_hit_factor);
		bone_instance.set_param	(1,1.f);
		bone_instance.set_param	(2,m_default_wound_factor);
	}
}
void CDamageManager::load_section(LPCSTR section,CInifile* ini)
{
	string32				buffer;
	IKinematics				*kinematics = smart_cast<IKinematics*>(m_object->Visual());
	CInifile::Sect			&damages = ini->r_section(section);
	for (CInifile::SectCIt i=damages.Data.begin(); damages.Data.end() != i; ++i) {
		if (xr_strcmp(*(*i).first,"default")) { // read all except default line
			VERIFY					(m_object);
			int						bone = kinematics->LL_BoneID(i->first);
			R_ASSERT2				(BI_NONE != bone, *(*i).first);
			CBoneInstance			&bone_instance = kinematics->LL_GetBoneInstance(u16(bone));
			bone_instance.set_param	(0,(float)atof(_GetItem(*(*i).second,0,buffer)));
			bone_instance.set_param	(1,(float)atoi(_GetItem(*(*i).second,1,buffer)));
			bone_instance.set_param	(2,(float)atof(_GetItem(*(*i).second,2,buffer)));
			if (_GetItemCount(*(*i).second) < 4)
			{
				bone_instance.set_param	(3,(float)atof(_GetItem(*(*i).second,0,buffer)));
			}
			else
			{
				bone_instance.set_param	(3,(float)atof(_GetItem(*(*i).second,3,buffer)));
			}
			if(0==bone && (fis_zero(bone_instance.get_param(0)) || fis_zero(bone_instance.get_param(2)) ) ){
				string256 error_str;
				xr_sprintf(error_str,"hit_scale and wound_scale for root bone cannot be zero. see section [%s]",section);
				R_ASSERT2(0,error_str);
			}
		}
	}
}


void  CDamageManager::HitScale			(const int element, float& hit_scale, float& wound_scale, bool aim_bullet)
{
	if(BI_NONE == u16(element))
	{
		//считаем что параметры для BI_NONE заданы как 1.f 
		hit_scale = 1.f * m_default_hit_factor;
		wound_scale = 1.f * m_default_wound_factor;
		return;
	}

	IKinematics* V		= smart_cast<IKinematics*>(m_object->Visual());			VERIFY(V);
	// get hit scale
	float scale = 0.f;	

	if ( aim_bullet )
	{
		scale			= V->LL_GetBoneInstance(u16(element)).get_param(3);
	}

	// in case when not 1st bullet or 1st bullet has scale unset (== 0)
	if ( !aim_bullet || !scale )
	{
		scale			= V->LL_GetBoneInstance(u16(element)).get_param(0);
	}

	hit_scale			= scale;
	
	// get wound scale
	scale				= V->LL_GetBoneInstance(u16(element)).get_param(2);
	wound_scale			= scale;
}

void CDamageManager::reload_bone_thickness(LPCSTR section, CInifile* ini)
{
	m_bone_thickness.clear		();
	m_default_thickness			= 0.5f;

	if (!ini || !ini->section_exist(section) || !ini->line_exist(section, "thickness"))
		return;

	LPCSTR thickness_sect		= ini->r_string(section, "thickness");
	IKinematics* kinematics		= smart_cast<IKinematics*>(m_object->Visual());
	if (!kinematics || !ini->section_exist(thickness_sect))
	{
		Msg						("! [%s]: thickness section [%s] not found, bone materials decide", section, thickness_sect);
		return;
	}

	m_default_thickness			= READ_IF_EXISTS(ini, r_float, thickness_sect, "default", 0.5f);
	m_bone_thickness.assign		(kinematics->LL_BoneCount(), m_default_thickness);

	// A bone the visual does not have is a typo or a different skeleton: say so once per section and
	// bone, not on every spawn, and leave it out.
	static xr_set<xr_string>	reported;

	CInifile::Sect& lines		= ini->r_section(thickness_sect);
	for (CInifile::SectCIt i = lines.Data.begin(); lines.Data.end() != i; ++i)
	{
		if (!xr_strcmp(*i->first, "default"))
			continue;

		u16 bone_id				= kinematics->LL_BoneID(i->first);
		if (BI_NONE == bone_id)
		{
			xr_string key		= xr_string(thickness_sect) + "|" + *i->first;
			if (reported.insert(key).second)
				Msg				("! [%s]: visual [%s] has no bone [%s], its thickness is ignored", thickness_sect, *m_object->cNameVisual(), *i->first);
			continue;
		}

		m_bone_thickness[bone_id]	= (float)atof(*i->second);
	}
}
