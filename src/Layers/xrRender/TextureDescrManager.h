#ifndef _TextureDescrManager_included_
#define _TextureDescrManager_included_

#pragma once
#include "ETextureParams.h"

class CTextureDescrMngr
{
#ifdef USE_DX10
public:
	struct ggx_material : R_constant_setup
	{
		float gloss = 0.7f;
		float env_strength = 1.f;
		u32 response = 0;
		bool colored = false;
		shared_str map;
		void setup(R_constant* C) override;
	};
	ggx_material* GetGGX(const shared_str& texture);
	bool HasGGXColor() const { return m_ggx_color; }
private:
	bool m_ggx_color = false;
	xr_map<shared_str, ggx_material> m_ggx;
	void LoadGGX();
#endif
	struct texture_assoc
	{
		shared_str			detail_name;
		R_constant_setup*	cs;
		u8					usage;
        texture_assoc       () : cs(NULL), usage(0) {}
		~texture_assoc		() { xr_delete(cs); }

	};
	struct texture_spec
	{
		shared_str			m_bump_name;
		float				m_material;
		bool				m_use_steep_parallax;
	};
	struct texture_desc{
		texture_assoc*		m_assoc;
		texture_spec*		m_spec;
        texture_desc            ():m_assoc(NULL),m_spec(NULL){}
	};

	using map_TD = xr_map<shared_str, texture_desc>;
	using map_TDIt = map_TD::iterator;

	map_TD									m_texture_details;

	// What one .thm contributes (only image, terrain and normal-map textures do). Read from the .thm
	// itself or from the disk cache of them (TextureDescrManager.cpp), applied the same way either way.
	struct thm_record
	{
		xr_string			name;			// texture name, extension dropped
		bool				has_assoc;		// a detail texture (detail_* below)
		xr_string			detail_name;
		float				detail_scale;
		u8					usage;			// bit 0 diffuse detail, bit 1 bump detail
		float				material;		// material + material_weight
		xr_string			bump_name;		// empty: no bump
		bool				steep_parallax;
	};

	void		LoadTHM		(LPCSTR initial);
	void		ApplyTHM	(const thm_record& r);

public:
	void		Load		();
	void		UnLoad		();
public:
	shared_str	GetBumpName		(const shared_str& tex_name) const;
	float		GetMaterial		(const shared_str& tex_name) const;
	void		GetTextureUsage	(const shared_str& tex_name, BOOL& bDiffuse, BOOL& bBump) const;
	BOOL		GetDetailTexture(const shared_str& tex_name, LPCSTR& res, R_constant_setup* &CS) const;
	BOOL		UseSteepParallax(const shared_str& tex_name) const;
};
#endif