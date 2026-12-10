#include "stdafx.h"
#include "dxUISequenceVideoItem.h"

dxUISequenceVideoItem::dxUISequenceVideoItem()
{
	m_texture = 0;
}

void dxUISequenceVideoItem::Copy(IUISequenceVideoItem&_in)
{
	*this = *((dxUISequenceVideoItem*)&_in);
}

void dxUISequenceVideoItem::CaptureTexture()
{
	m_texture = RCache.get_ActiveTexture(0);
}

bool dxUISequenceVideoItem::GetMp4Size(Fvector2& size)
{
	if (!m_texture || !m_texture->video_IsMp4()) return false;
	size.set(float(m_texture->get_Width()), float(m_texture->get_Height()));
	return true;
}
