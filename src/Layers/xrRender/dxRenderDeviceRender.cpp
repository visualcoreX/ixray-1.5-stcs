#include "stdafx.h"
#include "dxRenderDeviceRender.h"

#include "ResourceManager.h"
#include "../../xrEngine/igame_persistent.h"	// g_pGamePersistent (3D PiP lens-frame present suppression)
#include "../../xrEngine/device.h"				// startup_stamp (startup profiling)

#ifndef USE_DX10
#include <winternl.h>
#include <d3dkmthk.h>
#endif

static bool syncMovieFrame = false;

void RequestMovieVSyncForFrame()
{
	syncMovieFrame = true;
}

#ifndef USE_DX10
namespace
{
struct MovieVBlank
{
	HMONITOR monitor = nullptr;
	D3DKMT_WAITFORVERTICALBLANKEVENT event{};
	IDirect3DQuery9* frameComplete = nullptr;

	void Reset()
	{
		_RELEASE(frameComplete);
		if (event.hAdapter)
		{
			D3DKMT_CLOSEADAPTER adapter{event.hAdapter};
			D3DKMTCloseAdapter(&adapter);
		}
		event = {};
		monitor = nullptr;
	}

	void Wait(HWND window)
	{
		const HMONITOR display = MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
		if (display != monitor)
		{
			Reset();
			monitor = display;
			MONITORINFOEXW info{};
			info.cbSize = sizeof(info);
			if (display && GetMonitorInfoW(display, &info))
			{
				D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME adapter{};
				wcscpy_s(adapter.DeviceName, info.szDevice);
				if (D3DKMTOpenAdapterFromGdiDisplayName(&adapter) == 0)
				{
					event.hAdapter = adapter.hAdapter;
					event.VidPnSourceId = adapter.VidPnSourceId;
					HW.pDevice->CreateQuery(D3DQUERYTYPE_EVENT, &frameComplete);
				}
			}
		}
		if (!event.hAdapter || IsIconic(window)) return;

		// D3D9 fixes the swap-chain interval at creation. Finish queued drawing,
		// then wait for the output before submitting this movie frame.
		if (frameComplete && SUCCEEDED(frameComplete->Issue(D3DISSUE_END)))
		{
			const DWORD start = GetTickCount();
			while (frameComplete->GetData(nullptr, 0, D3DGETDATA_FLUSH) == S_FALSE && GetTickCount() - start < 8)
				SwitchToThread();
		}
		if (D3DKMTWaitForVerticalBlankEvent(&event) != 0)
			Reset();
	}
};

MovieVBlank movieVBlank;
}
#endif

dxRenderDeviceRender::dxRenderDeviceRender()
	:	Resources(0)
{
	;
}

void dxRenderDeviceRender::Copy(IRenderDeviceRender &_in)
{
	*this = *(dxRenderDeviceRender*)&_in;
}

void dxRenderDeviceRender::setGamma(float fGamma)
{
	m_Gamma.Gamma(fGamma);
}

void dxRenderDeviceRender::setBrightness(float fGamma)
{
	m_Gamma.Brightness(fGamma);
}

void dxRenderDeviceRender::setContrast(float fGamma)
{
	m_Gamma.Contrast(fGamma);
}

void dxRenderDeviceRender::updateGamma()
{
	m_Gamma.Update();
}

void dxRenderDeviceRender::OnDeviceDestroy( BOOL bKeepTextures)
{
#ifndef USE_DX10
	movieVBlank.Reset();
#endif
	m_WireShader.destroy();
	m_SelectionShader.destroy();

	Resources->OnDeviceDestroy( bKeepTextures);
	RCache.OnDeviceDestroy();
}

void dxRenderDeviceRender::ValidateHW()
{
	HW.Validate();
}

void dxRenderDeviceRender::DestroyHW()
{
	xr_delete					(Resources);
	HW.DestroyDevice			();
}

