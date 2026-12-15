#include "stdafx.h"
#include "fstaticrender_rendertarget.h"
#include "../../xrEngine/IGame_Persistent.h"


static LPCSTR		RTname			= "$user$rendertarget";
static LPCSTR		RTname_distort	= "$user$distort";

CRenderTarget::CRenderTarget()
{
	bAvailable			= FALSE;
	RT					= 0;
	pTempZB				= 0;
	ZB					= 0;
	pFB					= 0;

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
	param_color_add.set( 0.0f, 0.0f, 0.0f );

	bAvailable			= Create	();
	Msg					("* SSample: %s",bAvailable?"enabled":"disabled");
}

BOOL CRenderTarget::Create	()
{
	curWidth			= Device.dwWidth;
	curHeight			= Device.dwHeight;

	// Select mode to operate in
	float	amount		= ps_r__Supersample?float(ps_r__Supersample):1	;
	float	scale		= _sqrt	(amount);
	rtWidth				= clampr(iFloor(scale*Device.dwWidth  + .5f), 128, 2048);
	rtHeight			= clampr(iFloor(scale*Device.dwHeight + .5f), 128, 2048);
	while (rtWidth%2)	rtWidth	--;
	while (rtHeight%2)	rtHeight--;
	Msg					("* SSample: %dx%d",rtWidth,rtHeight);

	// Bufferts
	RT.create			(RTname,			rtWidth,rtHeight,HW.Caps.fTarget);
	RT_distort.create	(RTname_distort,	rtWidth,rtHeight,HW.Caps.fTarget);
	if ((rtHeight!=Device.dwHeight) || (rtWidth!=Device.dwWidth))	{
		R_CHK		(HW.pDevice->CreateDepthStencilSurface	(rtWidth,rtHeight,HW.Caps.fDepth,D3DMULTISAMPLE_NONE,0,TRUE,&ZB,NULL));
	} else {
		ZB			= HW.pBaseZB;
		ZB->AddRef	();
	}

	// Temp ZB, used by some of the shadowing code
	R_CHK	(HW.pDevice->CreateDepthStencilSurface	(512,512,HW.Caps.fDepth,D3DMULTISAMPLE_NONE,0,TRUE,&pTempZB,NULL));

	//	Igor: TMP
	//	Create an RT for online screenshot makining
	//u32		w = Device.dwWidth, h = Device.dwHeight;
	//HW.pDevice->CreateOffscreenPlainSurface(Device.dwWidth,Device.dwHeight,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&pFB,NULL);
	HW.pDevice->CreateOffscreenPlainSurface(rtWidth,rtHeight,HW.Caps.fTarget,D3DPOOL_SYSTEMMEM,&pFB,NULL);

	// Shaders and stream
	s_postprocess.create				("postprocess");
	if (RImplementation.o.distortion)	s_postprocess_D.create("postprocess_d");
	g_postprocess.create				(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_SPECULAR|D3DFVF_TEX3,RCache.Vertex.Buffer(),RCache.QuadIB);
	return	RT->valid() && RT_distort->valid();
}

CRenderTarget::~CRenderTarget	()
{
	_RELEASE					(pFB)
	_RELEASE					(pTempZB);
	_RELEASE					(ZB);
	s_postprocess_D.destroy		();
	s_postprocess.destroy		();
	g_postprocess.destroy		();
	RT_distort.destroy			();
	RT.destroy					();
}

void	CRenderTarget::calc_tc_noise		(Fvector2& p0, Fvector2& p1)
{
//.	CTexture*	T					= RCache.get_ActiveTexture	(2);
//.	VERIFY2		(T, "Texture #3 in noise shader should be setted up");
//.	u32			tw					= iCeil(float(T->get_Width	())*param_noise_scale+EPS_S);
//.	u32			th					= iCeil(float(T->get_Height ())*param_noise_scale+EPS_S);
	u32			tw					= iCeil(256*param_noise_scale+EPS_S);
	u32			th					= iCeil(256*param_noise_scale+EPS_S);
	VERIFY2		(tw && th, "Noise scale can't be zero in any way");
//.	if (bDebug)	Msg			("%d,%d,%f",tw,th,param_noise_scale);

	// calculate shift from FPSes
	im_noise_time					-= Device.fTimeDelta;
	if (im_noise_time<0)			{
		im_noise_shift_w			= ::Random.randI(tw?tw:1);
		im_noise_shift_h			= ::Random.randI(th?th:1);
		float	fps_time			= 1/param_noise_fps;
		while (im_noise_time<0)		im_noise_time += fps_time;
	}

	u32			shift_w				= im_noise_shift_w;
	u32			shift_h				= im_noise_shift_h;
	float		start_u				= (float(shift_w)+.5f)/(tw);
	float		start_v				= (float(shift_h)+.5f)/(th);
	u32			_w					= Device.dwWidth;
	u32			_h					= Device.dwHeight;
	u32			cnt_w				= _w / tw;
	u32			cnt_h				= _h / th;
	float		end_u				= start_u + float(cnt_w) + 1;
	float		end_v				= start_v + float(cnt_h) + 1;
 
	p0.set		(start_u,	start_v	);
	p1.set		(end_u,		end_v	);
}

