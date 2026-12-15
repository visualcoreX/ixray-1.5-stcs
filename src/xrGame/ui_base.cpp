#include "stdafx.h"
#include "ui_base.h"
#include "GamePersistent.h"
#include "UICursor.h"
#include "HUDManager.h"

CUICursor*	GetUICursor		()	{return UI()->GetUICursor();};
ui_core*	UI				()	{return GamePersistent().m_pUI_core;};
extern ENGINE_API Fvector2		g_current_font_scale;

void S2DVert::rotate_pt(const Fvector2& pivot, const float cosA, const float sinA, const float kx)
{
	Fvector2 t		= pt;
	t.sub			(pivot);
	pt.x			= t.x*cosA+t.y*sinA;
	pt.y			= t.y*cosA-t.x*sinA;
	pt.x			*= kx;
	pt.add			(pivot);
}
void C2DFrustum::CreateFromRect	(const Frect& rect)
{
	m_rect.set(float(rect.x1), float(rect.y1), float(rect.x2), float(rect.y2) );
	planes.resize	(4);
	planes[0].build	(rect.lt, Fvector2().set(-1, 0));
	planes[1].build	(rect.lt, Fvector2().set( 0,-1));
	planes[2].build	(rect.rb, Fvector2().set(+1, 0));
	planes[3].build	(rect.rb, Fvector2().set( 0,+1));
}

sPoly2D* C2DFrustum::ClipPoly	(sPoly2D& S, sPoly2D& D) const
{
	bool bFullTest		= false;
	for (u32 j=0; j<S.size(); j++)
	{
		if( !m_rect.in(S[j].pt) ) {
			bFullTest	= true;
			break		;
		}
	}

	sPoly2D*	src		= &D;
	sPoly2D*	dest	= &S;
	if(!bFullTest)		return dest;

	for (u32 i=0; i<planes.size(); i++)
	{
		// cache plane and swap lists
		const Fplane2 &P	= planes[i]	;
		std::swap			(src,dest)	;
		dest->clear			()			;

		// classify all points relative to plane #i
		float cls[UI_FRUSTUM_SAFE]	;
		for (u32 j=0; j<src->size(); j++) cls[j]=P.classify((*src)[j].pt);

		// clip everything to this plane
		cls[src->size()] = cls[0]	;
		src->push_back((*src)[0])	;
		Fvector2 dir_pt,dir_uv;		float denum,t;
		for (u32 j=0; j<src->size()-1; j++)	{
			if ((*src)[j].pt.similar((*src)[j+1].pt,EPS_S)) continue;
			if (negative(cls[j]))	{
				dest->push_back((*src)[j])	;
				if (positive(cls[j+1]))	{
					// segment intersects plane
					dir_pt.sub((*src)[j+1].pt,(*src)[j].pt);
					dir_uv.sub((*src)[j+1].uv,(*src)[j].uv);
					denum = P.n.dotproduct(dir_pt);
					if (denum!=0) {
						t = -cls[j]/denum	; //VERIFY(t<=1.f && t>=0);
						dest->last().pt.mad	((*src)[j].pt,dir_pt,t);
						dest->last().uv.mad	((*src)[j].uv,dir_uv,t);
						dest->inc();
					}
				}
			} else {
				// J - outside
				if (negative(cls[j+1]))	{
					// J+1  - inside
					// segment intersects plane
					dir_pt.sub((*src)[j+1].pt,(*src)[j].pt);
					dir_uv.sub((*src)[j+1].uv,(*src)[j].uv);
					denum = P.n.dotproduct(dir_pt);
					if (denum!=0)	{
						t = -cls[j]/denum	; //VERIFY(t<=1.f && t>=0);
						dest->last().pt.mad	((*src)[j].pt,dir_pt,t);
						dest->last().uv.mad	((*src)[j].uv,dir_uv,t);
						dest->inc();
					}
				}
			}
		}

		// here we end up with complete polygon in 'dest' which is inside plane #i
		if (dest->size()<3) return 0;
	}
	return dest;
}

// Preserve legacy scaling through 16:9, then grow the virtual area on both sides.
static const float UI_DESIGN_ASPECT = 16.0f/9.0f;

