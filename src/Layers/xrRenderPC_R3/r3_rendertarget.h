#pragma once

class light;

//#define DU_SPHERE_NUMVERTEX 92
//#define DU_SPHERE_NUMFACES	180
//#define DU_CONE_NUMVERTEX	18
//#define DU_CONE_NUMFACES	32
//	no less than 2
#define	VOLUMETRIC_SLICES	100

class CRenderTarget		: public IRender_Target
{
private:
	u32							dwWidth;
	u32							dwHeight;
	u32							dwAccumulatorClearMark;
public:
	enum	eStencilOptimizeMode
	{
		SO_Light = 0,	//	Default
		SO_Combine,		//	Default
	};

	u32							dwLightMarkerID;
	// Stencil bit 0x02, "keep it dry": the optics' glass (wpn\lenses, Blender_Model_EbB) writes it with the G-buffer's
	// 0x01, and the dynamic wet surfaces (draw_rain) leave its pixels out -- the rain's gloss there was a flat sheen the
	// glass's own mirror (model_sniperlens.ps) knows nothing of, lit up by any lamp nearby. The bit is free until the
	// rain has run: the G-buffer writes ref 0x01 through mask 0x7f, so it is 0 elsewhere; the MSAA edges take 0x80;
	// everything after tests bit 0 (and 0x80), or ">= 1", or a light's marker -- odd and >= 5, written over it.
	static constexpr u32		STENCIL_DRY			= 0x02;
	//
	IBlender*					b_occq;
	IBlender*					b_accum_mask;
	IBlender*					b_accum_direct;
	IBlender*					b_accum_point;
	IBlender*					b_accum_spot;
	IBlender*					b_accum_reflected;
	IBlender*					b_bloom;
	IBlender*					b_luminance;
	IBlender*					b_combine;
   IBlender*					b_postprocess_msaa;
   IBlender*					b_bloom_msaa;
   IBlender*					b_combine_msaa[8];
   IBlender*					b_accum_mask_msaa[8];
	IBlender*					b_accum_spot_msaa[8];
	IBlender*					b_accum_direct_msaa[8];
	IBlender*					b_accum_direct_volumetric_msaa[8];
	IBlender*					b_accum_direct_volumetric_sun_msaa[8];
	IBlender*					b_accum_volumetric_msaa[8];
	IBlender*					b_accum_point_msaa[8];
	IBlender*					b_accum_reflected_msaa[8];
	IBlender*					b_ssao;
	IBlender*					b_hud_shadow;
	IBlender*					b_ssao_msaa[8];

	IBlender* b_fxaa;
	IBlender* b_smaa;
	IBlender* b_scope_distort;

#ifdef DEBUG
	struct		dbg_line_t		{
		Fvector	P0,P1;
		u32		color;
	};
	xr_vector<std::pair<Fsphere,Fcolor> >		dbg_spheres;
	xr_vector<dbg_line_t>										dbg_lines;
	xr_vector<Fplane>												dbg_planes;
#endif

	// MRT-path
	ref_rt						rt_Depth;			// Z-buffer like - initial depth
   ref_rt                  rt_MSAADepth;     // z-buffer for MSAA deferred shading
   ref_rt                  rt_Generic_0_r;   // resolved generic 1
   ref_rt                  rt_Generic_1_r;   // resolved generic 1
   ref_rt                  rt_Generic;
	ref_rt rt_Back_Buffer;
	ref_rt						rt_GGXChroma;
	ref_rt						rt_Position;		// 64bit,	fat	(x,y,z,?)				(eye-space)
	ref_rt						rt_Normal;			// 64bit,	fat	(x,y,z,hemi)			(eye-space)
	ref_rt						rt_Color;			// 64/32bit,fat	(r,g,b,specular-gloss)	(or decompressed MET-8-8-8-8)