void CRenderTarget::calc_tc_duality_ss	(Fvector2& r0, Fvector2& r1, Fvector2& l0, Fvector2& l1)
{
	// Calculate ordinaty TCs from blur and SS
	float	tw			= float(rtWidth);
	float	th			= float(rtHeight);
	if (rtHeight!=Device.dwHeight)	param_blur = 1.f;
	Fvector2			shift,p0,p1;
	shift.set			(.5f/tw, .5f/th);
	shift.mul			(param_blur);
	p0.set				(.5f/tw, .5f/th).add			(shift);
	p1.set				((tw+.5f)/tw, (th+.5f)/th ).add	(shift);

	// Calculate Duality TC
	float	shift_u		= param_duality_h*.5f;
	float	shift_v		= param_duality_v*.5f;

	r0.set(p0.x,p0.y);					r1.set(p1.x-shift_u,p1.y-shift_v);
	l0.set(p0.x+shift_u,p0.y+shift_v);	l1.set(p1.x,p1.y);
}

// The lens droplets R1 draws: the bleeding's 8 and the rain's first 9 (CActor halves the rain here) --
// PP_DROPLETS_USED in the r1 pp_scope.h, which sizes the shader's array by it.
static const int	R1_PP_DROPLETS_USED	= IGame_Persistent::PP_DROPLETS_BLOOD + 9;

// any lens droplet on screen (pp_droplets, CActor; w < 0 is a drop of rain)
static bool NeedDroplets()
{
	if (!g_pGamePersistent)	return false;
	for (int i = 0; i < R1_PP_DROPLETS_USED; ++i)
		if (g_pGamePersistent->pp_droplets[i].w != 0.f)	return true;
	return false;
}

BOOL CRenderTarget::NeedPostProcess()
{
	bool	_blur	= (param_blur>0.001f);
	bool	_gray	= (param_gray>0.001f);
	bool	_noise	= (param_noise>0.001f);
	bool	_dual	= (param_duality_h>0.001f)||(param_duality_v>0.001f);

	bool	_menu_pp= g_pGamePersistent?g_pGamePersistent->OnRenderPPUI_query():false;

	bool	_cbase	= false;
	{
		int		_r	= color_get_R(param_color_base)	; _r=_abs(_r-int(0x7f));
		int		_g	= color_get_G(param_color_base)	; _g=_abs(_g-int(0x7f));
		int		_b	= color_get_B(param_color_base)	; _b=_abs(_b-int(0x7f));
		if (_r>2 || _g>2 || _b>2)	_cbase	= true	;
	}
	bool	_cadd	= false;
	{
		//int		_r	= color_get_R(param_color_add)	;
		//int		_g	= color_get_G(param_color_add)	;
		//int		_b	= color_get_B(param_color_add)	;
		//if (_r>2 || _g>2 || _b>2)	_cadd	= true	;
		int		_r	= _abs((int)(param_color_add.x*255));
		int		_g	= _abs((int)(param_color_add.y*255));
		int		_b	= _abs((int)(param_color_add.z*255));
		if (_r>2 || _g>2 || _b>2)	_cadd	= true	;
	}
	// The 2D scope's eyepiece (digital zoom, night-vision mask, shadow, aberration) is drawn by this
	// pass (shaders\r1\pp_scope.h), so it has to run while the game publishes a circle.
	bool	_scope	= g_pGamePersistent && (g_pGamePersistent->pp_zoom_circle.x > 0.f
					|| g_pGamePersistent->pp_mask_circle.z > 0.f
					|| g_pGamePersistent->pp_screen_warp.x > 0.f	// the intoxication fisheye lives here too
					|| g_pGamePersistent->pp_fatigue.x > 0.f	// ...and the fatigue grading (x leads y and w)
					|| g_pGamePersistent->pp_injury.x > 0.f		// ...and the injury's (its red, the drops,
					|| g_pGamePersistent->pp_injury.y > 0.f		//    the edge blur, the vessels)
					|| g_pGamePersistent->pp_injury.z > 0.f
					|| g_pGamePersistent->pp_injury.w > 0.f
					|| g_pGamePersistent->pp_hit.x > 0.f		// ...and a hit's flash
					|| g_pGamePersistent->pp_hit.y > 0.f
					|| g_pGamePersistent->pp_blur > 0.f
					|| NeedDroplets());							// ...and the lens droplets (blood or rain)
	return _blur || _gray || _noise || _dual || _cbase || _cadd || _menu_pp || _scope;
}