void  dxRenderDeviceRender::Reset( HWND hWnd, u32 &dwWidth, u32 &dwHeight, float &fWidth_2, float &fHeight_2)
{
#ifndef USE_DX10
	movieVBlank.Reset();
#endif
#ifdef DEBUG
	_SHOW_REF("*ref -CRenderDevice::ResetTotal: DeviceREF:",HW.pDevice);
#endif // DEBUG	

	// DIAGNOSTIC: *** RESET [N ms] covers this whole function; break it down per step so the 2.8 s
	// has a name instead of a suspect.
	const u32 t_0			= Device.TimerAsync();
	Resources->reset_begin	();
	const u32 t_begin		= Device.TimerAsync();
	Memory.mem_compact		();
	const u32 t_compact		= Device.TimerAsync();
	// REGRESSION FIX (commit c2faeb0e re-enabled DeferredUnload): on DX10+ the device SURVIVES a swap-chain
	// resize, so game textures stay valid across a reset -- unloading + mass-recreating all ~1400 of them here
	// is unnecessary and crashes (D3DX10CreateTextureFromMemory fails mid-storm on "Apply video settings",
	// e.g. wpn_p220.dds). CTexture::Load() is idempotent (returns if pSurface set), so skipping the unload
	// makes the DeferredUpload below a no-op for loaded textures -- exactly the pre-c2faeb0e behavior that never
	// crashed. DX9 (R1) still needs it (D3DPOOL_DEFAULT resources are lost on reset), so keep it there.
#ifndef USE_DX10
	ResourcesDeferredUnload();
#endif
	const u32 t_unload		= Device.TimerAsync();
	HW.Reset(hWnd);
	const u32 t_hw			= Device.TimerAsync();
#ifdef USE_DX10
	// In lazy mode this would upload every texture that has deliberately never been drawn,
	// undoing the whole point on the first "Apply video settings". Safe to skip: on DX10 the
	// device survives the resize, so nothing that IS loaded needs recreating (see above).
	if (!ps_r__texture_lazy)
#endif
	ResourcesDeferredUpload();
	const u32 t_upload		= Device.TimerAsync();

#ifdef	USE_DX10
	dwWidth					= HW.m_ChainDesc.BufferDesc.Width;
	dwHeight				= HW.m_ChainDesc.BufferDesc.Height;
#else	//	USE_DX10
	dwWidth					= HW.DevPP.BackBufferWidth;
	dwHeight				= HW.DevPP.BackBufferHeight;
#endif	//	USE_DX10

	fWidth_2				= float(dwWidth/2);
	fHeight_2				= float(dwHeight/2);
	Resources->reset_end	();
	const u32 t_end			= Device.TimerAsync();

	Msg("~ reset: begin=%d compact=%d unload=%d hw=%d upload=%d end=%d (ms)",
		t_begin - t_0, t_compact - t_begin, t_unload - t_compact,
		t_hw - t_unload, t_upload - t_hw, t_end - t_upload);

#ifdef DEBUG
	_SHOW_REF("*ref +CRenderDevice::ResetTotal: DeviceREF:",HW.pDevice);
#endif // DEBUG
}

void dxRenderDeviceRender::SetupStates()
{
	HW.Caps.Update			();

#ifdef	USE_DX10
	//	TODO: DX10: Implement Resetting of render states into default mode
	SSManager.SetMaxAnisotropy(ps_r__tf_Anisotropic);
	SSManager.SetMipLodBias(ps_r__tf_Mipbias);
#else	//	USE_DX10
	for (u32 i=0; i<HW.Caps.raster.dwStages; i++)				{
		CHK_DX(HW.pDevice->SetSamplerState(i, D3DSAMP_MAXANISOTROPY, ps_r__tf_Anisotropic));
		CHK_DX(HW.pDevice->SetSamplerState(i, D3DSAMP_MIPMAPLODBIAS, ps_r__tf_Mipbias));
		CHK_DX(HW.pDevice->SetSamplerState	( i, D3DSAMP_MINFILTER,	D3DTEXF_LINEAR 		));
		CHK_DX(HW.pDevice->SetSamplerState	( i, D3DSAMP_MAGFILTER,	D3DTEXF_LINEAR 		));
		CHK_DX(HW.pDevice->SetSamplerState	( i, D3DSAMP_MIPFILTER,	D3DTEXF_LINEAR		));
	}
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_DITHERENABLE,		TRUE				));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_COLORVERTEX,		TRUE				));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_ZENABLE,			TRUE				));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_SHADEMODE,			D3DSHADE_GOURAUD	));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_CULLMODE,			D3DCULL_CCW			));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_ALPHAFUNC,			D3DCMP_GREATER		));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_LOCALVIEWER,		TRUE				));

	CHK_DX(HW.pDevice->SetRenderState( D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_MATERIAL	));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_SPECULARMATERIALSOURCE,D3DMCS_MATERIAL	));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_MATERIAL	));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_EMISSIVEMATERIALSOURCE,D3DMCS_COLOR1	));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_MULTISAMPLEANTIALIAS,	FALSE			));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_NORMALIZENORMALS,		TRUE			));

	if (psDeviceFlags.test(rsWireframe))	{ CHK_DX(HW.pDevice->SetRenderState( D3DRS_FILLMODE,			D3DFILL_WIREFRAME	)); }
	else									{ CHK_DX(HW.pDevice->SetRenderState( D3DRS_FILLMODE,			D3DFILL_SOLID		)); }

	// ******************** Fog parameters
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGCOLOR,			0					));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_RANGEFOGENABLE,	FALSE				));
	if (HW.Caps.bTableFog)	{
		CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGTABLEMODE,	D3DFOG_LINEAR		));
		CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGVERTEXMODE,	D3DFOG_NONE			));
	} else {
		CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGTABLEMODE,	D3DFOG_NONE			));
		CHK_DX(HW.pDevice->SetRenderState( D3DRS_FOGVERTEXMODE,	D3DFOG_LINEAR		));
	}