	// 
	ref_rt						rt_Accumulator;		// 64bit		(r,g,b,specular)
	ref_rt						rt_Accumulator_temp;// only for HW which doesn't feature fp16 blend
	ref_rt						rt_Generic_0;		// 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.
	// 3D PDA: PDA window snapshot, sampled by the model's screen material as $user$ui. Always
	// 1-sample: it gets sampled in a shader, so it can't be an MSAA target.
	ref_rt						rt_ui;
	// 3D PiP scope lens (magnified scene) + last-normal-frame keep; 1-sample (sampled by the lens shader).
	ref_rt						rt_scope;
	ref_rt						rt_scope_save;
	// GS's second lens capture $user$scopeui ("scope render with UI"). Electronic optics sample it instead
	// of $user$scope (the gauss's models_zoom_gauss.s binds s_vp2 to it) -- absent, that lens reads black.
	ref_rt						rt_scope_ui;
	// The lens-off prism mode while its lens fades: the finished look through the glass on the last frame WITHOUT
	// the eyepiece's cut (CaptureScopeHudLayer), for the frame with the cut to show.
	ref_rt						rt_scope_hud;
	// ...and the FINISHED pictures (bloom, the sun's volumetric shafts, DOF -- all that the combine adds over the
	// hud) of the last frame without the cut and of the last one with it, which the late pass mixes over the glass
	// by the lens's fade (CaptureScopeLateLayer, model_scope_late.ps)
	ref_rt						rt_scope_late;
	ref_rt						rt_scope_late_cut;
	// ...and the distortion mask of the frame before the glass took itself out of it, for that lens to warp its
	// world by (the lens-off prism mode; phase_combine, scope_field.h lens_prism_distort)
	ref_rt						rt_scope_distort;
	// ...and the HDR half of the frame as the world left it under the glass, for the glass to resample into it as the
	// lens resamples the picture, before the bloom is built (phase_scope_hdr, model_scope_hdr.ps)
	ref_rt						rt_scope_hdr;
	// Laser beams: how much blend-shaded smoke/dust (R, G) and rain (B, A) covers each pixel and how far
	// away it is (coverage, coverage-weighted view depth). Half-res, 1-sample, sampled by laser_beam.ps.
	ref_rt						rt_laser_dens;
	ref_geom					g_laser_beam;
	xr_map<shared_str, ref_shader>	s_laser_beam;	// one per noise texture
	ref_shader					s_laser_dens_rain;
	ref_shader					s_laser_dot;		// the procedural dot at the end of a beam
	// The cubemap the hud's glass mirrors (CRender::render_lens_cube; shaders lens_cube.h): a face's own small
	// G-buffer (position, normal -- unused with the G-buffer optimisation --, colour, depth) and the six faces lit,
	// in a real cube texture with mips (a ref_rt has neither faces nor mips)
	ref_rt						rt_cube_P;
	ref_rt						rt_cube_N;
	ref_rt						rt_cube_C;
	ref_rt						rt_cube_Z;
	ID3DTexture2D*				t_lens_cube_surf = nullptr;
	ID3DRenderTargetView*		rt_lens_cube[6] = {};	// a view of each face's top level
	ref_texture					t_lens_cube;
	ref_shader					s_lens_cube;
	bool						m_lens_cube_clear;	// the cube holds no face (alpha 0 everywhere: the glass keeps the sky)
	u32							m_lens_cube_face;	// the face drawn next (+x -x +y -y +z -z)
	xr_map<shared_str, ref_shader>	s_torch_dust;	// dust in handheld torches' cones, one per noise texture
	bool						m_laser_dens_valid;	// the density buffer holds this frame's smoke
	// Rain refraction: dxRainRender keeps here the streaks it drew this frame, phase_rain_distort draws
	// them once more into the distortion mask. The mask cannot take them when the rain is drawn: until
	// the bloom has run, rt_Generic_1 still holds the combine's bright pass.
	xr_vector<FVF::LIT>			m_rain_distort;		// sized once, to the most streaks seen
	u32							m_rain_distort_count;
	ref_shader					s_rain_distort;
	ref_geom					g_rain_distort;
	ref_rt						rt_Generic_1;		// 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.
	//	Igor: for volumetric lights
	ref_rt						rt_Generic_2;		// 32bit		(r,g,b,a)				// post-process, intermidiate results, etc.
	ref_rt						rt_Bloom_1;			// 32bit, dim/4	(r,g,b,?)
	ref_rt						rt_Bloom_2;			// 32bit, dim/4	(r,g,b,?)
	ref_rt						rt_LUM_64;			// 64bit, 64x64,	log-average in all components
	ref_rt						rt_LUM_8;			// 64bit, 8x8,		log-average in all components

