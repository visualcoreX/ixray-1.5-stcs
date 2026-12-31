#include "stdafx.h"
#include "../xrRender/resourcemanager.h"
#include "blender_light_occq.h"
#include "blender_light_mask.h"
#include "blender_light_direct.h"
#include "blender_light_point.h"
#include "blender_light_spot.h"
#include "blender_light_reflected.h"
#include "blender_combine.h"
#include "blender_bloom_build.h"
#include "blender_luminance.h"
#include "blender_ssao.h"
#include "blender_hud_shadow.h"
#include "dx10MinMaxSMBlender.h"
#include "../xrRenderDX10/msaa/dx10MSAABlender.h"
#include "../xrRenderDX10/DX10 Rain/dx10RainBlender.h"
#include "../xrRender/blender_fxaa.h"
#include "../xrRender/blender_smaa.h"
#include "../xrRender/blender_scope_distort.h"
#include "../xrRender/dxRenderDeviceRender.h"

void	CRenderTarget::u_setrt			(const ref_rt& _1, const ref_rt& _2, const ref_rt& _3, ID3DDepthStencilView* zb)
{
	VERIFY									(_1||zb);
	if (_1)
	{
		dwWidth									= _1->dwWidth;
		dwHeight								= _1->dwHeight;
	}
	else
	{
		D3D10_DEPTH_STENCIL_VIEW_DESC	desc;
		zb->GetDesc(&desc);

      if( !RImplementation.o.dx10_msaa )
         VERIFY(desc.ViewDimension==D3D10_DSV_DIMENSION_TEXTURE2D);

		ID3D10Resource *pRes;

		zb->GetResource( &pRes);

		ID3D10Texture2D *pTex = (ID3D10Texture2D *)pRes;

		D3D10_TEXTURE2D_DESC	TexDesc;

		pTex->GetDesc(&TexDesc);

		dwWidth = TexDesc.Width;
		dwHeight = TexDesc.Height;
	}

	if (_1) RCache.set_RT(_1->pRT,	0); else RCache.set_RT(NULL,0);
	if (_2) RCache.set_RT(_2->pRT,	1); else RCache.set_RT(NULL,1);
	if (_3) RCache.set_RT(_3->pRT,	2); else RCache.set_RT(NULL,2);
	RCache.set_RT(NULL, 3);
	RCache.set_ZB							(zb);
//	RImplementation.rmNormal				();
}

void	CRenderTarget::u_setrt			(const ref_rt& _1, const ref_rt& _2, ID3DDepthStencilView* zb)
{
	VERIFY									(_1||zb);
	if (_1)
	{
		dwWidth									= _1->dwWidth;
		dwHeight								= _1->dwHeight;
	}
	else
	{
		D3D10_DEPTH_STENCIL_VIEW_DESC	desc;
		zb->GetDesc(&desc);
      if( ! RImplementation.o.dx10_msaa )
		   VERIFY(desc.ViewDimension==D3D10_DSV_DIMENSION_TEXTURE2D);

		ID3D10Resource *pRes;

		zb->GetResource( &pRes);

		ID3D10Texture2D *pTex = (ID3D10Texture2D *)pRes;

		D3D10_TEXTURE2D_DESC	TexDesc;

		pTex->GetDesc(&TexDesc);

		dwWidth = TexDesc.Width;
		dwHeight = TexDesc.Height;
	}

	if (_1) RCache.set_RT(_1->pRT,	0); else RCache.set_RT(NULL,0);
	if (_2) RCache.set_RT(_2->pRT,	1); else RCache.set_RT(NULL,1);
	RCache.set_RT(NULL, 2);
	RCache.set_RT(NULL, 3);
	RCache.set_ZB							(zb);
//	RImplementation.rmNormal				();
}

void	CRenderTarget::u_setrt			(u32 W, u32 H, ID3DRenderTargetView* _1, ID3DRenderTargetView* _2, ID3DRenderTargetView* _3, ID3DDepthStencilView* zb)
{
	//VERIFY									(_1);
	dwWidth									= W;
	dwHeight								= H;
	//VERIFY									(_1);
	RCache.set_RT							(_1,	0);
	RCache.set_RT							(_2,	1);
	RCache.set_RT							(_3,	2);
	RCache.set_RT(NULL, 3);
	RCache.set_ZB							(zb);
//	RImplementation.rmNormal				();
}