#endif	//	USE_DX10
}

// Startup profiling counters (startup_profile.h) -- one set per render DLL.
u32		g_sh_compile_count	= 0;
u32		g_sh_compile_ms		= 0;
CTimer	g_sh_compile_timer;

void dxRenderDeviceRender::OnDeviceCreate(LPCSTR shName)
{
	// Signal everyone - device created
	RCache.OnDeviceCreate		();
	m_Gamma.Update				();
	Resources->OnDeviceCreate	(shName);
	startup_stamp				("  blenders parsed (shaders.xr)");
	::Render->create			();
	startup_stamp				("  renderer created");
	Msg							("* startup: shaders compiled: %u, %u ms in the compiler",
									g_sh_compile_count, g_sh_compile_ms);
	Device.Statistic->OnDeviceCreate	();

//#ifndef DEDICATED_SERVER
	if (!g_dedicated_server)
	{
		m_WireShader.create			("editor\\wire");
		m_SelectionShader.create	("editor\\selection");

		DUImpl.OnDeviceCreate			();
	}
//#endif
}

void dxRenderDeviceRender::Create( HWND hWnd, u32 &dwWidth, u32 &dwHeight, float &fWidth_2, float &fHeight_2, bool move_window)
{
	HW.CreateDevice		(hWnd, move_window);
#ifdef	USE_DX10
	dwWidth					= HW.m_ChainDesc.BufferDesc.Width;
	dwHeight				= HW.m_ChainDesc.BufferDesc.Height;
#else	//	USE_DX10
	dwWidth					= HW.DevPP.BackBufferWidth;
	dwHeight				= HW.DevPP.BackBufferHeight;
#endif	//	USE_DX10
	fWidth_2			= float(dwWidth/2)			;
	fHeight_2			= float(dwHeight/2)			;
	Resources			= xr_new<CResourceManager>		();
}

void dxRenderDeviceRender::SetupGPU( BOOL bForceGPU_SW, BOOL bForceGPU_NonPure, BOOL bForceGPU_REF)
{
	HW.Caps.bForceGPU_SW		= bForceGPU_SW;
	HW.Caps.bForceGPU_NonPure	= bForceGPU_NonPure;
	HW.Caps.bForceGPU_REF		= bForceGPU_REF;
}

void dxRenderDeviceRender::overdrawBegin()
{
#ifdef	USE_DX10
	//	TODO: DX10: Implement overdrawBegin
	VERIFY(!"dxRenderDeviceRender::overdrawBegin not implemented.");
#else	//	USE_DX10
	// Turn stenciling
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILENABLE,		TRUE			));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILFUNC,		D3DCMP_ALWAYS	));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILREF,		0				));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILMASK,		0x00000000		));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILWRITEMASK,	0xffffffff		));

	// Increment the stencil buffer for each pixel drawn
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILFAIL,		D3DSTENCILOP_KEEP		));
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILPASS,		D3DSTENCILOP_INCRSAT	));

	if (1==HW.Caps.SceneMode)		
	{ CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILZFAIL,	D3DSTENCILOP_KEEP		)); }	// Overdraw
	else 
	{ CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILZFAIL,	D3DSTENCILOP_INCRSAT	)); }	// ZB access
#endif	//	USE_DX10
}