float ui_core::design_aspect_scale()
{
	const float h = float(Device.dwHeight);
	if (h <= 0.0f)								return 1.0f;
	const float a = float(Device.dwWidth) / h;
	if (a <= UI_DESIGN_ASPECT + 0.01f)			return 1.0f;
	return a / UI_DESIGN_ASPECT;
}

extern bool g_pda_rt_pass;
float g_hud_width = 1.f;

float ui_core::side_margin()
{
	// The physical PDA samples its own full render target.
	return g_pda_rt_pass ? 0.f : (design_aspect_scale() - 1.f) * (UI_BASE_WIDTH * 0.5f);
}

float ui_core::hud_margin()
{
	return side_margin() * g_hud_width;
}

float ui_core::horizontal_scale() const
{
	return m_current_scale->x / (g_pda_rt_pass ? 1.f : design_aspect_scale());
}

void ui_core::ClientToScreenSize(Fvector2& dest, float w, float h)
{
	if (m_currentPointType == IUIRender::pttLIT)
		dest.set(w, h);
	else
		dest.set(w * horizontal_scale(), ClientToScreenScaledY(h));
}

void ui_core::OnDeviceReset()
{
	m_scale_.set		( float(Device.dwWidth)/UI_BASE_WIDTH, float(Device.dwHeight)/UI_BASE_HEIGHT );

	m_2DFrustum.CreateFromRect	(Frect().set(	0.0f,
												0.0f,
												float(Device.dwWidth),
												float(Device.dwHeight)
												));
}

void ui_core::ClientToScreenScaled(Fvector2& dest, float left, float top)
{
	if(m_currentPointType!=IUIRender::pttLIT)
		dest.set(ClientToScreenScaledX(left),	ClientToScreenScaledY(top));
	else
		dest.set(left,top);
}

void ui_core::ClientToScreenScaled(Fvector2& src_and_dest)
{
	if(m_currentPointType!=IUIRender::pttLIT)
		src_and_dest.set(ClientToScreenScaledX(src_and_dest.x),	ClientToScreenScaledY(src_and_dest.y));
}

void ui_core::ClientToScreenScaledWidth(float& src_and_dest)
{
	if(m_currentPointType!=IUIRender::pttLIT)
		src_and_dest		/= (m_current_scale->x / design_aspect_scale());
}

void ui_core::ClientToScreenScaledHeight(float& src_and_dest)
{
	if(m_currentPointType!=IUIRender::pttLIT)
		src_and_dest		/= m_current_scale->y;
}

void ui_core::AlignPixel(float src_and_dest)
{
	if(m_currentPointType!=IUIRender::pttLIT)
		src_and_dest		= (float)iFloor(src_and_dest);
}

Frect ui_core::ScreenRect()
{
	const float margin = side_margin();
	Frect R={-margin, 0.0f, UI_BASE_WIDTH + margin, UI_BASE_HEIGHT};
	return R;
}

void ui_core::PushScissor(const Frect& r_tgt, bool overlapped)
{
	if(UI()->m_currentPointType==IUIRender::pttLIT)
		return;

//	return;
	Frect r_top			= ScreenRect();
	Frect result		= r_tgt;
	if (!m_Scissors.empty()&&!overlapped){
		r_top			= m_Scissors.top();
	}
	if (!result.intersection(r_top,r_tgt))
			result.set	(0.0f,0.0f,0.0f,0.0f);

	if (!(result.x1>=-side_margin()&&result.y1>=0&&result.x2<=UI_BASE_WIDTH+side_margin()&&result.y2<=UI_BASE_HEIGHT) )
	{
		Msg("! r_tgt [%.3f][%.3f][%.3f][%.3f]", r_tgt.x1, r_tgt.y1, r_tgt.x2, r_tgt.y2);
		Msg("! result [%.3f][%.3f][%.3f][%.3f]", result.x1, result.y1, result.x2, result.y2);
		VERIFY(result.x1>=-side_margin()&&result.y1>=0&&result.x2<=UI_BASE_WIDTH+side_margin()&&result.y2<=UI_BASE_HEIGHT);
	}
	m_Scissors.push		(result);

	result.lt.x 		= ClientToScreenScaledX(result.lt.x);
	result.lt.y 		= ClientToScreenScaledY(result.lt.y);
	result.rb.x 		= ClientToScreenScaledX(result.rb.x);
	result.rb.y 		= ClientToScreenScaledY(result.rb.y);

	Irect				r;
	r.x1 				= iFloor(result.x1);
	r.x2 				= iFloor(result.x2+0.5f);
	r.y1 				= iFloor(result.y1);
	r.y2 				= iFloor(result.y2+0.5f);
	UIRender->SetScissor(&r);
}