BOOL CRenderTarget::Perform		()
{
	return Available() && 
		( ((BOOL)RImplementation.m_bMakeAsyncSS) || NeedPostProcess() || (ps_r__Supersample>1) || (frame_distort==(Device.dwFrame-1)));
}

#include <dinput.h>
#define SHOW(a)		Log			(#a,a);
#define SHOWX(a)	Msg			("%s %x",#a,a);
void CRenderTarget::Begin		()
{
	/*
	if (g_pGameLevel->IR_GetKeyState(DIK_LSHIFT))	
	{
		Msg					("[%5d]------------------------",Device.dwFrame);
		SHOW				(param_blur)
		SHOW				(param_gray)
		SHOW				(param_duality_h)
		SHOW				(param_duality_v)
		SHOW				(param_noise)
		SHOW				(param_noise_scale)
		SHOW				(param_noise_fps)

		SHOWX				(param_color_base)
		SHOWX				(param_color_gray)
		SHOWX				(param_color_add)
	}
	*/

	if (!Perform())	
	{
		// Base RT
		RCache.set_RT			(HW.pBaseRT);
		RCache.set_ZB			(HW.pBaseZB);
		curWidth				= Device.dwWidth;
		curHeight				= Device.dwHeight;
	} else {
		// Our 
		RCache.set_RT			(RT->pRT);
		RCache.set_ZB			(ZB);
		curWidth				= rtWidth;
		curHeight				= rtHeight;
	}
	Device.Clear				();
}

struct TL_2c3uv {
	Fvector4	p;
	u32			color0;
	u32			color1;
	Fvector2	uv	[3];
	IC void	set	(float x, float y, u32 c0, u32 c1, float u0, float v0, float u1, float v1, float u2, float v2)	{	
		p.set	(x,y,EPS_S,1.f); 
		color0 = c0; 
		color1 = c1;
		uv[0].set(u0,v0); 
		uv[1].set(u1,v1); 
		uv[2].set(u2,v2); 
	}
};

void CRenderTarget::DoAsyncScreenshot	()
{
	//	Igor: screenshot will not have postprocess applied.
	//	TODO: fox that later
	if (RImplementation.m_bMakeAsyncSS)
	{
		HRESULT hr;

		IDirect3DSurface9*	pFBSrc = HW.pBaseRT;
		//	Don't addref, no need to release.
		//ID3DTexture2D *pTex = RT->pSurface;

		//hr = pTex->GetSurfaceLevel(0, &pFBSrc);

		//	SHould be async function
		hr = HW.pDevice->GetRenderTargetData( pFBSrc, pFB );

		//pFBSrc->Release();

		RImplementation.m_bMakeAsyncSS = false;
	}
}