void dxRenderDeviceRender::overdrawEnd()
{
#ifdef	USE_DX10
	//	TODO: DX10: Implement overdrawEnd
	VERIFY(!"dxRenderDeviceRender::overdrawBegin not implemented.");
#else	//	USE_DX10
	// Set up the stencil states
	CHK_DX	(HW.pDevice->SetRenderState( D3DRS_STENCILZFAIL,		D3DSTENCILOP_KEEP	));
	CHK_DX	(HW.pDevice->SetRenderState( D3DRS_STENCILFAIL,		D3DSTENCILOP_KEEP	));
	CHK_DX	(HW.pDevice->SetRenderState( D3DRS_STENCILPASS,		D3DSTENCILOP_KEEP	));
	CHK_DX	(HW.pDevice->SetRenderState( D3DRS_STENCILFUNC,		D3DCMP_EQUAL		));
	CHK_DX	(HW.pDevice->SetRenderState( D3DRS_STENCILMASK,		0xff				));

	// Set the background to black
	CHK_DX(HW.pDevice->Clear(0, 0, D3DCLEAR_TARGET, color_xrgb(255, 0, 0), 0, 0));

	// Draw a rectangle wherever the count equal I
	RCache.OnFrameEnd	();
	CHK_DX	(HW.pDevice->SetFVF( FVF::F_TL ));

	// Render gradients
	for (int I=0; I<12; I++ ) 
	{
		u32	_c	= I*256/13;
		u32 c = color_xrgb(_c, _c, _c);

		FVF::TL	pv[4];
		pv[0].set(float(0),			float(Device.dwHeight),	c,0,0);			
		pv[1].set(float(0),			float(0),			c,0,0);					
		pv[2].set(float(Device.dwWidth),	float(Device.dwHeight),	c,0,0);	
		pv[3].set(float(Device.dwWidth),	float(0),			c,0,0);

		CHK_DX(HW.pDevice->SetRenderState	( D3DRS_STENCILREF,		I	));
		CHK_DX(HW.pDevice->DrawPrimitiveUP	( D3DPT_TRIANGLESTRIP,	2,	pv, sizeof(FVF::TL) ));
	}
	CHK_DX(HW.pDevice->SetRenderState( D3DRS_STENCILENABLE,		FALSE ));
#endif	//	USE_DX10
}

void dxRenderDeviceRender::DeferredLoad(BOOL E)
{
	// Lazy texture upload. A CTexture starts out with no surface and gets one on the first draw
	// that binds it (CTexture::apply_load -> Load -> PostLoad). Stock code switches deferral OFF
	// once the level is in (Level_network_start_client.cpp), so from then on every texture a model
	// pulls in is uploaded whether or not anything ever draws it -- hidden addon bones, weapons
	// sitting in NPC inventories, LOD-only parts. Keeping deferral on makes those cost a header.
	if (!E && ps_r__texture_lazy)	return;
	Resources->DeferredLoad(E);
}

void dxRenderDeviceRender::ResourcesDeferredUpload()
{
	Resources->DeferredUpload();
}

void dxRenderDeviceRender::ResourcesDeferredUnload() {
	Resources->DeferredUnload();
}

void dxRenderDeviceRender::ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps)
{
	if (Resources)
		Resources->_GetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);
}

void dxRenderDeviceRender::ResourcesStoreNecessaryTextures()
{
	dxRenderDeviceRender::Instance().Resources->StoreNecessaryTextures();
}

void dxRenderDeviceRender::ResourcesDumpMemoryUsage()
{
	dxRenderDeviceRender::Instance().Resources->_DumpMemoryUsage();
}

dxRenderDeviceRender::DeviceState dxRenderDeviceRender::GetDeviceState()
{
	HW.Validate		();
#ifdef	USE_DX10
	//	TODO: DX10: Implement GetDeviceState
	//	TODO: DX10: Implement DXGI_PRESENT_TEST testing
	//VERIFY(!"dxRenderDeviceRender::overdrawBegin not implemented.");
#else	//	USE_DX10
	HRESULT	_hr		= HW.pDevice->TestCooperativeLevel();
	if (FAILED(_hr))
	{
		// If the device was lost, do not render until we get it back
		if		(D3DERR_DEVICELOST==_hr)
			return dsLost;

		// Check if the device is ready to be reset
		if		(D3DERR_DEVICENOTRESET==_hr)
			return dsNeedReset;
	}
#endif	//	USE_DX10

	return dsOK;
}

BOOL dxRenderDeviceRender::GetForceGPU_REF()
{
	return HW.Caps.bForceGPU_REF;
}

u32 dxRenderDeviceRender::GetCacheStatPolys()
{
	return RCache.stat.polys;
}

void dxRenderDeviceRender::Begin()
{
	syncMovieFrame = false;
#ifndef USE_DX10
	CHK_DX					(HW.pDevice->BeginScene());
#endif	//	USE_DX10
	RCache.OnFrameBegin		();
	RCache.set_CullMode		(CULL_CW);
	RCache.set_CullMode		(CULL_CCW);
	if (HW.Caps.SceneMode)	overdrawBegin	();
}

