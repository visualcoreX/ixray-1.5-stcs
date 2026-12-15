#include "stdafx.h"
#include "uicursor.h"

#include "../xrEngine/CustomHUD.h"
#include "UI.h"
#include "HUDManager.h"
#include "ui/UIStatic.h"
#include "../xrEngine/borderless_display.h"

constexpr auto C_DEFAULT = color_xrgb(0xff, 0xff, 0xff);

CUICursor::CUICursor()
:m_static(NULL)
{    
	bVisible				= false;
	vPos.set				(0.f,0.f);
	InitInternal			();
	Device.seqRender.Add	(this,2);
}
//--------------------------------------------------------------------
CUICursor::~CUICursor	()
{
	xr_delete				(m_static);
	Device.seqRender.Remove	(this);
}

void CUICursor::OnScreenRatioChanged()
{
	xr_delete					(m_static);
	InitInternal				();
}

void CUICursor::InitInternal()
{
	m_static					= xr_new<CUIStatic>();
	m_static->InitTextureEx		("ui\\ui_ani_cursor", "hud\\cursor");
	Frect						rect;
	rect.set					(0.0f,0.0f,40.0f,40.0f);
	m_static->SetOriginalRect	(rect);
	Fvector2					sz;
	sz.set						(rect.rb);
	if(UI()->is_widescreen())
		sz.x					/= 1.2f;

	m_static->SetWndSize		(sz);
	m_static->SetStretchTexture	(true);
}

//--------------------------------------------------------------------
u32 last_render_frame = 0;
extern bool g_pda_rt_pass;			// true only while the PDA window is drawn into $user$ui
extern bool gwr_pda_owns_cursor();		// the 3D PDA window is open -> the cursor lives on its screen

void CUICursor::OnRender	()
{
	if( !IsVisible() ) return;
	// 3D PDA: the cursor is already drawn into the PDA's screen texture; drawing it again in the
	// normal pass is what put a second cursor over the whole viewport.
	if( !g_pda_rt_pass && gwr_pda_owns_cursor() ) return;
#ifdef DEBUG
	VERIFY(last_render_frame != Device.dwFrame);
	last_render_frame = Device.dwFrame;

	if(bDebug)
	{
	CGameFont* F		= UI()->Font()->pFontDI;
	F->SetAligment		(CGameFont::alCenter);
	F->SetHeightI		(0.02f);
	F->OutSetI			(0.f,-0.9f);
	F->SetColor			(0xffffffff);
	Fvector2			pt = GetCursorPosition();
	F->OutNext			("%f-%f",pt.x, pt.y);
	}
#endif

	m_static->SetWndPos	(vPos);
	m_static->Update	();
	m_static->Draw		();
}

Fvector2 CUICursor::GetCursorPosition()
{
	return  vPos;
}

Fvector2 CUICursor::GetCursorPositionDelta()
{
	Fvector2 res_delta;

	res_delta.x = vPos.x - vPrevPos.x;
	res_delta.y = vPos.y - vPrevPos.y;
	return res_delta;
}

void CUICursor::UpdateCursorPosition()
{

	POINT		p;
	BOOL r		= GetCursorPos(&p);
	R_ASSERT	(r);

	vPrevPos = vPos;

	// Across the rectangle the picture really occupies, not across the back buffer: the two are
	// in different units whenever the window is stretched, sits away from the corner of the
	// screen, or Windows scales the mode (DSR / DLDSR) -- see pointer_screen_rect.
	RECT		rc;
	if (pointer_screen_rect(rc))
	{
		vPos.x		= float(p.x - rc.left) * (UI_BASE_WIDTH /float(rc.right  - rc.left));
		vPos.y		= float(p.y - rc.top ) * (UI_BASE_HEIGHT/float(rc.bottom - rc.top ));
	}
	else
	{
		vPos.x		= (float)p.x * (UI_BASE_WIDTH/(float)Device.dwWidth);
		vPos.y		= (float)p.y * (UI_BASE_HEIGHT/(float)Device.dwHeight);
	}
	// Clamp in normalized window coordinates before expanding into the side margins.
	clamp			(vPos.x, 0.f, UI_BASE_WIDTH);
	if (!gwr_pda_owns_cursor())
		vPos.x = (vPos.x - 512.f) * ui_core::design_aspect_scale() + 512.f;
	clamp			(vPos.y, 0.f, UI_BASE_HEIGHT);
}

void CUICursor::SetUICursorPosition(Fvector2 pos)
{
	vPos		= pos;
	const float clientX = gwr_pda_owns_cursor() ? pos.x :
		(pos.x - 512.f) / ui_core::design_aspect_scale() + 512.f;
	POINT		p;
	RECT		rc;
	if (pointer_screen_rect(rc))
	{
		p.x		= rc.left + iFloor(clientX * float(rc.right  - rc.left) / UI_BASE_WIDTH );
		p.y		= rc.top  + iFloor(vPos.y * float(rc.bottom - rc.top ) / UI_BASE_HEIGHT);
	}
	else
	{
		p.x		= iFloor(clientX / (UI_BASE_WIDTH/(float)Device.dwWidth));
		p.y		= iFloor(vPos.y / (UI_BASE_HEIGHT/(float)Device.dwHeight));
	}

	SetCursorPos(p.x, p.y);
}