void	CRenderTarget::u_stencil_optimize	(eStencilOptimizeMode eSOM)
{
	//	TODO: DX10: remove half pixel offset?
	VERIFY	(RImplementation.o.nvstencil);
	//RCache.set_ColorWriteEnable	(FALSE);
	u32		Offset;
	float	_w					= float(Device.dwWidth);
	float	_h					= float(Device.dwHeight);
	u32		C					= color_rgba	(255,255,255,255);
	float	eps					= 0;
	float	_dw					= 0.5f;
	float	_dh					= 0.5f;
	FVF::TL* pv					= (FVF::TL*) RCache.Vertex.Lock	(4,g_combine->vb_stride,Offset);
	pv->set						(-_dw,		_h-_dh,		eps,	1.f, C, 0, 0);	pv++;
	pv->set						(-_dw,		-_dh,		eps,	1.f, C, 0, 0);	pv++;
	pv->set						(_w-_dw,	_h-_dh,		eps,	1.f, C, 0, 0);	pv++;
	pv->set						(_w-_dw,	-_dh,		eps,	1.f, C, 0, 0);	pv++;
	RCache.Vertex.Unlock		(4,g_combine->vb_stride);
	RCache.set_Element			(s_occq->E[1]	);

	switch(eSOM)
	{
	case SO_Light:
		StateManager.SetStencilRef(dwLightMarkerID);
		break;
	case SO_Combine:
		StateManager.SetStencilRef(0x01);
		break;
	default:
		VERIFY(!"CRenderTarget::u_stencil_optimize. switch no default!");
	}	

	RCache.set_Geometry			(g_combine		);
	RCache.Render				(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
	
}

// 2D texgen (texture adjustment matrix)
void	CRenderTarget::u_compute_texgen_screen	(Fmatrix& m_Texgen)
{
	//float	_w						= float(Device.dwWidth);
	//float	_h						= float(Device.dwHeight);
	//float	o_w						= (.5f / _w);
	//float	o_h						= (.5f / _h);
	Fmatrix			m_TexelAdjust		= 
	{
		0.5f,				0.0f,				0.0f,			0.0f,
		0.0f,				-0.5f,				0.0f,			0.0f,
		0.0f,				0.0f,				1.0f,			0.0f,
		//	Removing half pixel offset
		//0.5f + o_w,			0.5f + o_h,			0.0f,			1.0f
		0.5f,				0.5f ,				0.0f,			1.0f
	};
	m_Texgen.mul	(m_TexelAdjust,RCache.xforms.m_wvp);
}

// 2D texgen for jitter (texture adjustment matrix)
void	CRenderTarget::u_compute_texgen_jitter	(Fmatrix&		m_Texgen_J)
{
	// place into	0..1 space
	Fmatrix			m_TexelAdjust		= 
	{
		0.5f,				0.0f,				0.0f,			0.0f,
		0.0f,				-0.5f,				0.0f,			0.0f,
		0.0f,				0.0f,				1.0f,			0.0f,
		0.5f,				0.5f,				0.0f,			1.0f
	};
	m_Texgen_J.mul	(m_TexelAdjust,RCache.xforms.m_wvp);

	// rescale - tile it
	float	scale_X			= float(Device.dwWidth)	/ float(TEX_jitter);
	float	scale_Y			= float(Device.dwHeight)/ float(TEX_jitter);
	//float	offset			= (.5f / float(TEX_jitter));
	m_TexelAdjust.scale			(scale_X,	scale_Y,1.f	);
	//m_TexelAdjust.translate_over(offset,	offset,	0	);
	m_Texgen_J.mulA_44			(m_TexelAdjust);
}

u8		fpack			(float v)				{
	s32	_v	= iFloor	(((v+1)*.5f)*255.f + .5f);
	clamp	(_v,0,255);
	return	u8(_v);
}
u8		fpackZ			(float v)				{
	s32	_v	= iFloor	(_abs(v)*255.f + .5f);
	clamp	(_v,0,255);
	return	u8(_v);
}
Fvector	vunpack			(s32 x, s32 y, s32 z)	{
	Fvector	pck;
	pck.x	= (float(x)/255.f - .5f)*2.f;
	pck.y	= (float(y)/255.f - .5f)*2.f;
	pck.z	= -float(z)/255.f;
	return	pck;
}
Fvector	vunpack			(Ivector src)			{
	return	vunpack	(src.x,src.y,src.z);
}
Ivector	vpack			(Fvector src)
{
	Fvector			_v;
	int	bx			= fpack	(src.x);
	int by			= fpack	(src.y);
	int bz			= fpackZ(src.z);
	// dumb test
	float	e_best	= flt_max;
	int		r=bx,g=by,b=bz;
#ifdef DEBUG
	int		d=0;
#else
	int		d=3;
#endif
	for (int x=_max(bx-d,0); x<=_min(bx+d,255); x++)
	for (int y=_max(by-d,0); y<=_min(by+d,255); y++)
	for (int z=_max(bz-d,0); z<=_min(bz+d,255); z++)
	{
		_v				= vunpack(x,y,z);
		float	m		= _v.magnitude();
		float	me		= _abs(m-1.f);
		if	(me>0.03f)	continue;
		_v.div	(m);
		float	e		= _abs(src.dotproduct(_v)-1.f);
		if (e<e_best)	{
			e_best		= e;
			r=x,g=y,b=z;
		}
	}
	Ivector		ipck;
	ipck.set	(r,g,b);
	return		ipck;
}

void	generate_jitter	(DWORD*	dest, u32 elem_count)
{
	const	int		cmax		= 8;
	svector<Ivector2,cmax>		samples;
	while (samples.size()<elem_count*2)
	{
		Ivector2	test;
		test.set	(::Random.randI(0,256),::Random.randI(0,256));
		BOOL		valid = TRUE;
		for (u32 t=0; t<samples.size(); t++)
		{
			int		dist	= _abs(test.x-samples[t].x)+_abs(test.y-samples[t].y);
			if (dist<32)	{
				valid		= FALSE;
				break;
			}
		}
		if (valid)	samples.push_back	(test);
	}
	for	(u32 it=0; it<elem_count; it++, dest++)
		*dest	= color_rgba(samples[2*it].x,samples[2*it].y,samples[2*it+1].y,samples[2*it+1].x);
}

CRenderTarget::CRenderTarget		()
{
   u32 SampleCount = 1;

   if( RImplementation.o.dx10_msaa )
      SampleCount    = RImplementation.o.dx10_msaa_samples;

#ifdef DEBUG
	Msg			("MSAA samples = %d", SampleCount );
   if( RImplementation.o.dx10_msaa_opt )
	   Msg		("dx10_MSAA_opt = on" );
   if( RImplementation.o.dx10_gbuffer_opt )
	   Msg		("dx10_gbuffer_opt = on" );
#endif // DEBUG
	param_blur			= 0.f;
	param_gray			= 0.f;
	param_noise			= 0.f;
	param_duality_h		= 0.f;
	param_duality_v		= 0.f;
	param_noise_fps		= 25.f;
	param_noise_scale	= 1.f;

	im_noise_time		= 1/100;
	im_noise_shift_w	= 0;
	im_noise_shift_h	= 0;

	param_color_base	= color_rgba(127,127,127,	0);
	param_color_gray	= color_rgba(85,85,85,		0);
	//param_color_add		= color_rgba(0,0,0,			0);
	param_color_add.set( 0.0f, 0.0f, 0.0f );

	dwAccumulatorClearMark			= 0;
	dxRenderDeviceRender::Instance().Resources->Evict			();

	// Blenders
	b_occq					= xr_new<CBlender_light_occq>			();
	b_accum_mask			= xr_new<CBlender_accum_direct_mask>	();
	b_accum_direct			= xr_new<CBlender_accum_direct>			();
	b_accum_point			= xr_new<CBlender_accum_point>			();
	b_accum_spot			= xr_new<CBlender_accum_spot>			();
	b_accum_reflected		= xr_new<CBlender_accum_reflected>		();
	b_bloom					= xr_new<CBlender_bloom_build>			();
	if( RImplementation.o.dx10_msaa )
	{
		b_bloom_msaa			= xr_new<CBlender_bloom_build_msaa>		();
		b_postprocess_msaa	= xr_new<CBlender_postprocess_msaa>	();
	}
	b_luminance				= xr_new<CBlender_luminance>			();
	b_combine				= xr_new<CBlender_combine>				();
	b_ssao					= xr_new<CBlender_SSAO_noMSAA>			();
	b_hud_shadow			= xr_new<CBlender_HUD_Shadow>			();

	const u32 s_dwWidth = Device.dwWidth, s_dwHeight = Device.dwHeight;

	if( RImplementation.o.dx10_msaa )
	{
		int bound = RImplementation.o.dx10_msaa_samples;

		if( RImplementation.o.dx10_msaa_opt )
			bound = 1;

		for( int i = 0; i < bound; ++i )
		{
			static LPCSTR SampleDefs[] = { "0","1","2","3","4","5","6","7" };
			b_combine_msaa[i]							= xr_new<CBlender_combine_msaa>					();
			b_accum_mask_msaa[i]						= xr_new<CBlender_accum_direct_mask_msaa>		();
			b_accum_direct_msaa[i]					= xr_new<CBlender_accum_direct_msaa>			();
			b_accum_direct_volumetric_msaa[i]			= xr_new<CBlender_accum_direct_volumetric_msaa>	();
			//b_accum_direct_volumetric_sun_msaa[i]	= xr_new<CBlender_accum_direct_volumetric_sun_msaa>			();
			b_accum_spot_msaa[i]		 				= xr_new<CBlender_accum_spot_msaa>			();
			b_accum_volumetric_msaa[i]				= xr_new<CBlender_accum_volumetric_msaa>	();
			b_accum_point_msaa[i]						= xr_new<CBlender_accum_point_msaa>			();
			b_accum_reflected_msaa[i]					= xr_new<CBlender_accum_reflected_msaa>		();
			b_ssao_msaa[i]							= xr_new<CBlender_SSAO_MSAA>				();
			static_cast<CBlender_accum_direct_mask_msaa*>( b_accum_mask_msaa[i] )->SetDefine( "ISAMPLE", SampleDefs[i]);
			static_cast<CBlender_accum_direct_volumetric_msaa*>(b_accum_direct_volumetric_msaa[i])->SetDefine( "ISAMPLE", SampleDefs[i]);
			//static_cast<CBlender_accum_direct_volumetric_sun_msaa*>(b_accum_direct_volumetric_sun_msaa[i])->SetDefine( "ISAMPLE", SampleDefs[i]);
			static_cast<CBlender_accum_direct_msaa*>(b_accum_direct_msaa[i])->SetDefine( "ISAMPLE", SampleDefs[i]);
			static_cast<CBlender_accum_volumetric_msaa*>(b_accum_volumetric_msaa[i])->SetDefine( "ISAMPLE", SampleDefs[i]);
			static_cast<CBlender_accum_spot_msaa*>(b_accum_spot_msaa[i])->SetDefine( "ISAMPLE", SampleDefs[i]);
			static_cast<CBlender_accum_point_msaa*>(b_accum_point_msaa[i])->SetDefine( "ISAMPLE", SampleDefs[i]);
			static_cast<CBlender_accum_reflected_msaa*>(b_accum_reflected_msaa[i])->SetDefine( "ISAMPLE", SampleDefs[i]);
			static_cast<CBlender_combine_msaa*>(b_combine_msaa[i])->SetDefine( "ISAMPLE", SampleDefs[i]);
			static_cast<CBlender_SSAO_MSAA*>(b_ssao_msaa[i])->SetDefine("ISAMPLE", SampleDefs[i]);
		}
	}

	//	NORMAL
	{
		rt_Position.create(r2_RT_P, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);
		if (dxRenderDeviceRender::Instance().Resources->m_textures_description.HasGGXColor())
		{
			// Keep luminance in albedo.a. Fall back to the albedo format on
			// devices without two-channel MSAA render targets.
			UINT support = 0, levels = 0;
			UINT required = D3D10_FORMAT_SUPPORT_RENDER_TARGET | D3D10_FORMAT_SUPPORT_SHADER_LOAD;
			if (SampleCount > 1)
				required |= D3D10_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET | D3D10_FORMAT_SUPPORT_MULTISAMPLE_LOAD;
			const bool rg = SUCCEEDED(HW.pDevice->CheckFormatSupport(DXGI_FORMAT_R8G8_UNORM, &support))
				&& (support & required) == required
				&& SUCCEEDED(HW.pDevice->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8_UNORM, SampleCount, &levels)) && levels;
			rt_GGXChroma.create("$user$ggx_chroma", s_dwWidth, s_dwHeight, rg ? D3DFMT_A8L8 : D3DFMT_A8R8G8B8, SampleCount);
			Msg("* GGX: chroma %s, %ux%u, %u samples", rg ? "RG8" : "RGBA8", s_dwWidth, s_dwHeight, SampleCount);
		}

		if (RImplementation.o.dx10_msaa)
			rt_MSAADepth.create(r2_RT_MSAAdepth, s_dwWidth, s_dwHeight, D3DFMT_D24S8, SampleCount);

		if (!RImplementation.o.dx10_gbuffer_opt)
			rt_Normal.create(r2_RT_N, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);

		// select albedo & accum
		if (RImplementation.o.mrtmixdepth)
		{
			// NV50
			rt_Color.create(r2_RT_albedo, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, SampleCount);
			rt_Accumulator.create(r2_RT_accum, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);
		}
		else
		{
			// can't - mix-depth
			if (RImplementation.o.fp16_blend) {
				// NV40
				if (!RImplementation.o.dx10_gbuffer_opt)
				{
					rt_Color.create(r2_RT_albedo, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);	// expand to full
					rt_Accumulator.create(r2_RT_accum, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);
				}
				else
				{
					rt_Color.create(r2_RT_albedo, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, SampleCount);	// expand to full
					rt_Accumulator.create(r2_RT_accum, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);
				}
			}
			else {
				// R4xx, no-fp-blend,-> albedo_wo
				VERIFY(RImplementation.o.albedo_wo);
				rt_Color.create(r2_RT_albedo, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, SampleCount);	// normal
				rt_Accumulator.create(r2_RT_accum, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);
				rt_Accumulator_temp.create(r2_RT_accum_temp, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);
			}
		}

		// generic(LDR) RTs
		rt_Generic_0.create(r2_RT_generic0, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, SampleCount);
		// 3D PDA screen content -- 1 sample: the shader samples it (see RenderPdaUIToRT)
		rt_ui.create(r2_RT_ui, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
		// 3D PiP scope lens + last-normal-frame keep -- 1 sample (sampled by the lens shader)
		rt_scope.create(r2_RT_scope, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
		rt_scope_save.create("$user$scope_save", s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
		rt_scope_ui.create(r2_RT_scope_ui, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
		rt_scope_hud.create("$user$scopehud", s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
		// laser beams: smoke coverage + depth, half-res (it only has to follow puffs of smoke)
		rt_laser_dens.create(r2_RT_laser_dens, _max(s_dwWidth / 2, 1u), _max(s_dwHeight / 2, 1u), D3DFMT_A16B16G16R16F, 1);
		m_laser_dens_valid = false;
		m_rain_distort_count = 0;
		rt_Generic_1.create(r2_RT_generic1, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, SampleCount);
		if (RImplementation.o.dx10_msaa)
		{
			rt_Generic_0_r.create(r2_RT_generic0_r, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
			rt_Generic_1_r.create(r2_RT_generic1_r, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
			rt_Generic.create(r2_RT_generic, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
		}
		// the format of the target the combine finishes the frame in (phase_combine: rt_Generic under MSAA, rt_Color
		// otherwise -- FP16 on some paths), so CaptureScopeLateLayer is one plain copy
		rt_scope_late.create("$user$scopelate", s_dwWidth, s_dwHeight,
			RImplementation.o.dx10_msaa ? D3DFMT_A8R8G8B8 : rt_Color->fmt, 1);
		rt_scope_late_cut.create("$user$scopelatec", s_dwWidth, s_dwHeight,
			RImplementation.o.dx10_msaa ? D3DFMT_A8R8G8B8 : rt_Color->fmt, 1);
		rt_scope_distort.create("$user$scopedistort", s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);
		rt_scope_hdr.create("$user$scopehdr", s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);	// rt_Generic_1's format
		// the cubemap the hud's glass mirrors (lens_cube.h LENS_CUBE_N)
		{
			const u32 N = 128;
			rt_cube_P.create("$user$cube_p", N, N, D3DFMT_A16B16G16R16F, 1);
			rt_cube_N.create("$user$cube_n", N, N, D3DFMT_A16B16G16R16F, 1);
			rt_cube_C.create("$user$cube_c", N, N, D3DFMT_A8R8G8B8, 1);
			rt_cube_Z.create("$user$cube_z", N, N, D3DFMT_D24S8, 1);
			// with mips down to 4x4 a face (lens_cube.h LENS_CUBE_MIPS): the glass blurs it by reading a smaller one,
			// and a real cube is filtered across its faces' edges by the hardware, so they show no seam at any level
			D3D10_TEXTURE2D_DESC desc;
			ZeroMemory(&desc, sizeof(desc));
			desc.Width = N;
			desc.Height = N;
			desc.MipLevels = 6;
			desc.ArraySize = 6;
			desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			desc.SampleDesc.Count = 1;
			desc.Usage = D3D10_USAGE_DEFAULT;
			desc.BindFlags = D3D10_BIND_RENDER_TARGET | D3D10_BIND_SHADER_RESOURCE;
			desc.MiscFlags = D3D10_RESOURCE_MISC_TEXTURECUBE | D3D10_RESOURCE_MISC_GENERATE_MIPS;
			R_CHK(HW.pDevice->CreateTexture2D(&desc, NULL, &t_lens_cube_surf));
			for (u32 face = 0; face < 6; ++face)
			{
				D3D10_RENDER_TARGET_VIEW_DESC view;
				ZeroMemory(&view, sizeof(view));
				view.Format = desc.Format;
				view.ViewDimension = D3D10_RTV_DIMENSION_TEXTURE2DARRAY;
				view.Texture2DArray.FirstArraySlice = face;
				view.Texture2DArray.ArraySize = 1;
				R_CHK(HW.pDevice->CreateRenderTargetView(t_lens_cube_surf, &view, &rt_lens_cube[face]));
			}
			t_lens_cube = dxRenderDeviceRender::Instance().Resources->_CreateTexture("$user$lens_cube");
			t_lens_cube->surface_set(t_lens_cube_surf);
			m_lens_cube_clear = false;
			m_lens_cube_face = 0;
			lens_cube_clear();
		}

		rt_Back_Buffer.create(r2_RT_backbuffer_final, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8, 1);

		//	Igor: for volumetric lights
		//rt_Generic_2.create			(r2_RT_generic2,w,h,D3DFMT_A8R8G8B8		);
		//	temp: for higher quality blends
		if (RImplementation.o.advancedpp)
			rt_Generic_2.create(r2_RT_generic2, s_dwWidth, s_dwHeight, D3DFMT_A16B16G16R16F, SampleCount);
	}

	// FXAA
	{
		// HUD contact shadows -- unconditional, the pass is a no-op while ps_r2_hud_shadow is 0
		s_hud_shadow.create		(b_hud_shadow, "r2\\hud_shadow");

		b_fxaa = xr_new<CBlender_FXAA>();
		s_fxaa.create(b_fxaa);
	}

	// 3D PiP scope: the pass that puts anomaly heat haze into the lens capture
	{
		b_scope_distort = xr_new<CBlender_ScopeDistort>();
		s_scope_distort.create(b_scope_distort);
	}

	// SMAA
	{
		b_smaa = xr_new<CBlender_SMAA>();
		s_smaa.create(b_smaa);

		rt_smaa_edgetex.create(r2_RT_smaa_edgetex, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8);
		rt_smaa_blendtex.create(r2_RT_smaa_blendtex, s_dwWidth, s_dwHeight, D3DFMT_A8R8G8B8);
	}

	// OCCLUSION
	s_occq.create					(b_occq,		"r2\\occq");

	// DIRECT (spot)
	D3DFORMAT						depth_format	= (D3DFORMAT)RImplementation.o.HW_smap_FORMAT;

	if (RImplementation.o.HW_smap)
	{
		D3DFORMAT	nullrt				= D3DFMT_R5G6B5;
		if (RImplementation.o.nullrt)	nullrt	= (D3DFORMAT)MAKEFOURCC('N','U','L','L');

		u32	size					=RImplementation.o.smapsize	;
		rt_smap_depth.create		(r2_RT_smap_depth,			size,size,depth_format	);

		if (RImplementation.o.dx10_minmax_sm)
		{
			rt_smap_depth_minmax.create( r2_RT_smap_depth_minmax,	size/4,size/4, D3DFMT_R32F	);
			CBlender_createminmax TempBlender;
			s_create_minmax_sm.create( &TempBlender, "null" );
		}

      //rt_smap_surf.create			(r2_RT_smap_surf,			size,size,nullrt		);
		//rt_smap_ZB					= NULL;
		s_accum_mask.create			(b_accum_mask,				"r3\\accum_mask");
		s_accum_direct.create		(b_accum_direct,			"r3\\accum_direct");

		if( RImplementation.o.dx10_msaa )
		{
			int bound = RImplementation.o.dx10_msaa_samples;

			if( RImplementation.o.dx10_msaa_opt )
				bound = 1;

			for( int i = 0; i < bound; ++i )
			{
				s_accum_direct_msaa[i].create		(b_accum_direct_msaa[i],			"r3\\accum_direct");
				s_accum_mask_msaa[i].create		(b_accum_mask_msaa[i],			"r3\\accum_direct");
			}
		}
		if (RImplementation.o.advancedpp)
		{
			s_accum_direct_volumetric.create("accum_volumetric_sun_nomsaa");

			if (RImplementation.o.dx10_minmax_sm)
				s_accum_direct_volumetric_minmax.create("accum_volumetric_sun_nomsaa_minmax");

			if( RImplementation.o.dx10_msaa )
			{
				static LPCSTR snames[] = { "accum_volumetric_sun_msaa0",
					"accum_volumetric_sun_msaa1",
					"accum_volumetric_sun_msaa2",
					"accum_volumetric_sun_msaa3",
					"accum_volumetric_sun_msaa4",
					"accum_volumetric_sun_msaa5",
					"accum_volumetric_sun_msaa6",
					"accum_volumetric_sun_msaa7" };
				int bound = RImplementation.o.dx10_msaa_samples;

				if( RImplementation.o.dx10_msaa_opt )
					bound = 1;

				for( int i = 0; i < bound; ++i )
				{
					//s_accum_direct_volumetric_msaa[i].create		(b_accum_direct_volumetric_sun_msaa[i],			"r3\\accum_direct");
					s_accum_direct_volumetric_msaa[i].create		(snames[i]);
				}
			}
		}
	}
	else
	{
		//	TODO: DX10: Check if we need old-style SMap
		VERIFY(!"Use HW SMAPs only!");
		//u32	size					=RImplementation.o.smapsize	;
		//rt_smap_surf.create			(r2_RT_smap_surf,			size,size,D3DFMT_R32F);
		//rt_smap_depth				= NULL;
		//R_CHK						(HW.pDevice->CreateDepthStencilSurface	(size,size,D3DFMT_D24X8,D3DMULTISAMPLE_NONE,0,TRUE,&rt_smap_ZB,NULL));
		//s_accum_mask.create			(b_accum_mask,				"r2\\accum_mask");
		//s_accum_direct.create		(b_accum_direct,			"r2\\accum_direct");
		//if (RImplementation.o.advancedpp)
		//	s_accum_direct_volumetric.create("accum_volumetric_sun");
	}

	//	RAIN
	//	TODO: DX10: Create resources only when DX10 rain is enabled.
	//	Or make DX10 rain switch dynamic?
	{
		CBlender_rain	TempBlender;
		s_rain.create( &TempBlender, "null");

      if( RImplementation.o.dx10_msaa )
      {
         static LPCSTR SampleDefs[] = { "0","1","2","3","4","5","6","7" };
	      CBlender_rain_msaa	TempBlender_[8];

         int bound = RImplementation.o.dx10_msaa_samples;

         if( RImplementation.o.dx10_msaa_opt )
            bound = 1;

	      for( int i = 0; i < bound; ++i )
         {
				TempBlender_[i].SetDefine( "ISAMPLE", SampleDefs[i] );
				s_rain_msaa[i].create( &TempBlender_[i], "null");
				s_accum_spot_msaa[i].create			(b_accum_spot_msaa[i],				"r2\\accum_spot_s",	"lights\\lights_spot01");
				s_accum_point_msaa[i].create		(b_accum_point_msaa[i],			"r2\\accum_point_s");
				//s_accum_volume_msaa[i].create(b_accum_direct_volumetric_msaa[i], "lights\\lights_spot01");
				s_accum_volume_msaa[i].create(b_accum_volumetric_msaa[i], "lights\\lights_spot01");
            s_combine_msaa[i].create					(b_combine_msaa[i],					"r2\\combine");
         }
      }
	}

   if( RImplementation.o.dx10_msaa )
   {
      CBlender_msaa TempBlender;

      s_mark_msaa_edges.create( &TempBlender, "null" );
   }

	// POINT
	{
		s_accum_point.create		(b_accum_point,				"r2\\accum_point_s");
		accum_point_geom_create		();
		g_accum_point.create		(D3DFVF_XYZ,				g_accum_point_vb, g_accum_point_ib);
		accum_omnip_geom_create		();
		g_accum_omnipart.create		(D3DFVF_XYZ,				g_accum_omnip_vb, g_accum_omnip_ib);
	}

	// SPOT
	{
		s_accum_spot.create			(b_accum_spot,				"r2\\accum_spot_s",	"lights\\lights_spot01");
		accum_spot_geom_create		();
		g_accum_spot.create			(D3DFVF_XYZ,				g_accum_spot_vb, g_accum_spot_ib);
	}

	{
		s_accum_volume.create("accum_volumetric", "lights\\lights_spot01");
		accum_volumetric_geom_create();
		g_accum_volumetric.create( D3DFVF_XYZ, g_accum_volumetric_vb, g_accum_volumetric_ib);
	}
			

	// REFLECTED
	{
		s_accum_reflected.create	(b_accum_reflected,			"r2\\accum_refl");
      if( RImplementation.o.dx10_msaa )
      {
         int bound = RImplementation.o.dx10_msaa_samples;

         if( RImplementation.o.dx10_msaa_opt )
            bound = 1;

	      for( int i = 0; i < bound; ++i )
			{
			   s_accum_reflected_msaa[i].create( b_accum_reflected_msaa[i], "null");
			}
      }
	}	

	// BLOOM
	{
		D3DFORMAT	fmt				= D3DFMT_A8R8G8B8;			//;		// D3DFMT_X8R8G8B8
		u32	w=BLOOM_size_X, h=BLOOM_size_Y;
		u32 fvf_build				= D3DFVF_XYZRHW|D3DFVF_TEX4|D3DFVF_TEXCOORDSIZE2(0)|D3DFVF_TEXCOORDSIZE2(1)|D3DFVF_TEXCOORDSIZE2(2)|D3DFVF_TEXCOORDSIZE2(3);
		u32 fvf_filter				= (u32)D3DFVF_XYZRHW|D3DFVF_TEX8|D3DFVF_TEXCOORDSIZE4(0)|D3DFVF_TEXCOORDSIZE4(1)|D3DFVF_TEXCOORDSIZE4(2)|D3DFVF_TEXCOORDSIZE4(3)|D3DFVF_TEXCOORDSIZE4(4)|D3DFVF_TEXCOORDSIZE4(5)|D3DFVF_TEXCOORDSIZE4(6)|D3DFVF_TEXCOORDSIZE4(7);
		rt_Bloom_1.create			(r2_RT_bloom1,	w,h,		fmt);
		rt_Bloom_2.create			(r2_RT_bloom2,	w,h,		fmt);
		g_bloom_build.create		(fvf_build,		RCache.Vertex.Buffer(), RCache.QuadIB);
		g_bloom_filter.create		(fvf_filter,	RCache.Vertex.Buffer(), RCache.QuadIB);
		s_bloom_dbg_1.create		("effects\\screen_set",		r2_RT_bloom1);
		s_bloom_dbg_2.create		("effects\\screen_set",		r2_RT_bloom2);
		s_bloom.create				(b_bloom,					"r2\\bloom");
      if( RImplementation.o.dx10_msaa )
      {
         s_bloom_msaa.create		 (b_bloom_msaa,					"r2\\bloom");
         s_postprocess_msaa.create(b_postprocess_msaa,			"r2\\post");
      }
		f_bloom_factor				= 0.5f;
	}

	// TONEMAP
	{
		rt_LUM_64.create			(r2_RT_luminance_t64,	64, 64,	D3DFMT_A16B16G16R16F	);
		rt_LUM_8.create				(r2_RT_luminance_t8,	8,	8,	D3DFMT_A16B16G16R16F	);
		s_luminance.create			(b_luminance,				"r2\\luminance");
		f_luminance_adapt			= 0.5f;

		t_LUM_src.create			(r2_RT_luminance_src);
		t_LUM_dest.create			(r2_RT_luminance_cur);

		// create pool
		for (u32 it=0; it<HW.Caps.iGPUNum*2; it++)	{
			string256					name;
			sprintf						(name,"%s_%d",	r2_RT_luminance_pool,it	);
			rt_LUM_pool[it].create		(name,	1,	1,	D3DFMT_R32F				);
			//u_setrt						(rt_LUM_pool[it],	0,	0,	0			);
			//CHK_DX						(HW.pDevice->Clear( 0L, NULL, D3DCLEAR_TARGET,	0x7f7f7f7f,	1.0f, 0L));
			FLOAT ColorRGBA[4] = { 127.0f/255.0f, 127.0f/255.0f, 127.0f/255.0f, 127.0f/255.0f};
			HW.pDevice->ClearRenderTargetView(rt_LUM_pool[it]->pRT, ColorRGBA);
		}
		u_setrt						( Device.dwWidth,Device.dwHeight,HW.pBaseRT,NULL,NULL,HW.pBaseZB);
	}

	// HBAO
	if (RImplementation.o.ssao_opt_data)
	{
		u32		w = 0;
		u32		h = 0;
		if (RImplementation.o.ssao_half_data)
		{
			w = Device.dwWidth / 2;
			h = Device.dwHeight / 2;
		}
		else
		{
			w = Device.dwWidth;
			h = Device.dwHeight;
		}

		D3DFORMAT	fmt = HW.Caps.id_vendor==0x10DE?D3DFMT_R32F:D3DFMT_R16F;
		rt_half_depth.create		(r2_RT_half_depth, w, h, fmt);

		s_ssao.create				(b_ssao, "r2\\ssao");
	}

	if (RImplementation.o.ssao_blur_on)
	{
		u32		w = Device.dwWidth, h = Device.dwHeight;
		rt_ssao_temp.create			(r2_RT_ssao_temp, w, h, D3DFMT_G16R16F, SampleCount);
		s_ssao.create				(b_ssao, "r2\\ssao");

		if( RImplementation.o.dx10_msaa )
		{
			int bound = RImplementation.o.dx10_msaa_opt ? 1 : RImplementation.o.dx10_msaa_samples;

			for( int i = 0; i < bound; ++i )
			{
				s_ssao_msaa[i].create( b_ssao_msaa[i], "null");
			}
		}
	}

	// COMBINE
	{
		static D3DVERTEXELEMENT9 dwDecl[] =
		{
			{ 0, 0,  D3DDECLTYPE_FLOAT4,	D3DDECLMETHOD_DEFAULT, 	D3DDECLUSAGE_POSITION,	0 },	// pos+uv
			D3DDECL_END()
		};
		s_combine.create					(b_combine,					"r2\\combine");
		s_combine_volumetric.create			("combine_volumetric");
		s_combine_dbg_0.create				("effects\\screen_set",		r2_RT_smap_surf		);	
		s_combine_dbg_1.create				("effects\\screen_set",		r2_RT_luminance_t8	);
		s_combine_dbg_Accumulator.create	("effects\\screen_set",		r2_RT_accum			);
		g_combine_VP.create					(dwDecl,		RCache.Vertex.Buffer(), RCache.QuadIB);
		g_combine.create					(FVF::F_TL,		RCache.Vertex.Buffer(), RCache.QuadIB);
		g_laser_beam.create					(FVF::F_V,		RCache.Vertex.Buffer(), RCache.QuadIB);
		g_combine_2UV.create				(FVF::F_TL2uv,	RCache.Vertex.Buffer(), RCache.QuadIB);
		g_combine_cuboid.create				(dwDecl,	RCache.Vertex.Buffer(), RCache.Index.Buffer());

		u32 fvf_aa_blur				= D3DFVF_XYZRHW|D3DFVF_TEX4|D3DFVF_TEXCOORDSIZE2(0)|D3DFVF_TEXCOORDSIZE2(1)|D3DFVF_TEXCOORDSIZE2(2)|D3DFVF_TEXCOORDSIZE2(3);
		g_aa_blur.create			(fvf_aa_blur,	RCache.Vertex.Buffer(), RCache.QuadIB);

		u32 fvf_aa_AA				= D3DFVF_XYZRHW|D3DFVF_TEX7|D3DFVF_TEXCOORDSIZE2(0)|D3DFVF_TEXCOORDSIZE2(1)|D3DFVF_TEXCOORDSIZE2(2)|D3DFVF_TEXCOORDSIZE2(3)|D3DFVF_TEXCOORDSIZE2(4)|D3DFVF_TEXCOORDSIZE4(5)|D3DFVF_TEXCOORDSIZE4(6);
		g_aa_AA.create				(fvf_aa_AA,		RCache.Vertex.Buffer(), RCache.QuadIB);

		t_envmap_0.create			(r2_T_envs0);
		t_envmap_1.create			(r2_T_envs1);
	}

	// Build textures
	{
		// Testure for async sreenshots
		{
			D3D10_TEXTURE2D_DESC	desc;
			desc.Width = Device.dwWidth;
			desc.Height = Device.dwHeight;
			desc.MipLevels = 1;
			desc.ArraySize = 1;
			desc.SampleDesc.Count = 1;
			desc.SampleDesc.Quality = 0;
			desc.Format = DXGI_FORMAT_R8G8B8A8_SNORM;
			desc.Usage = D3D10_USAGE_STAGING;
			desc.BindFlags = 0;
			desc.CPUAccessFlags = D3D10_CPU_ACCESS_READ;
			desc.MiscFlags = 0;

			R_CHK( HW.pDevice->CreateTexture2D(&desc, 0, &t_ss_async) );
		}
		// ...and for the adapted luminance the game reads (phase_luminance_readback)
		{
			D3D10_TEXTURE2D_DESC	desc;
			desc.Width = 1;
			desc.Height = 1;
			desc.MipLevels = 1;
			desc.ArraySize = 1;
			desc.SampleDesc.Count = 1;
			desc.SampleDesc.Quality = 0;
			desc.Format = DXGI_FORMAT_R32_FLOAT;
			desc.Usage = D3D10_USAGE_STAGING;
			desc.BindFlags = 0;
			desc.CPUAccessFlags = D3D10_CPU_ACCESS_READ;
			desc.MiscFlags = 0;

			R_CHK( HW.pDevice->CreateTexture2D(&desc, 0, &t_lum_read) );
			lum_read_pending	= false;
			lum_read_time		= 0;
			lum_read_middlegray.set	(1.f, 0.f, 1.f);
			lum_middlegray.set		(1.f, 0.f, 1.f);
		}
		// Build material(s)
		{
			//	Create immutable texture. 
			//	So we need to init data _before_ the creation.
			// Surface
			//R_CHK						(D3DXCreateVolumeTexture(HW.pDevice,TEX_material_LdotN,TEX_material_LdotH,4,1,0,D3DFMT_A8L8,D3DPOOL_MANAGED,&t_material_surf));
			//t_material					= dxRenderDeviceRender::Instance().Resources->_CreateTexture(r2_material);
			//t_material->surface_set		(t_material_surf);
			//	Use DXGI_FORMAT_R8G8_UNORM

			u16	tempData[TEX_material_LdotN*TEX_material_LdotH*TEX_material_Count];

			D3D10_TEXTURE3D_DESC	desc;
			desc.Width = TEX_material_LdotN;
			desc.Height = TEX_material_LdotH;
			desc.Depth	= TEX_material_Count;
			desc.MipLevels = 1;
			desc.Format = DXGI_FORMAT_R8G8_UNORM;
			desc.Usage = D3D10_USAGE_IMMUTABLE;
			desc.BindFlags = D3D10_BIND_SHADER_RESOURCE;
			desc.CPUAccessFlags = 0;
			desc.MiscFlags = 0;

			D3D10_SUBRESOURCE_DATA	subData;

			subData.pSysMem = tempData;
			subData.SysMemPitch = desc.Width*2;
			subData.SysMemSlicePitch = desc.Height*subData.SysMemPitch;

			// Fill it (addr: x=dot(L,N),y=dot(L,H))
			//D3DLOCKED_BOX				R;
			//R_CHK						(t_material_surf->LockBox	(0,&R,0,0));
			for (u32 slice=0; slice<TEX_material_Count; slice++)
			{
				for (u32 y=0; y<TEX_material_LdotH; y++)
				{
					for (u32 x=0; x<TEX_material_LdotN; x++)
					{
						u16*	p	=	(u16*)		
							(LPBYTE (subData.pSysMem) 
							+ slice*subData.SysMemSlicePitch 
							+ y*subData.SysMemPitch + x*2);
						float	ld	=	float(x)	/ float	(TEX_material_LdotN-1);
						float	ls	=	float(y)	/ float	(TEX_material_LdotH-1) + EPS_S;
						ls			*=	powf(ld,1/32.f);
						float	fd,fs;

						switch	(slice)
						{
						case 0:	{ // looks like OrenNayar
							fd	= powf(ld,0.75f);		// 0.75
							fs	= powf(ls,16.f)*.5f;
								}	break;
						case 1:	{// looks like Blinn
							fd	= powf(ld,0.90f);		// 0.90
							fs	= powf(ls,24.f);
								}	break;
						case 2:	{ // looks like Phong
							fd	= ld;					// 1.0
							fs	= powf(ls*1.01f,128.f	);
								}	break;
						case 3:	{ // looks like Metal
							float	s0	=	_abs	(1-_abs	(0.05f*_sin(33.f*ld)+ld-ls));
							float	s1	=	_abs	(1-_abs	(0.05f*_cos(33.f*ld*ls)+ld-ls));
							float	s2	=	_abs	(1-_abs	(ld-ls));
							fd		=	ld;				// 1.0
							fs		=	powf	(_max(_max(s0,s1),s2), 24.f);
							fs		*=	powf	(ld,1/7.f);
								}	break;
						default:
							fd	= fs = 0;
						}
						s32		_d	=	clampr	(iFloor	(fd*255.5f),	0,255);
						s32		_s	=	clampr	(iFloor	(fs*255.5f),	0,255);
						if ((y==(TEX_material_LdotH-1)) && (x==(TEX_material_LdotN-1)))	{ _d = 255; _s=255;	}
						*p			=	u16		(_s*256 + _d);
					}
				}
			}
			//R_CHK		(t_material_surf->UnlockBox	(0));

			R_CHK(HW.pDevice->CreateTexture3D(&desc, &subData, &t_material_surf));
			t_material					= dxRenderDeviceRender::Instance().Resources->_CreateTexture(r2_material);
			t_material->surface_set		(t_material_surf);
			//R_CHK						(D3DXCreateVolumeTexture(HW.pDevice,TEX_material_LdotN,TEX_material_LdotH,4,1,0,D3DFMT_A8L8,D3DPOOL_MANAGED,&t_material_surf));
			//t_material					= dxRenderDeviceRender::Instance().Resources->_CreateTexture(r2_material);
			//t_material->surface_set		(t_material_surf);

			// #ifdef DEBUG
			// R_CHK	(D3DXSaveTextureToFile	("x:\\r2_material.dds",D3DXIFF_DDS,t_material_surf,0));
			// #endif
		}

		// Build noise table
		if (1)
		{
			// Surfaces
			//D3DLOCKED_RECT				R[TEX_jitter_count];

			//for (int it=0; it<TEX_jitter_count; it++)
			//{
			//	string_path					name;
			//	sprintf						(name,"%s%d",r2_jitter,it);
			//	R_CHK	(D3DXCreateTexture	(HW.pDevice,TEX_jitter,TEX_jitter,1,0,D3DFMT_Q8W8V8U8,D3DPOOL_MANAGED,&t_noise_surf[it]));
			//	t_noise[it]					= dxRenderDeviceRender::Instance().Resources->_CreateTexture	(name);
			//	t_noise[it]->surface_set	(t_noise_surf[it]);
			//	R_CHK						(t_noise_surf[it]->LockRect	(0,&R[it],0,0));
			//}
			//	Use DXGI_FORMAT_R8G8B8A8_SNORM

			static const int sampleSize = 4;
			u32	tempData[TEX_jitter_count][TEX_jitter*TEX_jitter];

			D3D10_TEXTURE2D_DESC	desc;
			desc.Width = TEX_jitter;
			desc.Height = TEX_jitter;
			desc.MipLevels = 1;
			desc.ArraySize = 1;
			desc.SampleDesc.Count = 1;
			desc.SampleDesc.Quality = 0;
			desc.Format = DXGI_FORMAT_R8G8B8A8_SNORM;
			//desc.Usage = D3D10_USAGE_IMMUTABLE;
			desc.Usage = D3D10_USAGE_DEFAULT;
			desc.BindFlags = D3D10_BIND_SHADER_RESOURCE;
			desc.CPUAccessFlags = 0;
			desc.MiscFlags = 0;

			D3D10_SUBRESOURCE_DATA	subData[TEX_jitter_count];
			
			for (int it=0; it<TEX_jitter_count-1; it++)
			{
				subData[it].pSysMem = tempData[it];
				subData[it].SysMemPitch = desc.Width*sampleSize;
			}

			// Fill it,
			for (u32 y=0; y<TEX_jitter; y++)
			{
				for (u32 x=0; x<TEX_jitter; x++)
				{
					DWORD	data	[TEX_jitter_count-1];
					generate_jitter	(data,TEX_jitter_count-1);
					for (u32 it=0; it<TEX_jitter_count-1; it++)
					{
						u32*	p	=	(u32*)	
							(LPBYTE (subData[it].pSysMem) 
							+ y*subData[it].SysMemPitch 
							+ x*4);

						*p	=	data	[it];
					}
				}
			}

			//for (int it=0; it<TEX_jitter_count; it++)	{
			//	R_CHK						(t_noise_surf[it]->UnlockRect(0));
			//}

			int it = 0;
			for (; it<TEX_jitter_count-1; it++)
			{
				string_path					name;
				sprintf						(name,"%s%d",r2_jitter,it);
				//R_CHK	(D3DXCreateTexture	(HW.pDevice,TEX_jitter,TEX_jitter,1,0,D3DFMT_Q8W8V8U8,D3DPOOL_MANAGED,&t_noise_surf[it]));
				R_CHK( HW.pDevice->CreateTexture2D(&desc, &subData[it], &t_noise_surf[it]) );
				t_noise[it]					= dxRenderDeviceRender::Instance().Resources->_CreateTexture	(name);
				t_noise[it]->surface_set	(t_noise_surf[it]);
				//R_CHK						(t_noise_surf[it]->LockRect	(0,&R[it],0,0));
			}

			float tempDataHBAO[TEX_jitter*TEX_jitter*4];

			// generate HBAO jitter texture (last)
			D3D10_TEXTURE2D_DESC	descHBAO;
			descHBAO.Width = TEX_jitter;
			descHBAO.Height = TEX_jitter;
			descHBAO.MipLevels = 1;
			descHBAO.ArraySize = 1;
			descHBAO.SampleDesc.Count = 1;
			descHBAO.SampleDesc.Quality = 0;
			descHBAO.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
			//desc.Usage = D3D10_USAGE_IMMUTABLE;
			descHBAO.Usage = D3D10_USAGE_DEFAULT;
			descHBAO.BindFlags = D3D10_BIND_SHADER_RESOURCE;
			descHBAO.CPUAccessFlags = 0;
			descHBAO.MiscFlags = 0;
			
			it = TEX_jitter_count-1;
			subData[it].pSysMem = tempDataHBAO;
			subData[it].SysMemPitch = descHBAO.Width*sampleSize * sizeof(float);
			
			// Fill it,
			for (u32 y=0; y<TEX_jitter; y++)
			{
				for (u32 x=0; x<TEX_jitter; x++)
				{
					float numDir = 1.0f;
					switch (ps_r_ssao)
					{
					case 1: numDir = 4.0f; break;
					case 2: numDir = 6.0f; break;
					case 3: numDir = 8.0f; break;
					}
					float angle = 2 * PI * ::Random.randF(0.0f, 1.0f) / numDir;
					float dist = ::Random.randF(0.0f, 1.0f);

					float *p	=	(float*)	
						(LPBYTE (subData[it].pSysMem) 
						+ y*subData[it].SysMemPitch 
						+ x*4*sizeof(float));
					*p = (float)(cos(angle));
					*(p+1) = (float)(sin(angle));
					*(p+2) = (float)(dist);
					*(p+3) = 0;
				}
			}			
			
			string_path					name;
			sprintf						(name,"%s%d",r2_jitter,it);
			R_CHK( HW.pDevice->CreateTexture2D(&descHBAO, &subData[it], &t_noise_surf[it]) );
			t_noise[it]					= dxRenderDeviceRender::Instance().Resources->_CreateTexture	(name);
			t_noise[it]->surface_set	(t_noise_surf[it]);
		}
	}

	// PP
	s_postprocess.create				("postprocess");
	g_postprocess.create				(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_SPECULAR|D3DFVF_TEX3,RCache.Vertex.Buffer(),RCache.QuadIB);

	// Menu
	s_menu.create						("distort");
	g_menu.create						(FVF::F_TL,RCache.Vertex.Buffer(),RCache.QuadIB);

	// 
	dwWidth		= Device.dwWidth;
	dwHeight	= Device.dwHeight;
}

CRenderTarget::~CRenderTarget	()
{
	_RELEASE					(t_ss_async);
	_RELEASE					(t_lum_read);

	// Textures
	t_material->surface_set		(NULL);

#ifdef DEBUG
	_SHOW_REF					("t_material_surf",t_material_surf);
#endif // DEBUG
	_RELEASE					(t_material_surf);

	if (t_lens_cube._get())		t_lens_cube->surface_set(NULL);
	for (u32 face = 0; face < 6; ++face)
		_RELEASE				(rt_lens_cube[face]);
	_RELEASE					(t_lens_cube_surf);

	t_LUM_src->surface_set		(NULL);
	t_LUM_dest->surface_set		(NULL);

#ifdef DEBUG
	ID3DBaseTexture*	pSurf = 0;

	pSurf = t_envmap_0->surface_get();
	if (pSurf) pSurf->Release();
	_SHOW_REF("t_envmap_0 - #small",pSurf);

	pSurf = t_envmap_1->surface_get();
	if (pSurf) pSurf->Release();
	_SHOW_REF("t_envmap_1 - #small",pSurf);
	//_SHOW_REF("t_envmap_0 - #small",t_envmap_0->pSurface);
	//_SHOW_REF("t_envmap_1 - #small",t_envmap_1->pSurface);
#endif // DEBUG
	t_envmap_0->surface_set		(NULL);
	t_envmap_1->surface_set		(NULL);
	t_envmap_0.destroy			();
	t_envmap_1.destroy			();

	//	TODO: DX10: Check if we need old style SMAPs
//	_RELEASE					(rt_smap_ZB);

	// Jitter
	for (int it=0; it<TEX_jitter_count; it++)	{
		t_noise	[it]->surface_set	(NULL);
#ifdef DEBUG
		_SHOW_REF("t_noise_surf[it]",t_noise_surf[it]);
#endif // DEBUG
		_RELEASE					(t_noise_surf[it]);
	}

	// 
	accum_spot_geom_destroy		();
	accum_omnip_geom_destroy	();
	accum_point_geom_destroy	();
	accum_volumetric_geom_destroy();

	// Blenders
	xr_delete					(b_combine				);
	xr_delete					(b_luminance			);
	xr_delete					(b_bloom				);
	xr_delete					(b_accum_reflected		);
	xr_delete					(b_accum_spot			);
	xr_delete					(b_accum_point			);
	xr_delete					(b_accum_direct			);
	xr_delete					(b_ssao					);
	xr_delete					(b_hud_shadow			);
	xr_delete(b_fxaa);
	xr_delete(b_smaa);
	xr_delete(b_scope_distort);

   if( RImplementation.o.dx10_msaa )
   {
      int bound = RImplementation.o.dx10_msaa_samples;

      if( RImplementation.o.dx10_msaa_opt )
         bound = 1;

	  for( int i = 0; i < bound; ++i )
	  {
		  xr_delete					(b_combine_msaa[i]);
		  xr_delete					(b_accum_direct_msaa[i]);
		  xr_delete					(b_accum_mask_msaa[i]);
		  xr_delete					(b_accum_direct_volumetric_msaa[i]);
		  //xr_delete					(b_accum_direct_volumetric_sun_msaa[i]);
		  xr_delete					(b_accum_spot_msaa[i]);
		  xr_delete					(b_accum_volumetric_msaa[i]);
		  xr_delete					(b_accum_point_msaa[i]);
		  xr_delete					(b_accum_reflected_msaa[i]);
		  xr_delete					(b_ssao_msaa[i]);
	  }
   }
	xr_delete					(b_accum_mask			);
	xr_delete					(b_occq					);
}

void CRenderTarget::reset_light_marker( bool bResetStencil)
{
	dwLightMarkerID = 5;
	if (bResetStencil)
	{
		u32		Offset;
		float	_w					= float(Device.dwWidth);
		float	_h					= float(Device.dwHeight);
		u32		C					= color_rgba	(255,255,255,255);
		float	eps					= 0;
		float	_dw					= 0.5f;
		float	_dh					= 0.5f;
		FVF::TL* pv					= (FVF::TL*) RCache.Vertex.Lock	(4,g_combine->vb_stride,Offset);
		pv->set						(-_dw,		_h-_dh,		eps,	1.f, C, 0, 0);	pv++;
		pv->set						(-_dw,		-_dh,		eps,	1.f, C, 0, 0);	pv++;
		pv->set						(_w-_dw,	_h-_dh,		eps,	1.f, C, 0, 0);	pv++;
		pv->set						(_w-_dw,	-_dh,		eps,	1.f, C, 0, 0);	pv++;
		RCache.Vertex.Unlock		(4,g_combine->vb_stride);
		RCache.set_Element			(s_occq->E[2]	);
		RCache.set_Geometry			(g_combine		);
		RCache.Render				(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
	}
}

void CRenderTarget::increment_light_marker()
{
	dwLightMarkerID += 2;

	//if (dwLightMarkerID>10)
	const u32 iMaxMarkerValue = RImplementation.o.dx10_msaa ? 127 : 255;
	
	if ( dwLightMarkerID > iMaxMarkerValue )
		reset_light_marker(true);
}

bool CRenderTarget::need_to_render_sunshafts()
{
	if ( ! (RImplementation.o.advancedpp && ps_r_sun_shafts) )
		return false;

	{
		CEnvDescriptor&	E = *g_pGamePersistent->Environment().CurrentEnv;
		float fValue = E.m_fSunShaftsIntensity;
		//	TODO: add multiplication by sun color here
		if (fValue<0.0001) return false;
	}

	return true;
}

bool CRenderTarget::use_minmax_sm_this_frame()
{
	switch(RImplementation.o.dx10_minmax_sm)
	{
	case CRender::MMSM_ON:
		return true;
	case CRender::MMSM_AUTO:
		return need_to_render_sunshafts();
	case CRender::MMSM_AUTODETECT:
		{
			u32 dwScreenArea = 
				HW.m_ChainDesc.BufferDesc.Width*
				HW.m_ChainDesc.BufferDesc.Height;

			if ( ( dwScreenArea >=RImplementation.o.dx10_minmax_sm_screenarea_threshold))
				return need_to_render_sunshafts();
			else 
				return false;
		}
		
	default:
		return false;
	}

}
// ---- 3D PDA (Gunslinger-style) --------------------------------------------------------------
// Ask the game to draw the PDA window into the backbuffer, then snapshot it into $user$ui BEFORE
// the scene overwrites the backbuffer. The PDA hud model's screen material samples that texture,
// which is how the UI ends up ON the model instead of over the whole viewport. Gunslinger does the
// same (LensDoubleRender.pas RenderSpecific_End_R3_R4), via an ASM hook.
// DX10: CopyResource for a plain backbuffer, ResolveSubresource when MSAA is on (rt_ui is always
// 1-sample because a shader has to sample it).
int g_pda_dbg_r3 = 0;
void CRender::RenderPdaUIToRT()
{
	if (!Target || !g_pGamePersistent)				return;
	CRT* rt = Target->rt_ui._get();
	if (!rt || !rt->pSurface || !HW.pBaseRT)		return;

	// the game draws the window and tells us whether there was anything to grab
	if (!g_pGamePersistent->OnRenderPdaUI())		return;

	// grab the backbuffer the same way the screenshot path does (r3_rendertarget_phase_combine)
	ID3D10Texture2D* pBuffer = nullptr;
	if (FAILED(HW.m_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBuffer))) || !pBuffer)	return;

	if (RImplementation.o.dx10_msaa)
		HW.pDevice->ResolveSubresource(rt->pSurface, 0, pBuffer, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
	else
		HW.pDevice->CopyResource(rt->pSurface, pBuffer);

	if (g_pda_dbg_r3)	Msg("~ pda_rt(R3): captured %dx%d msaa=%d", rt->dwWidth, rt->dwHeight, RImplementation.o.dx10_msaa);
	_RELEASE(pBuffer);
}

// 3D PiP scope: take the lens capture, and put the anomaly heat haze into it.
// phase_combine calls this AFTER the distortion mask has been drawn (it used to take the capture well
// before that), so the world inside the lens finally ripples the way the world around it does. Air
// distortion is applied by the COMBINE pass, which the capture deliberately runs ahead of: the lens
// picture is drawn back as scene geometry next frame and gets combined then, so anything baked in here
// would be tonemapped twice. Hence a pass of its own that does the warp and nothing else.
// `distorted` is phase_combine's bDistort -- with no distorting object in view there is no mask, and
// the plain copy is both correct and cheaper.
void CRenderTarget::phase_scope_capture(BOOL distorted)
{
	if (!g_pGamePersistent || !g_pGamePersistent->m_bLensFrameNow)	return;
	CRT* rt = rt_scope._get();
	if (!rt || !rt->pSurface)										return;

	if (!distorted || !s_scope_distort)
	{
		RImplementation.RenderScopeToRT();		// nothing to warp by -- straight copy
		return;
	}

	// The mask has just been drawn into the MSAA rt_Generic_1. phase_combine's own resolve into
	// rt_Generic_1_r happened earlier, before the mask existed, so redo it here -- one resolve per lens
	// frame, and only while a lensed scope is aimed. (The shader then needs no MSAA variant.)
	if (RImplementation.o.dx10_msaa)
		HW.pDevice->ResolveSubresource(rt_Generic_1_r->pTexture->surface_get(), 0,
			rt_Generic_1->pTexture->surface_get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);

	u32 Offset = 0;
	Fvector2 p0, p1;

	struct v_aa
	{
		Fvector4 p;
		Fvector2 uv0;
		Fvector2 uv1;
		Fvector2 uv2;
		Fvector2 uv3;
		Fvector2 uv4;
		Fvector4 uv5;
		Fvector4 uv6;
	};

	float _w = float(Device.dwWidth);
	float _h = float(Device.dwHeight);
	float ddw = 1.f / _w;
	float ddh = 1.f / _h;

	p0.set(.5f / _w, .5f / _h);
	p1.set((_w + .5f) / _w, (_h + .5f) / _h);

	u_setrt(rt_scope, nullptr, nullptr, nullptr);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// only uv0 is read by the shader; the rest of the aa_AA vertex is filled the way the neighbouring
	// full-screen passes fill it so the format stays the one the stub vertex shader declares
	v_aa* pv = (v_aa*)RCache.Vertex.Lock(4, g_aa_AA->vb_stride, Offset);
	pv->p.set(EPS, float(_h + EPS), EPS, 1.f);
	pv->uv0.set(p0.x, p1.y); pv->uv1.set(p0.x - ddw, p1.y - ddh); pv->uv2.set(p0.x + ddw, p1.y + ddh);
	pv->uv3.set(p0.x + ddw, p1.y - ddh); pv->uv4.set(p0.x - ddw, p1.y + ddh);
	pv->uv5.set(p0.x - ddw, p1.y, p1.y, p0.x + ddw); pv->uv6.set(p0.x, p1.y - ddh, p1.y + ddh, p0.x);
	pv++;
	pv->p.set(EPS, EPS, EPS, 1.f);
	pv->uv0.set(p0.x, p0.y); pv->uv1.set(p0.x - ddw, p0.y - ddh); pv->uv2.set(p0.x + ddw, p0.y + ddh);
	pv->uv3.set(p0.x + ddw, p0.y - ddh); pv->uv4.set(p0.x - ddw, p0.y + ddh);
	pv->uv5.set(p0.x - ddw, p0.y, p0.y, p0.x + ddw); pv->uv6.set(p0.x, p0.y - ddh, p0.y + ddh, p0.x);
	pv++;
	pv->p.set(float(_w + EPS), float(_h + EPS), EPS, 1.f);
	pv->uv0.set(p1.x, p1.y); pv->uv1.set(p1.x - ddw, p1.y - ddh); pv->uv2.set(p1.x + ddw, p1.y + ddh);
	pv->uv3.set(p1.x + ddw, p1.y - ddh); pv->uv4.set(p1.x - ddw, p1.y + ddh);
	pv->uv5.set(p1.x - ddw, p1.y, p1.y, p1.x + ddw); pv->uv6.set(p1.x, p1.y - ddh, p1.y + ddh, p1.x);
	pv++;
	pv->p.set(float(_w + EPS), EPS, EPS, 1.f);
	pv->uv0.set(p1.x, p0.y); pv->uv1.set(p1.x - ddw, p0.y - ddh); pv->uv2.set(p1.x + ddw, p0.y + ddh);
	pv->uv3.set(p1.x + ddw, p0.y - ddh); pv->uv4.set(p1.x - ddw, p0.y + ddh);
	pv->uv5.set(p1.x - ddw, p0.y, p0.y, p1.x + ddw); pv->uv6.set(p1.x, p0.y - ddh, p0.y + ddh, p1.x);
	pv++;
	RCache.Vertex.Unlock(4, g_aa_AA->vb_stride);

	RCache.set_Element(s_scope_distort->E[0]);
	RCache.set_Geometry(g_aa_AA);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

// The lens-off prism mode at full aim (phase_combine): the bloom is built from the HDR half of the frame
// (rt_Generic_1, resolved into rt_Generic_1_r under MSAA), which the lens -- a forward pass into the picture -- never
// reached. Under the glass it held the world as the eyepiece's cut left it, without the lens's own zoom, bend and
// ripple, and its glow lay out of place over the lens's picture. Copied, then the glass resamples the copy into it as
// the lens resamples the picture (r_dsgraph_render_lens_hdr, model_scope_hdr.ps). Under MSAA no depth can be bound to
// the resolved target: the shader tests the G-buffer's depth itself (collim.h collim_late_cover_z).
void CRenderTarget::phase_scope_hdr()
{
	const bool msaa	= !!RImplementation.o.dx10_msaa;
	CRT* src		= msaa ? rt_Generic_1_r._get() : rt_Generic_1._get();
	CRT* dst		= rt_scope_hdr._get();
	if (!src || !src->pSurface || !dst || !dst->pSurface)	return;

	PIX_EVENT(scope_hdr);
	HW.pDevice->CopyResource(dst->pSurface, src->pSurface);
	if (!msaa)	u_setrt(rt_Generic_1, 0, 0, HW.pBaseZB);
	else		u_setrt(rt_Generic_1_r, 0, 0, 0);
	RCache.set_Stencil		(FALSE);
	RImplementation.r_dsgraph_render_lens_hdr();
	RCache.set_CullMode		(CULL_NONE);
}

// 3D PiP scope: snapshot the scene into $user$scope (the scope lens material models\zoom samples it).
// STAGE (pipeline test): grabs the current backbuffer; the lens shader crop-zooms the centre. The full
// magnified-FOV render replaces this next. Only while aiming through a lensed scope (OnRenderScopeActive).
void CRender::RenderScopeToRT()
{
	if (!Target || !g_pGamePersistent)				return;
	CRT* rt = Target->rt_scope._get();
	if (!rt || !rt->pSurface)						return;
	// Capture only on a LENS FRAME (Gunslinger double-render): rendered world-only (HUD off) at the magnified
	// scope FOV -> rt_Generic_0 is a clean magnified world (true zoom, no weapon, no mirror). Normal frames
	// keep the previous capture. (Copying the swapchain here would grab the previous frame = a mirror.)
	if (!g_pGamePersistent->m_bLensFrameNow)		return;
	CRT* src = Target->rt_Generic_0._get();
	if (!src || !src->pSurface)						return;
	if (RImplementation.o.dx10_msaa)
		HW.pDevice->ResolveSubresource(rt->pSurface, 0, src->pSurface, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
	else
		HW.pDevice->CopyResource(rt->pSurface, src->pSurface);

	// $user$scopeui is NOT filled here. CaptureLensUIToRT overwrites it whole from the backbuffer at the
	// END of this same lens frame, and nothing can read it in between: the weapon (and with it the lens
	// material that samples $user$scopeui) is not drawn on a lens frame at all -- CActor::OnHUDDraw returns
	// early on m_bLensFrameNow, or the gun would end up inside the scope picture. On normal frames neither
	// function runs, so what the lens actually samples is always CaptureLensUIToRT's copy. Writing it here
	// was a full-screen copy per lens frame whose result was overwritten before anyone looked at it.
}

// The lens-off prism mode (CWeapon::IsScopePrismCfg) for an optic whose lens shader works on the picture --
// the night lens, the gauss's: no lens view is rendered at all. The ONE world render of the frame is copied,
// as it stands right before the hud's glass is drawn (render_forward), into the textures those lenses
// sample, and the lens samples it where its own pixel is (model_scope_lense_night.ps, model_scope_gauss.ps).
// The eyepiece has cut the hud out (models_zoom*.s l_special), so it is the world that lies there. A plain
// GPU copy per frame -- the day optics do not even need that, their lens draws the reticle alone.
void CRender::CaptureScopePrism()
{
	if (!Target)									return;
	CRT* src = Target->rt_Generic_0._get();
	if (!src || !src->pSurface)						return;
	CRT* dst[2] = { Target->rt_scope._get(), Target->rt_scope_ui._get() };	// the night lens / the gauss's
	for (u32 i = 0; i < 2; ++i)
	{
		if (!dst[i] || !dst[i]->pSurface)			continue;
		if (RImplementation.o.dx10_msaa)
			HW.pDevice->ResolveSubresource(dst[i]->pSurface, 0, src->pSurface, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
		else
			HW.pDevice->CopyResource(dst[i]->pSurface, src->pSurface);
	}
}

// The lens-off prism mode while its lens fades (r__dsgraph_render.cpp g_scope_prism_cut): a frame without the
// eyepiece's cut has drawn its lens see-through over the live hud, the way the 3D lens is drawn -- keep that look
// through the glass for the next frame, which has the cut and shows it (model_scope_lense*.ps lens_prism_behind).
// The frames with the cut copy the world instead (CaptureScopePrism). One GPU copy a frame, only during the fade.
// The frame's FINISHED picture, taken right before the late pass (phase_combine), into the slot of its kind (with
// the eyepiece's cut or without). Everything the combine adds over the hud after the forward pass -- the bloom, the
// sun's volumetric shafts -- is worked out from the HDR scene and the G-buffer, and those hold the world under the
// glass on a frame with the cut, the tube on one without: the shafts ran on through the glass into the distance
// and hazed it on one kind and not the other. While the lens fades the late pass puts over the glass the two mixed
// by the fade (model_scope_late.ps) -- the same on both kinds of frame, and at either end exactly what the frames
// that follow show: all cut at full aim, none once the mode is off. Taken on every frame of the mode, so the
// other kind's is there at the first frame of a fade.
void CRender::CaptureScopeLateLayer(bool cut)
{
	if (!Target)									return;
	CRT* src = RImplementation.o.dx10_msaa ? Target->rt_Generic._get() : Target->rt_Color._get();
	CRT* dst = cut ? Target->rt_scope_late_cut._get() : Target->rt_scope_late._get();
	if (!src || !src->pSurface || !dst || !dst->pSurface)	return;
	HW.pDevice->CopyResource(dst->pSurface, src->pSurface);
}

void CRender::CaptureScopeHudLayer()
{
	if (!Target)									return;
	CRT* src = Target->rt_Generic_0._get();
	CRT* dst = Target->rt_scope_hud._get();
	if (!src || !src->pSurface || !dst || !dst->pSurface)	return;
	if (RImplementation.o.dx10_msaa)
		HW.pDevice->ResolveSubresource(dst->pSurface, 0, src->pSurface, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
	else
		HW.pDevice->CopyResource(dst->pSurface, src->pSurface);
}

// GS EndSecondVP_OnUIRender (LensDoubleRender.pas): GS fills TWO scope RTs -- `$user$scope` right after the
// magnified SCENE, and `$user$scopeui` after the UI has been drawn ON TOP of it, which is why its electronic
// optics (the gauss lens material samples $user$scopeui) carry UI elements INSIDE the lens picture.
// This is that second capture: called at the very end of a LENS frame, when the backbuffer holds the
// magnified world plus whatever UI was drawn this frame, and just before the present bridge puts the last
// normal frame back for display.
void CRender::CaptureLensUIToRT()
{
	if (!Target || !g_pGamePersistent)					return;
	if (!g_pGamePersistent->m_bLensFrameNow)			return;
	CRT* rt_ui = Target->rt_scope_ui._get();
	if (!rt_ui || !rt_ui->pSurface)						return;
	ID3D10Texture2D* pBuffer = nullptr;
	if (FAILED(HW.m_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBuffer))) || !pBuffer)	return;
	// the swapchain buffer is always 1-sample, so a straight copy is right even under MSAA
	HW.pDevice->CopyResource(rt_ui->pSurface, pBuffer);
	_RELEASE(pBuffer);
}

// 3D PiP present bridge: keep Present firing every frame (a skipped Present flickers on DXGI flip) but make
// LENS frames show the previous NORMAL frame. Normal frame -> save the swapchain backbuffer to rt_scope_save;
// lens frame -> copy it back onto the backbuffer before Present. No-op unless aiming a lensed scope.
void CRender::PresentBridgeLens()
{
	if (!Target || !g_pGamePersistent)				return;
	if (!g_pGamePersistent->m_bLensAimActive)		return;
	CRT* save = Target->rt_scope_save._get();
	if (!save || !save->pSurface)					return;
	ID3D10Texture2D* pBuffer = nullptr;
	if (FAILED(HW.m_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBuffer))) || !pBuffer)	return;
	if (g_pGamePersistent->m_bLensFrameNow)
		HW.pDevice->CopyResource(pBuffer, save->pSurface);		// restore last normal frame onto the backbuffer
	else
	{
		HW.pDevice->CopyResource(save->pSurface, pBuffer);		// save this normal frame
		g_pGamePersistent->m_bLensSaveValid = true;				// a real frame is now saved -> lens frames may present it
	}
	_RELEASE(pBuffer);
}

// The cube emptied: alpha 0 = no face drawn, the glass keeps the sky. Once when it is made, and whenever the cube
// stops being drawn (CRender::render_lens_cube: nothing in hand mirrors it, r3_lens_cube_far 0) -- when it comes
// back, the glass shows the sky until the faces are in, not the place they were drawn last.
void CRenderTarget::lens_cube_clear()
{
	if (m_lens_cube_clear || !t_lens_cube_surf)	return;
	FLOAT zero[4]			= { 0.f, 0.f, 0.f, 0.f };
	for (u32 face = 0; face < 6; ++face)
		HW.pDevice->ClearRenderTargetView(rt_lens_cube[face], zero);
	HW.pDevice->GenerateMips(t_lens_cube->get_SRView());	// the clear reaches the top level alone
	m_lens_cube_clear		= true;
	m_lens_cube_face		= 0;
}

// The cubemap the hud's glass mirrors (CRender::render_lens_cube): a face's G-buffer, as phase_scene_begin sets the
// frame's -- the same targets in the same order, so the level's deferred shaders write it as they write that one --
// at the face's size, cleared: nothing drawn = the sky (lens_cube.ps).
void CRenderTarget::lens_cube_begin()
{
	if (RImplementation.o.dx10_gbuffer_opt)	u_setrt(rt_cube_P, rt_cube_C, rt_cube_Z->pZRT);
	else									u_setrt(rt_cube_P, rt_cube_N, rt_cube_C, rt_cube_Z->pZRT);
	D3D_VIEWPORT VP			= { 0, 0, rt_cube_P->dwWidth, rt_cube_P->dwHeight, 0.f, 1.f };
	HW.pDevice->RSSetViewports(1, &VP);
	RCache.set_Scissor		(NULL);
	FLOAT zero[4]			= { 0.f, 0.f, 0.f, 0.f };
	HW.pDevice->ClearRenderTargetView(rt_cube_P->pRT, zero);
	HW.pDevice->ClearRenderTargetView(rt_cube_N->pRT, zero);
	HW.pDevice->ClearRenderTargetView(rt_cube_C->pRT, zero);
	HW.pDevice->ClearDepthStencilView(rt_cube_Z->pZRT, D3D10_CLEAR_DEPTH|D3D10_CLEAR_STENCIL, 1.0f, 0);
	RCache.set_Stencil		(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);
	RCache.set_CullMode		(CULL_CCW);
	RCache.set_ColorWriteEnable();
}

// ...and the face lit into its place in the cube (lens_cube.ps): R, U, F = the face's right, up and forward in the
// world, far_ = its range.
void CRenderTarget::lens_cube_combine(u32 face, const Fvector& R, const Fvector& U, const Fvector& F, float far_)
{
	if (!s_lens_cube)		s_lens_cube.create("effects\\lens_cube", "$user$cube_p");
	m_lens_cube_clear		= false;
	const u32 N				= rt_cube_P->dwWidth;
	u_setrt					(N, N, rt_lens_cube[face], nullptr, nullptr, nullptr);
	D3D_VIEWPORT VP			= { 0, 0, N, N, 0.f, 1.f };
	HW.pDevice->RSSetViewports(1, &VP);

	// one quad over the face; stub_notransform_t maps it by the screen's size, the viewport by the face's
	const float	w			= float(Device.dwWidth), h = float(Device.dwHeight);
	const u32	C			= color_rgba(255, 255, 255, 255);
	u32			Offset;
	FVF::TL*	pv			= (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set					(-0.5f,		h - 0.5f,	0.f, 1.f, C, 0.f, 1.f);	pv++;
	pv->set					(-0.5f,		-0.5f,		0.f, 1.f, C, 0.f, 0.f);	pv++;
	pv->set					(w - 0.5f,	h - 0.5f,	0.f, 1.f, C, 1.f, 1.f);	pv++;
	pv->set					(w - 0.5f,	-0.5f,		0.f, 1.f, C, 1.f, 0.f);	pv++;
	RCache.Vertex.Unlock	(4, g_combine->vb_stride);
	RCache.set_Shader		(s_lens_cube);
	RCache.set_c			("m_cube_r",	R.x, R.y, R.z, 0.f);
	RCache.set_c			("m_cube_u",	U.x, U.y, U.z, 0.f);
	RCache.set_c			("m_cube_f",	F.x, F.y, F.z, far_);
	RCache.set_CullMode		(CULL_NONE);
	RCache.set_Stencil		(FALSE);
	RCache.set_Geometry		(g_combine);
	RCache.Render			(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	RCache.set_CullMode		(CULL_CCW);
	HW.pDevice->GenerateMips(t_lens_cube->get_SRView());	// the smaller faces the glass blurs it with (lens_cube.h)
}