void dxRenderDeviceRender::Clear()
{
#ifdef	USE_DX10
	HW.pDevice->ClearDepthStencilView(RCache.get_ZB(), 
		D3D10_CLEAR_DEPTH|D3D10_CLEAR_STENCIL, 1.0f, 0);

	if (psDeviceFlags.test(rsClearBB))
	{
		FLOAT ColorRGBA[4] = {0.0f,0.0f,0.0f,0.0f};
		HW.pDevice->ClearRenderTargetView(RCache.get_RT(), ColorRGBA);
	}
#else	//	USE_DX10
	CHK_DX(HW.pDevice->Clear(0,0,
		D3DCLEAR_ZBUFFER|
		(psDeviceFlags.test(rsClearBB)?D3DCLEAR_TARGET:0)|
		(HW.Caps.bStencil?D3DCLEAR_STENCIL:0),
		color_xrgb(0, 0, 0), 1, 0
		));
#endif	//	USE_DX10
}

void DoAsyncScreenshot();

void dxRenderDeviceRender::End()
{
	VERIFY	(HW.pDevice);

	if (HW.Caps.SceneMode)	overdrawEnd();

	RCache.OnFrameEnd	();
	Memory.dbg_check		();

	DoAsyncScreenshot();

	// 3D PiP scope double-render: a "lens frame" was rendered world-only at the magnified scope FOV and
	// captured into $user$scope. Instead of SKIPPING Present for it (a skipped Present flickers on DXGI flip),
	// put the previous NORMAL frame back on the backbuffer so Present shows that and never flashes the zoom.
	// ...but FIRST take GS's second scope capture: on a lens frame the backbuffer still holds the magnified
	// world with this frame's UI drawn over it, and that -- not the world-only copy -- is what an electronic
	// optic samples ($user$scopeui). Must run BEFORE the bridge below overwrites the backbuffer.
	RImplementation.CaptureLensUIToRT();
	// ...and then the frame simply is not presented: it was rendered for the capture, not for the
	// screen, which keeps what it last got. Gunslinger does exactly this. Presenting the previous
	// frame instead (the bridge below) also works, but it counts as a shown frame everywhere Present
	// is counted -- and a lens frame is quick, so aiming appeared to RAISE the framerate.
	extern int ps_lens_skip_present;
	if (ps_lens_skip_present && g_pGamePersistent && g_pGamePersistent->m_bLensFrameNow)
		return;
	RImplementation.PresentBridgeLens();

#ifdef	USE_DX10
	HW.m_pSwapChain->Present((syncMovieFrame || psDeviceFlags.test(rsVSync)) ? 1 : 0, 0);
#else	//	USE_DX10
	CHK_DX				(HW.pDevice->EndScene());

	if (syncMovieFrame && HW.DevPP.PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE)
		movieVBlank.Wait(HW.DevPP.hDeviceWindow);
	else if (movieVBlank.monitor)
		movieVBlank.Reset();
	HW.pDevice->Present( NULL, NULL, NULL, NULL );
#endif	//	USE_DX10
	//HRESULT _hr		= HW.pDevice->Present( NULL, NULL, NULL, NULL );
	//if				(D3DERR_DEVICELOST==_hr)	return;			// we will handle this later
}

void dxRenderDeviceRender::ResourcesDestroyNecessaryTextures()
{
	Resources->DestroyNecessaryTextures();
}

void dxRenderDeviceRender::ClearTarget()
{
#ifdef	USE_DX10
	FLOAT ColorRGBA[4] = {0.0f,0.0f,0.0f,0.0f};
	HW.pDevice->ClearRenderTargetView(RCache.get_RT(), ColorRGBA);
#else	//	USE_DX10
	CHK_DX(HW.pDevice->Clear(0, 0, D3DCLEAR_TARGET, color_xrgb(0, 0, 0), 1, 0));
#endif	//	USE_DX10
}

void dxRenderDeviceRender::SetCacheXform(Fmatrix &mView, Fmatrix &mProject)
{
	RCache.set_xform_view(mView);
	RCache.set_xform_project(mProject);
}

bool dxRenderDeviceRender::HWSupportsShaderYUV2RGB()
{
	u32		v_dev	= CAP_VERSION(HW.Caps.raster_major, HW.Caps.raster_minor);
	u32		v_need	= CAP_VERSION(2,0);
	return (v_dev>=v_need);
}

void  dxRenderDeviceRender::OnAssetsChanged()
{
	Resources->m_textures_description.UnLoad();
	Resources->m_textures_description.Load();
}
