#include "stdafx.h"
#include "uicustomitem.h"
#include "hudmanager.h"
#include "../Include/xrRender/UIRender.h"

CUICustomItem::CUICustomItem()
{    
	uAlign				= alNone;
	uFlags.zero			();
	iVisRect.set		(0,0,0,0);
	iOriginalRect.set	(0,0,0,0);
	iHeadingPivot.set	(0,0); 
	iHeadingOffset.set	(0,0);
}
//--------------------------------------------------------------------

CUICustomItem::~CUICustomItem()
{
}

void CUICustomItem::Render(const Fvector2& pos, u32 color, 
						   float x1, float y1, float x2, float y2)
{
	Fvector2		ts;
	UIRender->GetActiveTextureResolution(ts);

	if ( !uFlags.test(flValidRect) )
	{
		SetRect		(0,0,ts.x,ts.y);
	}
	if ( !uFlags.test(flValidOriginalRect) )
	{
		iOriginalRect.set(0,0,ts.x,ts.y);
		uFlags.set(flValidOriginalRect,TRUE);
	}

	Fvector2 LTp,RBp;
	Fvector2 LTt,RBt;
	//���������� �� ������ � ��������
	UI()->ClientToScreenScaled	(LTp, x1,y1);
	LTp.add						(pos);

	UI()->ClientToScreenScaled	(RBp, x2,y2);
	RBp.add						(pos);

	if (UI()->m_currentPointType != IUIRender::pttLIT)
	{
		// Adjacent quads round the same screen-space edge, regardless of their origins.
		// Ignore rounding error from scaling and adding the origin separately.
		constexpr float edgeEpsilon = 1.0f / 1024.0f;
		LTp.set(float(iFloor(LTp.x + edgeEpsilon)), float(iFloor(LTp.y + edgeEpsilon)));
		RBp.set(float(iFloor(RBp.x + edgeEpsilon)), float(iFloor(RBp.y + edgeEpsilon)));
	}

	//���������� ����������
	LTt.set			( iOriginalRect.x1/ts.x, iOriginalRect.y1/ts.y);
	RBt.set			( iOriginalRect.x2/ts.x, iOriginalRect.y2/ts.y);

	// Clip in viewport coordinates, then apply the pretransformed vertex offset.
	float offset	= -0.5f;
	if(UI()->m_currentPointType==IUIRender::pttLIT)
		offset		= 0.0f;
	// clip poly
	sPoly2D			S; 
	S.resize		(4);
	S[0].set		(LTp.x,	LTp.y,	LTt.x,	LTt.y);	// LT
	S[1].set		(RBp.x,	LTp.y,	RBt.x,	LTt.y);	// RT
	S[2].set		(RBp.x,	RBp.y,	RBt.x,	RBt.y);	// RB
	S[3].set		(LTp.x,	RBp.y,	LTt.x,	RBt.y);	// LB
	
	sPoly2D D;
	sPoly2D* R		= NULL;

	if(UI()->m_currentPointType!=IUIRender::pttLIT)
		R			= UI()->ScreenFrustum().ClipPoly(S,D);
	else
		R			= &S;

	if (R && R->size())
	{
		for (u32 k=0; k<R->size()-2; ++k)
		{
			UIRender->PushPoint((*R)[0+0].pt.x + offset, (*R)[0+0].pt.y + offset,	0, color, (*R)[0+0].uv.x, (*R)[0+0].uv.y);
			UIRender->PushPoint((*R)[k+1].pt.x + offset, (*R)[k+1].pt.y + offset,	0, color, (*R)[k+1].uv.x, (*R)[k+1].uv.y);
			UIRender->PushPoint((*R)[k+2].pt.x + offset, (*R)[k+2].pt.y + offset,	0, color, (*R)[k+2].uv.x, (*R)[k+2].uv.y);
		}
	}
}
//--------------------------------------------------------------------
void CUICustomItem::Render(const Fvector2& pos, u32 color)
{
	Render(pos,color,iVisRect.x1,iVisRect.y1,iVisRect.x2,iVisRect.y2);
}
//--------------------------------------------------------------------