void ui_core::PopScissor()
{
	if(UI()->m_currentPointType==IUIRender::pttLIT)
		return;

//	return;
	VERIFY(!m_Scissors.empty());
	m_Scissors.pop		();
	
	if(m_Scissors.empty())
		UIRender->SetScissor(NULL);
	else{
		const Frect& top= m_Scissors.top();
		Irect tgt;
		tgt.lt.x 		= iFloor(ClientToScreenScaledX(top.lt.x));
		tgt.lt.y 		= iFloor(ClientToScreenScaledY(top.lt.y));
		tgt.rb.x 		= iFloor(ClientToScreenScaledX(top.rb.x));
		tgt.rb.y 		= iFloor(ClientToScreenScaledY(top.rb.y));

		UIRender->SetScissor(&tgt);
	}
}

ui_core::ui_core()
{
	if(!g_dedicated_server)
	{
		m_pUICursor					= xr_new<CUICursor>();
		m_pFontManager				= xr_new<CFontManager>();
	}else
	{
		m_pUICursor					= NULL;
		m_pFontManager				= NULL;
	}
	m_bPostprocess				= false;

	OnDeviceReset				();

	m_current_scale				= &m_scale_;
	g_current_font_scale.set	(1.0f,1.0f);
	m_currentPointType			= IUIRender::pttTL;
}

ui_core::~ui_core()
{
	xr_delete						(m_pFontManager);
	xr_delete						(m_pUICursor);
}

void ui_core::pp_start()
{
	m_bPostprocess		= true;

	m_pp_scale_.set	( float(::Render->getTarget()->get_width())/float(UI_BASE_WIDTH),	float(::Render->getTarget()->get_height())/float(UI_BASE_HEIGHT) );
	m_2DFrustumPP.CreateFromRect(Frect().set(	0.0f,
												0.0f,
												float(::Render->getTarget()->get_width()),
												float(::Render->getTarget()->get_height())
												));

	m_current_scale			= &m_pp_scale_;
	
	g_current_font_scale.set(	float(::Render->getTarget()->get_width())/float(Device.dwWidth),	
								float(::Render->getTarget()->get_height())/float(Device.dwHeight) );

}

void ui_core::pp_stop()
{
	m_bPostprocess			= false;
	m_current_scale			= &m_scale_;
	g_current_font_scale.set	(1.0f,1.0f);
}

void ui_core::RenderFont()
{
	Font()->Render();
}

bool ui_core::is_widescreen()
{
	return (Device.dwWidth)/float(Device.dwHeight) > (UI_BASE_WIDTH/UI_BASE_HEIGHT +0.01f);
}

float ui_core::get_current_kx() {
	float h = float(Device.dwHeight);
	float w = float(Device.dwWidth);
	float res = (h / w) * design_aspect_scale() / (UI_BASE_HEIGHT / UI_BASE_WIDTH);
	return res;
}

shared_str	ui_core::get_xml_name(LPCSTR fn)
{
	string_path				str;
	if(!is_widescreen()){
		xr_sprintf(str, "%s", fn);
		if ( NULL==strext(fn) ) strcat(str, ".xml");
	}else{

		string_path			str_;
		if ( strext(fn) )
		{
			xr_strcpy	(str, fn);
			*strext(str)	= 0;
			strcat	(str, "_16.xml");
		}else
			xr_sprintf				(str, "%s_16", fn);

		if(NULL==FS.exist(str_, "$game_config$", "ui\\" , str) )
		{
			xr_sprintf(str, "%s", fn);
			if ( NULL==strext(fn) ) strcat(str, ".xml");
		}
#ifdef DEBUG
		Msg("[16-9] get_xml_name for[%s] returns [%s]", fn, str);
#endif // #ifdef DEBUG
	}
	return str;
}