void CRenderTarget::End		()
{
	if (g_pGamePersistent)	g_pGamePersistent->OnRenderPPUI_main	()			;	// PP-UI

	// find if distortion is needed at all
	BOOL	bPerform	= Perform				()	;
	BOOL	bDistort	= RImplementation.o.distortion;
	bool	_menu_pp	= g_pGamePersistent?g_pGamePersistent->OnRenderPPUI_query():false;
	if ((0==RImplementation.mapDistort.size()) && !_menu_pp) 	bDistort	= FALSE;
	if (bDistort)		phase_distortion		();

	// combination/postprocess
	RCache.set_RT		(HW.pBaseRT);
	RCache.set_ZB		(HW.pBaseZB);
	curWidth			= Device.dwWidth;
	curHeight			= Device.dwHeight;
	
	if (!bPerform)		return;

	RCache.set_Shader	(bDistort ? s_postprocess_D : s_postprocess );

	// The main menu over a running game, with its post-processed backdrop (OnRenderPPUI_query): R2/R3 render
	// that on a path of their own (render_menu) with no scene and no grading at all. R1 has drawn the menu
	// into this very RT (OnRenderPPUI_main above) and runs this pass over it -- so the game's grading (the
	// effectors' colour, noise, gray and duality, the scope, the intoxication, the fatigue, the injury, a hit)
	// landed on the menu. While it is up, the pass runs neutral: it is the menu's own, not the game's.
	IGame_Persistent*	gp				= _menu_pp ? NULL : g_pGamePersistent;	// NULL: every uniform's neutral default

	int		gblend		= _menu_pp ? 255 : clampr	(iFloor((1-param_gray)*255.f),0,255);
	int		nblend		= _menu_pp ? 255 : clampr	(iFloor((1-param_noise)*255.f),0,255);
	u32					p_color			= subst_alpha		(_menu_pp ? color_rgba(127,127,127,0) : param_color_base,nblend);
	u32					p_gray			= subst_alpha		(param_color_gray,gblend);
	Fvector				p_brightness	= _menu_pp ? Fvector().set(0.f,0.f,0.f) : param_color_add;
	// Msg				("param_gray:%f(%d),param_noise:%f(%d)",param_gray,gblend,param_noise,nblend);
	// Msg				("base: %d,%d,%d",	color_get_R(p_color),		color_get_G(p_color),		color_get_B(p_color));
	// Msg				("gray: %d,%d,%d",	color_get_R(p_gray),		color_get_G(p_gray),		color_get_B(p_gray));
	// Msg				("add:  %d,%d,%d",	color_get_R(p_brightness),	color_get_G(p_brightness),	color_get_B(p_brightness));
	
	// Draw full-screen quad textured with our scene image
	u32		Offset;
	float	_w			= float(Device.dwWidth);
	float	_h			= float(Device.dwHeight);
	
	Fvector2			n0,n1,r0,r1,l0,l1;
	calc_tc_duality_ss	(r0,r1,l0,l1);
	if (_menu_pp)		{ r1.set(l1); l0.set(r0); }		// no duality split under the menu
	calc_tc_noise		(n0,n1);

	// Fill vertex buffer
	float				du = ps_r1_pps_u, dv = ps_r1_pps_v;
	TL_2c3uv* pv		= (TL_2c3uv*) RCache.Vertex.Lock	(4,g_postprocess.stride(),Offset);
	pv->set(du+0,			dv+float(_h),	p_color, p_gray, r0.x, r1.y, l0.x, l1.y, n0.x, n1.y);	pv++;
	pv->set(du+0,			dv+0,			p_color, p_gray, r0.x, r0.y, l0.x, l0.y, n0.x, n0.y);	pv++;
	pv->set(du+float(_w),	dv+float(_h),	p_color, p_gray, r1.x, r1.y, l1.x, l1.y, n1.x, n1.y);	pv++;
	pv->set(du+float(_w),	dv+0,			p_color, p_gray, r1.x, r0.y, l1.x, l0.y, n1.x, n0.y);	pv++;
	RCache.Vertex.Unlock									(4,g_postprocess.stride());

	// Actual rendering
	// The scope eyepiece, as on R2/R3 (r2_rendertarget_phase_PP.cpp): mask circle, zoom circle + factor,
	// scope shadow. Set by name, the same way c_brightness below reaches this pass.
	{
		static	shared_str	s_pp_mask		= "m_pp_mask";
		static	shared_str	s_pp_zoom		= "m_pp_zoom";
		static	shared_str	s_pp_shadow		= "m_pp_shadow";
		Fvector4 m	= gp ? gp->pp_mask_circle	: Fvector4().set(0.5f,0.5f,0.f,0.f);
		Fvector4 zc	= gp ? gp->pp_zoom_circle	: Fvector4().set(0.f,0.f,1.f,0.f);
		Fvector4 sh	= gp ? gp->pp_scope_shadow	: Fvector4().set(0.f,0.f,0.f,0.f);
		RCache.set_c		(s_pp_mask,		m.x,  m.y,  m.z,  m.w);
		RCache.set_c		(s_pp_zoom,		zc.x, zc.y, zc.z, zc.w);
		RCache.set_c		(s_pp_shadow,	sh.x, sh.y, sh.z, sh.w);
		// the 2D night scope's brightness step, as on R2/R3
		static	shared_str	s_pp_nv			= "m_pp_nv";
		const Fvector4 nv = gp ? gp->hud_zoom_deviation : Fvector4().set(0.f,0.f,0.f,0.f);
		RCache.set_c		(s_pp_nv,		nv.z, nv.w, nv.x, 0.f);
		// the intoxication: x = fisheye strength at the edges, y = colour swim, z = edge wave, w = time (s)
		static	shared_str	s_pp_warp		= "m_pp_warp";
		const Fvector4 sw = gp ? gp->pp_screen_warp : Fvector4().set(0.f,1.f,0.f,0.f);
		RCache.set_c		(s_pp_warp, sw.x, sw.z, sw.w, Device.fTimeGlobal);
		// the fatigue grading (pp_fatigue, CActor): x = desaturation, y = vignette, w = brightening (no sharpening on R1)
		static	shared_str	s_pp_fatigue	= "m_pp_fatigue";
		const Fvector4 fa = gp ? gp->pp_fatigue : Fvector4().set(0.f,0.f,0.f,0.f);
		RCache.set_c		(s_pp_fatigue, fa.x, fa.y, 0.f, fa.w);
		// the injury grading (pp_injury, CActor): x = red edges, y = blood drops, z = edge blur, w = vessels
		static	shared_str	s_pp_injury		= "m_pp_injury";
		const Fvector4 ij = gp ? gp->pp_injury : Fvector4().set(0.f,0.f,0.f,0.f);
		RCache.set_c		(s_pp_injury, ij.x, ij.y, ij.z, ij.w);
		// the hit flash (pp_hit, CActor): x = dark red edges, y = vignette
		static	shared_str	s_pp_hit		= "m_pp_hit";
		const Fvector4 ht = gp ? gp->pp_hit : Fvector4().set(0.f,0.f,0.f,0.f);
		RCache.set_c		(s_pp_hit, ht.x, ht.y, ht.z, ht.w);
		// blur over the finished picture (pp_blur: the hit flash's): x = amount, y = h/w so the kernel is round
		static	shared_str	s_pp_blur		= "m_pp_blur";
		RCache.set_c		(s_pp_blur, gp ? gp->pp_blur : 0.f,
							 Device.dwWidth ? float(Device.dwHeight) / float(Device.dwWidth) : 1.f, 0.f, 0.f);
		// the bleeding's lens droplets (pp_droplets, CActor): centre, radius (signed: mirrored), opacity
		// Only the slots R1 uses (the bleeding's 8, the rain's first 9: CActor lets half as many drops of rain land
		// here) -- the shader's array is that long (PP_DROPLETS_USED, r1\pp_scope.h). A constant knows no length on
		// this side: writing all 26 ran past the array into the registers after it, and the empty slots zeroed the
		// injury, the hit flash and the rest of the grading every frame.
		for (int i = 0; i < R1_PP_DROPLETS_USED; ++i)
		{
			const Fvector4 dr = gp ? gp->pp_droplets[i] : Fvector4().set(0.f,0.f,0.f,0.f);
			RCache.set_ca	("m_pp_droplets", i, dr.x, dr.y, dr.z, dr.w);
		}
		// any of them set: the shader skips both droplet loops on one branch otherwise (pp_scope.h)
		static	shared_str	s_pp_droplets_on	= "m_pp_droplets_on";
		RCache.set_c		(s_pp_droplets_on, NeedDroplets() ? 1.f : 0.f, 0.f, 0.f, 0.f);
	}
	if (bDistort)
	{
		static shared_str menuScale = "menu_distort_scale";
		const float aspect = float(Device.dwWidth) / float(Device.dwHeight);
		const float scale = _menu_pp && aspect > 16.f / 9.f + 0.01f ? (16.f / 9.f) / aspect : 1.f;
		RCache.set_c(menuScale, scale, 0.f, 0.f, 0.f);
	}
	static	shared_str	s_brightness	= "c_brightness";
	RCache.set_c		(s_brightness,p_brightness.x,p_brightness.y,p_brightness.z,0);
	RCache.set_Geometry	(g_postprocess);
	RCache.Render		(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
}

void	CRenderTarget::phase_distortion	()
{
	frame_distort								= Device.dwFrame;
	RCache.set_RT								(RT_distort->pRT);
	RCache.set_ZB								(ZB);
	RCache.set_CullMode							(CULL_CCW);
	RCache.set_ColorWriteEnable					( );
	CHK_DX(HW.pDevice->Clear					( 0L, NULL, D3DCLEAR_TARGET, color_rgba(127,127,127,127), 1.0f, 0L));
	
	if(g_pGameLevel && g_pGamePersistent && !g_pGamePersistent->OnRenderPPUI_query() )
		RImplementation.r_dsgraph_render_distort	( );
	else
		RImplementation.mapDistort.clear();

	if (g_pGamePersistent)	g_pGamePersistent->OnRenderPPUI_PP()	;	// PP-UI
}