	ref_rt						rt_LUM_pool[CHWCaps::MAX_GPUS*2]	;	// 1xfp32,1x1,		exp-result -> scaler
	ref_texture				t_LUM_src		;	// source
	ref_texture				t_LUM_dest		;	// destination & usage for current frame

	// env
	ref_texture				t_envmap_0		;	// env-0
	ref_texture				t_envmap_1		;	// env-1

	// smap
	ref_rt						rt_smap_surf;	// 32bit,		color
	ref_rt						rt_smap_depth;	// 24(32) bit,	depth 
	ref_rt						rt_smap_depth_minmax;	//	is used for min/max sm
//	TODO: DX10: CHeck if we need old-style SMAP
//	IDirect3DSurface9*			rt_smap_ZB;		//

	//	Igor: for async screenshots
	ID3DTexture2D*			t_ss_async;				//32bit		(r,g,b,a) is situated in the system memory
	// the adapted luminance read back for the game (phase_luminance_readback)
	ID3DTexture2D*			t_lum_read;				//1x1 fp32, in the system memory
	bool					lum_read_pending;
	u32						lum_read_time;
	Fvector3				lum_read_middlegray;	// the MiddleGray the read value was made with
	Fvector3				lum_middlegray;			// ...this frame's (phase_luminance)
	void					phase_luminance_readback(u32 gpu_id);

	// Textures
	ID3DTexture3D*			t_material_surf;
	ref_texture					t_material;

	ID3DTexture2D*			t_noise_surf	[TEX_jitter_count];
	ref_texture					t_noise				[TEX_jitter_count];
private:
	ref_shader s_fxaa;
	ref_shader s_smaa;
	ref_shader s_scope_distort;

	// OCCq
	ref_shader					s_occq;

	// SMAA
	ref_rt rt_smaa_edgetex;
	ref_rt rt_smaa_blendtex;

	// SSAO
	ref_rt						rt_ssao_temp;
	ref_rt						rt_half_depth;
	ref_shader					s_ssao;
	// HUD contact shadows (self-shadowing of the first-person hands/weapon)
	ref_shader					s_hud_shadow;
	ref_shader					s_ssao_msaa[8];

	// Accum
	ref_shader					s_accum_mask	;
	ref_shader					s_accum_direct	;
	ref_shader					s_accum_direct_volumetric;
	ref_shader					s_accum_direct_volumetric_minmax;
	ref_shader					s_accum_point	;
	ref_shader					s_accum_spot	;
	ref_shader					s_accum_reflected;
	ref_shader					s_accum_volume;

	//	generate min/max
	ref_shader					s_create_minmax_sm;

	//	DX10 Rain
	ref_shader					s_rain;
	
	ref_shader					s_rain_msaa[8]	; // up to 8 shaders for DX10.0 support
	ref_shader              s_accum_direct_volumetric_msaa[8];
	ref_shader					s_accum_mask_msaa[8];
	ref_shader					s_accum_direct_msaa[8];
   ref_shader					s_mark_msaa_edges;
	ref_shader					s_accum_point_msaa[8]	;
	ref_shader					s_accum_spot_msaa[8]	;
	ref_shader					s_accum_reflected_msaa[8];
	ref_shader					s_accum_volume_msaa[8];

	ref_geom						g_accum_point	;
	ref_geom						g_accum_spot	;
	ref_geom						g_accum_omnipart;
	ref_geom						g_accum_volumetric;

	ID3DVertexBuffer*		g_accum_point_vb;
	ID3DIndexBuffer*		g_accum_point_ib;

	ID3DVertexBuffer*		g_accum_omnip_vb;
	ID3DIndexBuffer*		g_accum_omnip_ib;

	ID3DVertexBuffer*		g_accum_spot_vb	;
	ID3DIndexBuffer*		g_accum_spot_ib	;

	ID3DVertexBuffer*		g_accum_volumetric_vb;
	ID3DIndexBuffer*		g_accum_volumetric_ib;

	// Bloom
	ref_geom					g_bloom_build;
	ref_geom					g_bloom_filter;
	ref_shader				s_bloom_dbg_1;
	ref_shader				s_bloom_dbg_2;
	ref_shader				s_bloom;
   ref_shader				s_bloom_msaa;
	float							f_bloom_factor;