void CUICustomItem::Render(const Fvector2& pos_ns, u32 color, float angle)
{
	Fvector2		ts;
	Fvector2		hp;

	UIRender->GetActiveTextureResolution(ts);
	hp.set			(0.5f/ts.x,0.5f/ts.y);

	if ( !uFlags.test(flValidRect) )	
		SetRect		(0,0,ts.x,ts.y);

	if (!uFlags.test(flValidOriginalRect) )
	{
		iOriginalRect.set(0,0,ts.x,ts.y);
		uFlags.set(flValidOriginalRect,TRUE);
	}

	Fvector2							pivot,offset,SZ;
	SZ.set								(iVisRect.rb);


	float cosA							= _cos(angle);
	float sinA							= _sin(angle);

	// Rotation
	if( !uFlags.test(flValidHeadingPivot) )	
		pivot.set(iVisRect.x2/2.f, iVisRect.y2/2.f);
	else								
		pivot.set(iHeadingPivot.x, iHeadingPivot.y);

	pivot.set							(pivot);
	offset.set							(pos_ns);

	offset.add							(iHeadingOffset);

	Fvector2							LTt,RBt;
	LTt.set								(iOriginalRect.x1/ts.x+hp.x, iOriginalRect.y1/ts.y+hp.y);
	RBt.set								(iOriginalRect.x2/ts.x+hp.x, iOriginalRect.y2/ts.y+hp.y);

	// Rotation happens in 1024x768 UI space, which is then stretched to the screen by
	// (W/1024, H/768) -- a non-uniform scale on anything that is not 4:3. Squeezing x by
	// kx = (H/768)/(W/1024) beforehand makes the two axes land on the same screen scale, so
	// the quad turns rigidly instead of shearing. The old hardcoded 0.8333 is that value for
	// 16:10 only; on 16:9 the correct one is 0.75.
	// gwr_pda_map_kx() is 1.0 everywhere except while the 3D PDA screen is being captured,
	// where the model shows the picture at its own proportion and the monitor correction has
	// to be walked back -- same factor the non-rotated map spots get in CUILevelMap::Draw.
	extern float gwr_pda_map_kx();
	float kx =	UI()->get_current_kx() * gwr_pda_map_kx();

	// clip poly
	sPoly2D								S; 
	S.resize							(4);
	// LT
	S[0].set		(0.f,0.f,LTt.x,LTt.y);
	S[0].rotate_pt	(pivot,cosA,sinA,kx);
	S[0].pt.add		(offset);

	// RT
	S[1].set		(SZ.x,0.f,RBt.x,LTt.y);
	S[1].rotate_pt	(pivot,cosA,sinA,kx);
	S[1].pt.add		(offset);
	// RB
	S[2].set		(SZ.x,SZ.y,RBt.x,RBt.y);
	S[2].rotate_pt	(pivot,cosA,sinA,kx);
	S[2].pt.add		(offset);
	// LB
	S[3].set		(0.f,SZ.y,LTt.x,RBt.y);
	S[3].rotate_pt	(pivot,cosA,sinA,kx);
	S[3].pt.add		(offset);

	for(int i=0; i<4;++i)
		UI()->ClientToScreenScaled		(S[i].pt);

	sPoly2D D;
	sPoly2D* R		= UI()->ScreenFrustum().ClipPoly(S,D);
	if (R&&R->size()){
		for (u32 k=0; k<R->size()-2; k++)
		{
			UIRender->PushPoint((*R)[0+0].pt.x, (*R)[0+0].pt.y,	0, color, (*R)[0+0].uv.x, (*R)[0+0].uv.y);
			UIRender->PushPoint((*R)[k+1].pt.x, (*R)[k+1].pt.y,	0, color, (*R)[k+1].uv.x, (*R)[k+1].uv.y);
			UIRender->PushPoint((*R)[k+2].pt.x, (*R)[k+2].pt.y,	0, color, (*R)[k+2].uv.x, (*R)[k+2].uv.y);
		}
	}
/*  this is tri-fan drawing
	if (R&&R->size())
		for (u32 k=0; k<R->size(); k++)
		{
			UIRender->PushPoint((*R)[k].pt.x, (*R)[k].pt.y,	0, color, (*R)[k].uv.x, (*R)[k].uv.y);
		}
*/
}

Frect CUICustomItem::GetOriginalRect() const
{
	return iOriginalRect;
}

void CUICustomItem::SetOriginalRect(float x, float y, float width, float height)
{
	iOriginalRect.set(x,y,x+width,y+height); 
	uFlags.set(flValidOriginalRect, TRUE); 
}

void CUICustomItem::ResetHeadingPivot()
{
	uFlags.set(flValidHeadingPivot, FALSE); 
	uFlags.set(flFixedLTWhileHeading,FALSE);
}

void CUICustomItem::SetHeadingPivot(const Fvector2& p, const Fvector2& offset, bool fixedLT)		
{
	iHeadingPivot=p; 
	iHeadingOffset=offset; 
	uFlags.set(flValidHeadingPivot, TRUE); 
	if(fixedLT)
		uFlags.set(flFixedLTWhileHeading,TRUE);
	else
		uFlags.set(flFixedLTWhileHeading,FALSE);
}