	// Luminance
	ref_shader			s_luminance;
	float						f_luminance_adapt;

	// Combine
	ref_geom					g_combine;
	ref_geom					g_combine_VP;		// xy=p,zw=tc
	ref_geom					g_combine_2UV;
	ref_geom					g_combine_cuboid;
	ref_geom					g_aa_blur;
	ref_geom					g_aa_AA;
	ref_shader				s_combine_dbg_0;
	ref_shader				s_combine_dbg_1;
	ref_shader				s_combine_dbg_Accumulator;
	ref_shader				s_combine;
   ref_shader				s_combine_msaa[8];
	ref_shader				s_combine_volumetric;
public:
	ref_shader				s_postprocess;
   ref_shader           s_postprocess_msaa;
	ref_geom					g_postprocess;
	ref_shader				s_menu;
	ref_geom					g_menu;
private:
	float						im_noise_time;
	u32							im_noise_shift_w;
	u32							im_noise_shift_h;
	
	float						param_blur;
	float						param_gray;
	float						param_duality_h;
	float						param_duality_v;
	float						param_noise;
	float						param_noise_scale;
	float						param_noise_fps;
	u32							param_color_base;
	u32							param_color_gray;
	Fvector					param_color_add;

	//	Igor: used for volumetric lights
	bool						m_bHasActiveVolumetric;
public:
								CRenderTarget			();
								~CRenderTarget			();
	void						accum_point_geom_create	();
	void						accum_point_geom_destroy();
	void						accum_omnip_geom_create	();
	void						accum_omnip_geom_destroy();
	void						accum_spot_geom_create	();
	void						accum_spot_geom_destroy	();
	//	Igor: used for volumetric lights
	void						accum_volumetric_geom_create();
	void						accum_volumetric_geom_destroy();

	void						u_stencil_optimize		(eStencilOptimizeMode eSOM = SO_Light);
	void						u_compute_texgen_screen	(Fmatrix&	dest);
	void						u_compute_texgen_jitter	(Fmatrix&	dest);
	void						u_setrt					(const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, ID3DDepthStencilView* zb);
	void						u_setrt					(const ref_rt& _1, const ref_rt& _2, ID3DDepthStencilView* zb);
	void						u_setrt					(u32 W, u32 H, ID3DRenderTargetView* _1, ID3DRenderTargetView* _2, ID3DRenderTargetView* _3, ID3DDepthStencilView* zb);
	void						u_calc_tc_noise			(Fvector2& p0, Fvector2& p1);
	void						u_calc_tc_duality_ss	(Fvector2& r0, Fvector2& r1, Fvector2& l0, Fvector2& l1);
	BOOL						u_need_PP				();
	BOOL						u_DBT_enable			(float zMin, float zMax);
	void						u_DBT_disable			();

	void phase_fxaa();
	void phase_smaa();
	// 3D PiP scope: take the lens capture, warped by the distortion mask when there is one.
	void phase_scope_capture(BOOL distorted);
	// the lens-off prism mode: the HDR half under the glass made to match the lens's picture, for the bloom
	void phase_scope_hdr();
	void						phase_scene_prepare		();
	void						phase_scene_begin		();
	void						phase_scene_end			();
	void						phase_occq				();
	void						phase_ssao				();
	void						phase_hud_shadow		(light* L = nullptr);	// nullptr == the sun: now; a light: queued
	void						phase_hud_shadow_lights	();						// the queued lights, once every light is in
	void						hud_shadow_pass			(light* L);
	xr_vector<light*>			hud_shadow_queue;
	// Laser-designator beams (the game hands them over through IGame_Persistent::GetLaserBeams).
	// Both run inside CRender::render_forward: the density pass before the sorted geometry (it reads
	// the sorted list, which drawing it clears), the beams after the world's transparent geometry.
	void						phase_laser_density		();
	void						phase_laser_beams		();
	void						lens_cube_clear			();
	void						lens_cube_begin			();
	void						lens_cube_combine		(u32 face, const Fvector& R, const Fvector& U, const Fvector& F, float far_);
	// Dust in handheld torches' light cones (IGame_Persistent::GetTorchDust), right after the beams.
	void						phase_torch_dust		();
	// dxRainRender, right after drawing the rain streaks: the same vertices once more into the density buffer
	void						phase_laser_density_rain(ref_geom& geom, u32 vOffset, u32 vCount);
	// dxRainRender, around building the streaks: where to keep a copy of them (NULL: refraction is
	// off, keep nothing), then how many it kept. phase_combine draws them into the distortion mask.
	FVF::LIT*					rain_distort_begin		(u32 max_verts);
	void						rain_distort_end		(u32 count)		{ m_rain_distort_count = count; }
	bool						rain_distort_pending	() const		{ return m_rain_distort_count != 0; }
	void						phase_rain_distort		();
	void						phase_downsamp			();
	void						phase_wallmarks			();
	void						phase_smap_direct		(light* L,	u32 sub_phase);
	void						phase_smap_direct_tsh	(light* L,	u32 sub_phase);
	void						phase_smap_spot_clear	();
	void						phase_smap_spot			(light* L);
	void						phase_smap_spot_tsh		(light* L);
	void						phase_accumulator		();
	void						phase_vol_accumulator	();
	void						shadow_direct			(light* L, u32 dls_phase);

	//	Generates min/max sm
	void						create_minmax_SM();

	void						phase_rain				();
	void						draw_rain				(light &RainSetup);
	
	void						mark_msaa_edges();

	bool						need_to_render_sunshafts();
	bool						use_minmax_sm_this_frame();

	BOOL						enable_scissor			(light* L);		// true if intersects near plane
	void						enable_dbt_bounds		(light* L);

	void						disable_aniso			();

	void						draw_volume				(light* L);
	void						accum_direct_cascade	(u32	sub_phase, Fmatrix& xform, Fmatrix& xform_prev, Fmatrix& xform_prev2, float fBias, const Fvector4& blend, const Fvector4& zband );
	void						accum_direct_volumetric	(u32	sub_phase, const u32 Offset, const Fmatrix &mShadow);
	void						accum_point				(light* L);
	void						accum_spot				(light* L);
	void						accum_reflected			(light* L);
	//	Igor: for volumetric lights
	void						accum_volumetric		(light* L);
	void						phase_bloom				();
	void						phase_luminance			();
	void						phase_combine			();
	void						phase_combine_volumetric();
	void						phase_combine_volumetric_early();	// the lens-off prism mode: before the lens's world copy
	void						phase_pp				();

	virtual void				set_blur				(float	f)		{ param_blur=f;						}
	virtual void				set_gray				(float	f)		{ param_gray=f;						}
	virtual void				set_duality_h			(float	f)		{ param_duality_h=_abs(f);			}
	virtual void				set_duality_v			(float	f)		{ param_duality_v=_abs(f);			}
	virtual void				set_noise				(float	f)		{ param_noise=f;					}
	virtual void				set_noise_scale			(float	f)		{ param_noise_scale=f;				}
	virtual void				set_noise_fps			(float	f)		{ param_noise_fps=_abs(f)+EPS_S;	}
	virtual void				set_color_base			(u32	f)		{ param_color_base=f;				}
	virtual void				set_color_gray			(u32	f)		{ param_color_gray=f;				}
	virtual void				set_color_add			(const Fvector	&f)		{ param_color_add=f;		}

	virtual u32					get_width				()				{ return dwWidth;					}
	virtual u32					get_height				()				{ return dwHeight;					}

	//	Need to reset stencil only when marker overflows.
	//	Don't clear when render for the first time
	void						reset_light_marker( bool bResetStencil = false);
	void						increment_light_marker();

	void						DoAsyncScreenshot		();

#ifdef DEBUG
	IC void						dbg_addline				(Fvector& P0, Fvector& P1, u32 c)					{
		dbg_lines.push_back		(dbg_line_t());
		dbg_lines.back().P0		= P0;
		dbg_lines.back().P1		= P1;
		dbg_lines.back().color	= c;
	}
	IC void						dbg_addplane			(Fplane& P0,  u32 c)								{
		dbg_planes.push_back(P0);
	}
#else
	IC void						dbg_addline				(Fvector& P0, Fvector& P1, u32 c)					{}
	IC void						dbg_addplane			(Fplane& P0,  u32 c)								{}
#endif
};
