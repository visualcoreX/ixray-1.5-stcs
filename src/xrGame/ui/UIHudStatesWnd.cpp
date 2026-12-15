#include "stdafx.h"
#include "UIHudStatesWnd.h"
#include "../../Include/xrRender/UIRender.h"
#include "../../Include/xrRender/UIShader.h"

#include "../Actor.h"
#include "../ActorCondition.h"
#include "../CustomOutfit.h"
#include "../inventory.h"
#include "../RadioactiveZone.h"

#include "UIStatic.h"
#include "UICellCustomItems.h"	// GWR_AttachIconLayers: layered weapon icon
#include "../Weapon.h"
#include "UIProgressBar.h"
#include "UIProgressShape.h"
#include "UIXmlInit.h"
#include "UIHelper.h"
#include "ui_arrow.h"
#include "UIInventoryUtilities.h"
#include "../HUDManager.h"
#include "IXRayGameConstants.h"

static const u32 c_white = color_rgba(255, 255, 255, 255);
static const u32 c_green = color_rgba(0, 255, 0, 255);
static const u32 c_yellow = color_rgba(255, 255, 0, 255);
static const u32 c_red = color_rgba(255, 0, 0, 255);

// a lowered weapon's ammo panel: the count in its own colour, dimmed (RGB times this); the icon dimmed
static const float c_lowered_text_dim = 0.5f;
static const u32 c_lowered_icon = color_rgba(120, 120, 120, 170);

static u32 lerp_color(u32 a, u32 b, float k)
{
	auto ch = [k](u32 x, u32 y) { return u32(iFloor(float(x) + (float(y) - float(x)) * k + 0.5f)); };
	return color_rgba(ch(color_get_R(a), color_get_R(b)), ch(color_get_G(a), color_get_G(b)),
					  ch(color_get_B(a), color_get_B(b)), ch(color_get_A(a), color_get_A(b)));
}

CUIHudStatesWnd::CUIHudStatesWnd()
{
	m_last_time = Device.dwTimeGlobal;
	m_radia_self         = 0.0f;
	m_warn_row_left      = UI_BASE_WIDTH;
	m_radia_hit          = 0.0f;
	m_lanim_name         = NULL;
//	m_actor_radia_factor = 0.0f;

	for ( int i = 0; i < ALife::infl_max_count; ++i )
	{
		m_zone_cur_power[i] = 0.0f;
//--		m_zone_max_power[i] = 1.0f;
		m_zone_feel_radius[i] = 1.0f;
	}
	m_zone_hit_type[ALife::infl_rad ] = ALife::eHitTypeRadiation;
	m_zone_hit_type[ALife::infl_fire] = ALife::eHitTypeBurn;
	m_zone_hit_type[ALife::infl_acid] = ALife::eHitTypeChemicalBurn;
	m_zone_hit_type[ALife::infl_psi ] = ALife::eHitTypeTelepatic;
	m_zone_hit_type[ALife::infl_electra] = ALife::eHitTypeShock;

	m_zone_feel_radius_max = 0.0f;

	m_wpn_lowered          = nullptr;
	m_ammo_text_color      = 0;
	m_lowered_look         = 0.f;
	
//-	Load_section();
}

CUIHudStatesWnd::~CUIHudStatesWnd()
{
}

void CUIHudStatesWnd::reset_ui()
{
	if ( g_pGameLevel )
	{
		Level().hud_zones_list->clear();
	}
}

ALife::EInfluenceType CUIHudStatesWnd::get_indik_type( ALife::EHitType hit_type )
{
	ALife::EInfluenceType iz_type = ALife::infl_max_count;
	switch( hit_type )
	{
	case ALife::eHitTypeRadiation:		iz_type = ALife::infl_rad;		break;
	case ALife::eHitTypeBurn:			iz_type = ALife::infl_fire;		break;
	case ALife::eHitTypeChemicalBurn:	iz_type = ALife::infl_acid;		break;
	case ALife::eHitTypeTelepatic:		iz_type = ALife::infl_psi;		break;
	case ALife::eHitTypeShock:			iz_type = ALife::infl_electra;	break;// it hasnt CStatic

	case ALife::eHitTypeStrike:
	case ALife::eHitTypeWound:
	case ALife::eHitTypeExplosion:
	case ALife::eHitTypeFireWound:
	case ALife::eHitTypeWound_2:
	case ALife::eHitTypePhysicStrike:
		return ALife::infl_max_count;
	default:
		NODEFAULT;
	}
	return iz_type;
}

// Pitch in height-based units. Reserve the seventh slot for temporary intoxication.
float hud_indicator_pitch()
{
	// Both 2560x1080 and 3440x1440 are sold as 21:9. Keep the 0.2
	// switch for both, then preserve the 3440x1440 gap on wider displays.
	const float referenceMargin = UI_BASE_WIDTH * 0.5f * (3440.f / 1440.f / (16.f / 9.f) - 1.f);
	const float margin = ui_core::side_margin();
	const float space = margin - ui_core::hud_margin();
	if (space + 0.0001f < 0.8f * _min(margin, referenceMargin)) return 0.f;
	return _min(30.f, space / (7.f * 0.75f));
}

// Keep the artwork upright. Convert horizontal dimensions to the 16:9 UI canvas.
void place_hud_indicator(CUIStatic* item, int slot, bool glyph, float pitch)
{
	const float size = (glyph ? 22.f : 28.f) * pitch / 30.f;
	const float cx = UI_BASE_WIDTH + ui_core::hud_margin() + (slot + 0.5f) * pitch * 0.75f;
	const float cy = UI_BASE_HEIGHT - 20.f * pitch / 30.f;
	Fvector2 origin = {};
	if (item->GetParent()) item->GetParent()->GetAbsolutePos(origin);
	item->SetWndSize(Fvector2().set(size * 0.75f, size));
	item->SetWndPos(Fvector2().set(cx - origin.x - size * 0.375f, cy - origin.y - size * 0.5f));
}

void CUIHudStatesWnd::Draw()
{
	// The original vertical rail only looks complete against the screen edge.
	if (ui_core::side_margin() - ui_core::hud_margin() <= EPS_S)
	{
		inherited::Draw();
		return;
	}

	const float pitch = hud_indicator_pitch();
	m_back_v->SetCustomDraw(true);
	if (pitch > 0.f)
	{
		// Tuck the horizontal rail under the gauge.
		const Frect rail = m_back_v->GetWndRect();
		const float thickness = 23.f * pitch / 30.f;
		const float overlap = 22.f;
		const float length = 7.f * pitch + overlap;
		const float cx = GetWidth() + (length * 0.5f - overlap) * 0.75f;
		const float cy = GetHeight() - thickness * 0.5f;
		m_back_v->SetWndSize(Fvector2().set(thickness, length));
		m_back_v->SetWndPos(Fvector2().set(cx - thickness * 0.5f, cy - length * 0.5f));
		m_back_v->EnableHeading(true);
		m_back_v->SetHeading(-PI_DIV_2);
		m_back_v->Draw();
		m_back_v->EnableHeading(false);
		m_back_v->SetHeading(0.f);
		m_back_v->SetWndRect(rail);
	}

	// Trace the gauge silhouette in the original 266 x 121 atlas region.
	// Below the cable, omit the 8-texel upright until it meets the curved rim.
	m_back->SetCustomDraw(true);
	Frect body;
	m_back->GetAbsoluteRect(body);
	UI()->ClientToScreenScaled(body.lt);
	UI()->ClientToScreenScaled(body.rb);
	const Frect uv = m_back->GetOriginalRect();
	UIRender->SetShader(*m_back->GetShader());
	Fvector2 atlas;
	UIRender->GetActiveTextureResolution(atlas);
	UIRender->StartPrimitive(7 * 6, IUIRender::ptTriList, UI()->m_currentPointType);
	auto vertex = [&](float x, float y)
	{
		const float u = x / 266.f;
		const float v = y / 121.f;
		UIRender->PushPoint(body.x1 + u * body.width() - 0.5f, body.y1 + v * body.height() - 0.5f,
			0, m_back->GetColor(), (uv.x1 + u * uv.width()) / atlas.x, (uv.y1 + v * uv.height()) / atlas.y);
	};
	auto band = [&](float top, float bottom, float upperRight, float lowerRight)
	{
		vertex(0, top); vertex(upperRight, top); vertex(lowerRight, bottom);
		vertex(0, top); vertex(lowerRight, bottom); vertex(0, bottom);
	};
	band(0, 13, 244, 244);
	// Round the shoulder from the cable into the sloping rim.
	band(13, 16, 244, 248);
	band(16, 21, 248, 252);
	band(21, 26, 252, 255);
	band(26, 32, 255, 258);
	band(32, 56, 258, 266);
	band(56, 121, 266, 266);
	UIRender->FlushPrimitive();

	// Keep the vertical icons in their XML positions until the row takes over.
	if (pitch <= 0.f)
	{
		inherited::Draw();
		m_back_v->SetCustomDraw(false);
		m_back->SetCustomDraw(false);
		return;
	}

	CUIStatic* parts[] = {
		m_resist_back[ALife::infl_rad], m_indik[ALife::infl_rad],
		m_resist_back[ALife::infl_fire], m_indik[ALife::infl_fire],
		m_resist_back[ALife::infl_acid], m_indik[ALife::infl_acid],
		m_resist_back[ALife::infl_psi], m_indik[ALife::infl_psi],
		m_resist_back_starvation, m_ind_starvation};
	Frect saved[sizeof(parts) / sizeof(parts[0])];
	int index = 0;
	for (auto part : parts)
	{
		saved[index] = part->GetWndRect();
		place_hud_indicator(part, index / 2, index % 2 == 1, pitch);
		++index;
	}
	inherited::Draw();
	m_back_v->SetCustomDraw(false);
	m_back->SetCustomDraw(false);
	index = 0;
	for (auto part : parts)
		part->SetWndRect(saved[index++]);
}

void CUIHudStatesWnd::InitFromXml( CUIXml& xml, LPCSTR path )
{
	CUIXmlInit::InitWindow( xml, path, 0, this );
	XML_NODE* stored_root = xml.GetLocalRoot();
	
	XML_NODE* new_root = xml.NavigateToNode( path, 0 );
	xml.SetLocalRoot( new_root );

	m_back            = UIHelper::CreateStatic( xml, "back", this );
	m_back_v          = UIHelper::CreateStatic( xml, "back_v", this );
	m_static_armor    = UIHelper::CreateStatic( xml, "static_armor", this );
	
	m_resist_back[ALife::infl_rad]  = UIHelper::CreateStatic( xml, "resist_back_rad", this );
	m_resist_back[ALife::infl_fire] = UIHelper::CreateStatic( xml, "resist_back_fire", this );
	m_resist_back[ALife::infl_acid] = UIHelper::CreateStatic( xml, "resist_back_acid", this );
	m_resist_back[ALife::infl_psi]  = UIHelper::CreateStatic( xml, "resist_back_psi", this );
	m_resist_back_starvation = UIHelper::CreateStatic(xml, "resist_back_starvation", this);
	// electra = no has CStatic!!

	m_indik[ALife::infl_rad]  = UIHelper::CreateStatic( xml, "indik_rad", this );
	m_indik[ALife::infl_fire] = UIHelper::CreateStatic( xml, "indik_fire", this );
	m_indik[ALife::infl_acid] = UIHelper::CreateStatic( xml, "indik_acid", this );
	m_indik[ALife::infl_psi]  = UIHelper::CreateStatic( xml, "indik_psi", this );
	m_ind_starvation = UIHelper::CreateStatic(xml, "indicator_starvation", this);

	m_lanim_name._set( xml.ReadAttrib( "indik_rad", 0, "light_anim", "" ) );

	m_ui_weapon_sign_ammo = UIHelper::CreateStatic( xml, "static_ammo", this );
	//m_ui_weapon_sign_ammo->SetEllipsis( CUIStatic::eepEnd, 2 );
	
	m_ui_weapon_icon = UIHelper::CreateStatic( xml, "static_wpn_icon", this );
	m_ui_weapon_icon->SetShader( InventoryUtilities::GetEquipmentIconsShader() );
	m_ui_weapon_icon->Enable( false );
	m_ui_weapon_icon_rect = m_ui_weapon_icon->GetWndRect();
	m_ui_weapon_icon_scale = xml.ReadAttribFlt("static_wpn_icon", 0, "scale", 1.f);

	m_fire_mode = UIHelper::CreateStatic( xml, "static_fire_mode", this );
	m_ammo_text_color      = m_ui_weapon_sign_ammo->GetTextColor();
	m_lowered_look         = 0.f;
	
	m_ui_health_bar   = UIHelper::CreateProgressBar( xml, "progress_bar_health", this );
	m_ui_armor_bar    = UIHelper::CreateProgressBar( xml, "progress_bar_armor", this );

	m_progress_self = xr_new<CUIProgressShape>();
	m_progress_self->SetAutoDelete(true);
	AttachChild( m_progress_self );
	CUIXmlInit::InitProgressShape( xml, "progress", 0, m_progress_self );

	m_arrow				= xr_new<UI_Arrow>();
	m_arrow_shadow		= xr_new<UI_Arrow>();

	m_arrow->init_from_xml( xml, "arrow", this );
	m_arrow_shadow->init_from_xml( xml, "arrow_shadow", this );

	m_back_over_arrow = UIHelper::CreateStatic( xml, "back_over_arrow", this );

	m_ui_stamina_bar  = UIHelper::CreateProgressBar( xml, "progress_bar_stamina", this );

	m_bleeding = UIHelper::CreateStatic( xml, "bleeding", this );
	m_bleeding->Show( false );

	// last: drawn over the ammo panel
	m_wpn_lowered = xml.NavigateToNode( "static_wpn_lowered", 0 ) ? UIHelper::CreateStatic( xml, "static_wpn_lowered", this ) : nullptr;
	if ( m_wpn_lowered )
		m_wpn_lowered->Show( false );

	for ( int i = 0; i < it_max; ++i )
	{
		m_cur_state_LA[i] = true;
		SwitchLA( false, (ALife::EInfluenceType)i );
	}
	
	xml.SetLocalRoot( stored_root );
}

void CUIHudStatesWnd::on_connected()
{
	Load_section();
}

void CUIHudStatesWnd::Load_section()
{
	VERIFY( g_pGameLevel );
	if ( !Level().hud_zones_list )
	{
		Level().create_hud_zones_list();
		VERIFY( Level().hud_zones_list );
	}
	
//	m_actor_radia_factor = pSettings->r_float( "radiation_zone_detector", "actor_radia_factor" );
	Level().hud_zones_list->load( "all_zone_detector", "zone" );

	Load_section_type( ALife::infl_rad,     "radiation_zone_detector" );
	Load_section_type( ALife::infl_fire,    "fire_zone_detector" );
	Load_section_type( ALife::infl_acid,    "acid_zone_detector" );
	Load_section_type( ALife::infl_psi,     "psi_zone_detector" );
	Load_section_type( ALife::infl_electra, "electra_zone_detector" );	//no uistatic
}

void CUIHudStatesWnd::Load_section_type( ALife::EInfluenceType type, LPCSTR section )
{
	/*m_zone_max_power[type] = pSettings->r_float( section, "max_power" );
	if ( m_zone_max_power[type] <= 0.0f )
	{
		m_zone_max_power[type] = 1.0f;
	}*/
	m_zone_feel_radius[type] = pSettings->r_float( section, "zone_radius" );
	if ( m_zone_feel_radius[type] <= 0.0f )
	{
		m_zone_feel_radius[type] = 1.0f;
	}
	if ( m_zone_feel_radius_max < m_zone_feel_radius[type] )
	{
		m_zone_feel_radius_max = m_zone_feel_radius[type];
	}
	m_zone_threshold[type] = pSettings->r_float( section, "threshold" );
}

void CUIHudStatesWnd::Update()
{
	CActor* actor = smart_cast<CActor*>( Level().CurrentViewEntity() );
	if ( !actor )
	{
		return;
	}
	/*if ( Device.dwTimeGlobal - m_last_time > 50 )
	{
		m_last_time = Device.dwTimeGlobal;
	}
	*/
	UpdateHealth( actor );
	UpdateActiveItemInfo( actor );
	UpdateIndicators( actor );
	
	UpdateZones();

	inherited::Update();
}

// Playing with the interface off should not mean playing blind to a radiation field or to starving:
// an indicator that has left its idle white is a warning, and a warning is exactly the thing worth
// breaking the empty screen for. So the colours keep being computed here (nothing else updates this
// window while the hud is down) and DrawWarningsOnly puts the loud ones back on screen. The health,
// stamina and weapon parts of the column deliberately stay hidden -- they say nothing on their own.
void CUIHudStatesWnd::UpdateWarningsOnly()
{
	CActor* actor = smart_cast<CActor*>( Level().CurrentViewEntity() );
	if ( !actor )		return;

	UpdateIndicators	( actor );
	UpdateZones			();
}

void CUIHudStatesWnd::DrawWarningsOnly()
{
	// Gather the ones that are actually saying something. A red indicator blinks through a light
	// animation, so its colour is never plain white either -- the white test catches only the quiet.
	CUIStatic*	plate[ALife::infl_max_count + 1];
	CUIStatic*	glyph[ALife::infl_max_count + 1];
	int			cnt = 0;

	for ( int i = ALife::infl_rad; i <= ALife::infl_psi; ++i )
	{
		if ( !m_indik[i] || m_indik[i]->GetColor() == c_white )		continue;
		plate[cnt] = m_resist_back[i];
		glyph[cnt] = m_indik[i];
		++cnt;
	}
	if ( m_ind_starvation && m_ind_starvation->GetColor() != c_white )
	{
		plate[cnt] = m_resist_back_starvation;
		glyph[cnt] = m_ind_starvation;
		++cnt;
	}
	const float	margin	= 14.0f;		// from both screen edges, in the 1024x768 ui space
	const float	gap		= 4.0f;			// between neighbours

	m_warn_row_left = UI_BASE_WIDTH + ui_core::hud_margin() - margin;	// nothing drawn -> the row is empty, start at the edge
	if ( !cnt )		return;

	// Laid out in a ROW along the bottom-right corner rather than in the column's usual vertical
	// stack: with the interface off there is no column for them to belong to, and a short row tucked
	// into the corner reads as a warning strip instead of the leftovers of a hud. The icons are only
	// moved for this draw and put straight back, so the normal column is untouched if the interface
	// comes back on.
	Fvector2 parent;
	GetAbsolutePos	(parent);

	Fvector2	saved_plate[ALife::infl_max_count + 1];
	Fvector2	saved_glyph[ALife::infl_max_count + 1];

	float x = UI_BASE_WIDTH + ui_core::hud_margin() - margin;
	for ( int i = cnt - 1; i >= 0; --i )	// filled right to left, so the order stays left to right
	{
		CUIStatic* g = glyph[i];
		CUIStatic* p = plate[i];
		CUIStatic* anchor = p ? p : g;		// the plate is the bigger of the two; align by it

		x -= anchor->GetWidth();

		saved_glyph[i] = g->GetWndPos();
		if ( p )	saved_plate[i] = p->GetWndPos();

		// where the anchor should end up, expressed in this window's own coordinates
		const Fvector2 want = Fvector2().set( x - parent.x,
											  UI_BASE_HEIGHT - margin - anchor->GetHeight() - parent.y );
		const Fvector2 from = anchor->GetWndPos();
		const Fvector2 d    = Fvector2().set( want.x - from.x, want.y - from.y );

		// shift the pair together, so the glyph keeps sitting on its plate exactly as the xml put it
		g->SetWndPos( Fvector2().set( saved_glyph[i].x + d.x, saved_glyph[i].y + d.y ) );
		if ( p )	p->SetWndPos( Fvector2().set( saved_plate[i].x + d.x, saved_plate[i].y + d.y ) );

		m_warn_row_left = x;	// last one placed is the leftmost
		x -= gap;
	}

	for ( int i = 0; i < cnt; ++i )
	{
		if ( plate[i] )		plate[i]->Draw();
		glyph[i]->Draw();
	}

	for ( int i = 0; i < cnt; ++i )
	{
		glyph[i]->SetWndPos( saved_glyph[i] );
		if ( plate[i] )		plate[i]->SetWndPos( saved_plate[i] );
	}
}

void CUIHudStatesWnd::UpdateHealth( CActor* actor )
{
	m_ui_health_bar->SetProgressPos( actor->GetfHealth() * 100.0f );
	m_ui_stamina_bar->SetProgressPos( actor->conditions().GetPower()*100.0f );

	CCustomOutfit* outfit = actor->GetOutfit();
	if ( outfit )
	{
		m_static_armor->Show( true );
		m_ui_armor_bar->Show( true );
		m_ui_armor_bar->SetProgressPos( outfit->GetCondition() * 100.0f );
	}
	else
	{
		m_static_armor->Show( false );
		m_ui_armor_bar->Show( false );
	}
	
	// gwr: burning counts toward BleedingSpeed (it's a burn wound) but gets the fire indicator, not the
	// blood drop. Light the drop for the NON-burn bleeding only -- so a real wound bleeding at the same
	// time as a fire still shows its icon, while fire alone doesn't.
	if ( actor->conditions().BleedingSpeedExcept( ALife::eHitTypeBurn ) > 0.01f )
	{
		m_bleeding->Show( true );
	}
	else
	{
		m_bleeding->Show( false );
	}
	m_progress_self->SetPos( m_radia_self );
}

void CUIHudStatesWnd::UpdateActiveItemInfo( CActor* actor )
{
	PIItem item = actor->inventory().ActiveItem();
	if ( item ) 
	{
		xr_string	str_name;
		xr_string	icon_sect_name;
		xr_string	str_count;
		string16	str_fire_mode;
		xr_strcpy					( str_fire_mode, sizeof(str_fire_mode), "" );
		item->GetBriefInfo			( str_name, icon_sect_name, str_count, str_fire_mode );

		m_ui_weapon_sign_ammo->Show	( true );
//		UIWeaponBack.SetText		( str_name.c_str() );
		m_fire_mode->Show			( true );
		m_fire_mode->SetText		( str_fire_mode );
		SetAmmoIcon					( icon_sect_name.c_str(), item );
		m_ui_weapon_sign_ammo->SetText( str_count.c_str() );
		
		// hack ^ begin

		CGameFont* pFont32 = UI()->Font()->pFontGraffiti32Russian;
		CGameFont* pFont22 = UI()->Font()->pFontGraffiti22Russian;
		CGameFont* pFont   = pFont32;

		if ( UI()->is_widescreen() )
		{
			pFont = pFont22;
		}
		else
		{
			if ( str_count.size() > 5 )
			{
				pFont = pFont22;
			}
		}
		m_ui_weapon_sign_ammo->SetFont( pFont );
	}
	else
	{
		m_ui_weapon_icon->Show		( false );
		m_ui_weapon_sign_ammo->Show	( false );
		m_fire_mode->Show			( false );
	}
	UpdateLoweredLook( actor, item );
}

// The weapon lowered (or going down) fades the icon and the count to "inactive" (and the optional cover in);
// raised, back.
// Its own quick fade (0.12 s), not the lowering motion's pace.
void CUIHudStatesWnd::UpdateLoweredLook( CActor* actor, CInventoryItem* item )
{
	const bool lowered	= item && actor->IsWeaponLowered() && CActor::IsLowerable(item);
	const float step	= Device.fTimeDelta / 0.12f;
	m_lowered_look		= lowered ? _min(1.f, m_lowered_look + step) : _max(0.f, m_lowered_look - step);
	const float k		= m_lowered_look;

	// set every frame: SetAmmoIcon makes the GS layers anew each frame, in white
	const u32 tc = m_ammo_text_color;
	const u32 tc_dim = color_rgba(iFloor(color_get_R(tc) * c_lowered_text_dim), iFloor(color_get_G(tc) * c_lowered_text_dim),
								  iFloor(color_get_B(tc) * c_lowered_text_dim), color_get_A(tc));
	m_ui_weapon_sign_ammo->SetTextColor( lerp_color(tc, tc_dim, k) );
	const u32 icon_color = lerp_color(color_rgba(255, 255, 255, 255), c_lowered_icon, k);
	m_ui_weapon_icon->SetTextureColor( icon_color );
	for ( CUIStatic* l : m_gwr_icon_layers )
		l->SetTextureColor( icon_color );

	if ( m_wpn_lowered )
	{
		m_wpn_lowered->Show( item && k > 0.001f );
		m_wpn_lowered->SetTextureColor( color_argb(iFloor(k * 255.f + 0.5f), 255, 255, 255) );
	}
}

void CUIHudStatesWnd::SetAmmoIcon( const shared_str& sect_name, CInventoryItem* src )
{
	if ( !sect_name.size() )
	{
		m_ui_weapon_icon->Show( false );
		return;
	}

	m_ui_weapon_icon->Show( true );

	
	if ( pSettings->line_exist( sect_name, "inv_icon" ) ) //temp
	{
		LPCSTR icon_name = pSettings->r_string( sect_name, "inv_icon" );
		m_ui_weapon_icon->InitTexture( icon_name );
	}
	else
	{
		//properties used by inventory menu
		float gridWidth  = pSettings->r_float( sect_name, "inv_grid_width"  );
		float gridHeight = pSettings->r_float( sect_name, "inv_grid_height" );

		float xPos = pSettings->r_float(sect_name, "inv_grid_x");
		float yPos = pSettings->r_float(sect_name, "inv_grid_y");

		m_ui_weapon_icon->GetUIStaticItem().SetOriginalRect(
			( xPos      * INV_GRID_WIDTH(GameConstants::GetUseHQ_Icons())), ( yPos       * INV_GRID_HEIGHT(GameConstants::GetUseHQ_Icons())),
			( gridWidth * INV_GRID_WIDTH(GameConstants::GetUseHQ_Icons())), ( gridHeight * INV_GRID_HEIGHT(GameConstants::GetUseHQ_Icons())) );
		m_ui_weapon_icon->SetStretchTexture( true );

		// now perform only width scale for ammo, which (W)size >2
		// all others ammo (1x1, 1x2) will be not scaled (original picture)
		float h = gridHeight * INV_GRID_HEIGHT(GameConstants::GetUseHQ_Icons()) * 0.65f;
		float w = gridWidth  * INV_GRID_WIDTH(GameConstants::GetUseHQ_Icons()) * 0.65f;
		float posx_16 = 8.33f;
		float posx = 10.0f;

		if (GameConstants::GetUseHQ_Icons())
		{
			h = gridHeight * INV_GRID_HEIGHT(GameConstants::GetUseHQ_Icons()) / 2 * 0.65f;
			w = gridWidth * INV_GRID_WIDTH(GameConstants::GetUseHQ_Icons()) / 2 * 0.65f;
		}

		if (gridWidth > 2.01f)
		{
			if (GameConstants::GetUseHQ_Icons())
				w = INV_GRID_WIDTH(GameConstants::GetUseHQ_Icons()) / 2 * 1.5f;
			else
				w = INV_GRID_WIDTH(GameConstants::GetUseHQ_Icons()) * 1.5f;
		}

		bool is_16x10 = UI()->is_widescreen();
		if ( gridWidth < 1.01f )
		{
			m_ui_weapon_icon->SetTextureOffset( (is_16x10)? posx_16 : posx, 0.0f);
		}
		else
		{
			m_ui_weapon_icon->SetTextureOffset( 0.0f, 2.0f );
		}

		m_ui_weapon_icon->SetWidth((is_16x10) ? w * 0.833f * m_ui_weapon_icon_scale : w * m_ui_weapon_icon_scale);
		m_ui_weapon_icon->SetHeight(h * m_ui_weapon_icon_scale);

		// GS layered weapon icon: a composed weapon's own inv_grid slot is EMPTY (the picture is made of
		// sprite layers), so the rect above draws nothing and the HUD icon came out blank. Derive the
		// scale from the FINAL widget size rather than from the intermediate w/h -- this icon is clamped
		// and squashed on purpose (0.65f, the gridWidth>2 width cap, the 16:10 factor), and the base rect
		// is stretched into it, so the layers have to be stretched by exactly the same non-uniform ratio.
		{
			float sx = m_ui_weapon_icon->GetWidth()  / (gridWidth  * INV_GRID_WIDTH(GameConstants::GetUseHQ_Icons()));
			float sy = m_ui_weapon_icon->GetHeight() / (gridHeight * INV_GRID_HEIGHT(GameConstants::GetUseHQ_Icons()));
			// GetBriefInfo can hand back a section that isn't the weapon's own (ammo etc.); only compose
			// when the rect above really is this weapon's icon, otherwise the layers wouldn't match it.
			CWeapon* w = smart_cast<CWeapon*>(src);
			if (w && w->cNameSect() == sect_name)
				GWR_AttachIconLayers(m_ui_weapon_icon, w, sx, sy, m_gwr_icon_layers, color_rgba(255,255,255,255));
			else
				GWR_AttachIconLayers(m_ui_weapon_icon, nullptr, sx, sy, m_gwr_icon_layers, 0);
		}
	}

}

// ------------------------------------------------------------------------------------------------

void CUIHudStatesWnd::UpdateZones()
{
	//float actor_radia = m_actor->conditions().GetRadiation() * m_actor_radia_factor;
	//m_radia_hit = _max( m_zone_cur_power[it_rad], actor_radia );

	CActor* actor = smart_cast<CActor*>( Level().CurrentViewEntity() );
	if ( !actor )
	{
		return;
	}

	m_radia_self = actor->conditions().GetRadiation();
	
	float zone_max_power = actor->conditions().GetZoneMaxPower(ALife::infl_rad);
	float power          = actor->conditions().GetInjuriousMaterialDamage();
	power = power / zone_max_power;
	clamp( power, 0.0f, 1.1f );
	if ( m_zone_cur_power[ALife::infl_rad] < power )
	{
		m_zone_cur_power[ALife::infl_rad] = power;
	}
	m_radia_hit = m_zone_cur_power[ALife::infl_rad];

/*	if ( Device.dwFrame % 20 == 0 )
	{
		Msg(" self = %.2f   hit = %.2f", m_radia_self, m_radia_hit );
	}*/

	m_arrow->SetNewValue( m_radia_hit );
	m_arrow_shadow->SetPos( m_arrow->GetPos() );

	power = actor->conditions().GetPsy();
	clamp( power, 0.0f, 1.1f );
	if ( m_zone_cur_power[ALife::infl_psi] < power )
	{
		m_zone_cur_power[ALife::infl_psi] = power;
	}

	if ( !Level().hud_zones_list )
	{
		return;
	}

	for ( int i = 0; i < ALife::infl_max_count; ++i )
	{
		if ( Device.fTimeDelta < 1.0f )
		{
			m_zone_cur_power[i] *= 0.9f * (1.0f - Device.fTimeDelta);
		}
		if ( m_zone_cur_power[i] < 0.01f )
		{
			m_zone_cur_power[i] = 0.0f;
		}
	}

	Fvector posf; 
	posf.set( Device.vCameraPosition );
	Level().hud_zones_list->feel_touch_update( posf, m_zone_feel_radius_max );
	
	if ( Level().hud_zones_list->m_ItemInfos.size() == 0 )
	{
		return;
	}

	CZoneList::ItemsMapIt itb	= Level().hud_zones_list->m_ItemInfos.begin();
	CZoneList::ItemsMapIt ite	= Level().hud_zones_list->m_ItemInfos.end();
	for ( ; itb != ite; ++itb ) 
	{
		CCustomZone*		pZone = itb->first;
		ITEM_INFO&			zone_info = itb->second;
		ITEM_TYPE*			zone_type = zone_info.curr_ref;
		
		ALife::EHitType			hit_type = pZone->GetHitType();
		ALife::EInfluenceType	z_type = get_indik_type( hit_type );
/*		if ( z_type == indik_type_max )
		{
			continue;
		}
*/

		Fvector P			= Device.vCameraPosition;
		P.y					-= 0.5f;
		float dist_to_zone	= 0.0f;
		float rad_zone		= 0.0f;
		pZone->CalcDistanceTo( P, dist_to_zone, rad_zone );
		clamp( dist_to_zone, 0.0f, flt_max * 0.5f );
		
		float fRelPow = ( dist_to_zone / (rad_zone + (z_type==ALife::infl_max_count)? 5.0f : m_zone_feel_radius[z_type] + 0.1f) ) - 0.1f;

		zone_max_power = actor->conditions().GetZoneMaxPower(z_type);
		power = pZone->Power( dist_to_zone );
		power = power / zone_max_power;
		clamp( power, 0.0f, 1.1f );

		if ( (z_type!=ALife::infl_max_count) && (m_zone_cur_power[z_type] < power) ) //max
		{
			m_zone_cur_power[z_type] = power;
		}

		if ( dist_to_zone < rad_zone + 0.9f * ((z_type==ALife::infl_max_count)?5.0f:m_zone_feel_radius[z_type]) )
		{
			fRelPow *= 0.6f;
			if ( dist_to_zone < rad_zone )
			{
				fRelPow *= 0.3f;
				fRelPow *= ( 2.5f - 2.0f * power ); // звук зависит от силы зоны
			}
		}
		clamp( fRelPow, 0.0f, 1.0f );

		//определить текущую частоту срабатывания сигнала
		zone_info.cur_period = zone_type->freq.x + (zone_type->freq.y - zone_type->freq.x) * (fRelPow * fRelPow);
		
		//string256	buff_z;
		//xr_sprintf( buff_z, "zone %2.2f\n", zone_info.cur_period );
		//strcat( buff, buff_z );
		if( zone_info.snd_time > zone_info.cur_period )
		{
			zone_info.snd_time = 0.0f;
			HUD_SOUND_ITEM::PlaySound( zone_type->detect_snds, Fvector().set(0,0,0), NULL, true, false );
		} 
		else
		{
			zone_info.snd_time += Device.fTimeDelta;
		}
	} // for itb
}

void CUIHudStatesWnd::UpdateIndicators( CActor* actor )
{
	UpdateSatiety(actor);

	for ( int i = 0; i < it_max ; ++i ) // it_max = ALife::infl_max_count-1
	{
		UpdateIndicatorType( actor, (ALife::EInfluenceType)i );
	}
}

void CUIHudStatesWnd::UpdateSatiety(CActor* actor) {
	float satiety = actor->conditions().GetSatiety();
	float satiety_critical = actor->conditions().SatietyCritical();
	float satiety_koef = (satiety - satiety_critical) / (satiety >= satiety_critical ? 1 - satiety_critical : satiety_critical);
	
	if (satiety_koef > 0.5) {
		m_ind_starvation->SetColor(c_white);
	} else {
		if (satiety_koef > 0.0f) {
			m_ind_starvation->SetColor(c_green);
		} else if (satiety_koef > -0.5f) {
			m_ind_starvation->SetColor(c_yellow);
		} else {
			m_ind_starvation->SetColor(c_red);
		}
	}
}

void CUIHudStatesWnd::UpdateIndicatorType( CActor* actor, ALife::EInfluenceType type )
{
	if ( type < ALife::infl_rad || ALife::infl_psi < type )
	{
		VERIFY2( 0, "Failed EIndicatorType for CStatic!" );
		return;
	}


	// gwr: while the actor is actually on fire (a burn wound, not just standing in a fire zone), drive
	// the fire indicator to its danger state directly, so the same icon that warns about a fire zone
	// now also means "you're burning". Done here rather than after the fact so it doesn't fight the
	// per-frame zone logic (which would otherwise switch the blink off again next frame).
	if ( type == ALife::infl_fire &&
		 actor->conditions().BleedingSpeedByType( ALife::eHitTypeBurn ) > 0.0f )
	{
		m_indik[type]->SetColor( c_red );
		SwitchLA( true, type );
		return;
	}

	float           hit_power = m_zone_cur_power[type];
	ALife::EHitType hit_type  = m_zone_hit_type[type];

	CCustomOutfit* outfit = actor->GetOutfit();
	float protect = (outfit) ? outfit->GetDefHitTypeProtection( hit_type ) : 0.0f;
	protect += actor->GetProtection_ArtefactsOnBelt( hit_type );

	float max_power = actor->conditions().GetZoneMaxPower( hit_type );
	protect = protect / max_power; // = 0..1

	// How loud the ZONE is right now: 0 nothing, 1 green (the suit is holding it), 2 yellow, 3 red.
	int zone_sev = 0;
	if ( hit_power >= EPS )
	{
		if ( hit_power < protect )								zone_sev = 1;
		else if ( hit_power - protect < m_zone_threshold[type] )	zone_sev = 2;
		else													zone_sev = 3;
	}

	int sev = zone_sev;

	// Radiation is not like the other three. Walk out of the field and the field is gone, but the
	// dose you picked up in it is still in you and still ticking your health down -- and the icon
	// went white the moment you stepped clear, which said the opposite. So it stays lit until the
	// actor is clean again, coloured by HOW MUCH is left rather than by the field: the indicator
	// doubles as a read-out of the dose. Whichever of the two is louder wins.
	if ( type == ALife::infl_rad )
	{
		int dose_sev = 0;
		if ( m_radia_self >= 2.0f/3.0f )		dose_sev = 3;
		else if ( m_radia_self >= 1.0f/3.0f )	dose_sev = 2;
		else if ( m_radia_self > EPS )			dose_sev = 1;

		if ( dose_sev > sev )	sev = dose_sev;
	}

	static const u32 s_sev_color[4] = { c_white, c_green, c_yellow, c_red };
	m_indik[type]->SetColor( s_sev_color[sev] );
	SwitchLA( sev == 3, type );

	// the danger the actor reacts to is still the FIELD only -- a dose already taken is not an
	// incoming hit, and hit_power - protect would be negative out in the open
	actor->conditions().SetZoneDanger( (zone_sev == 3) ? (hit_power - protect) : 0.0f, type );
}

void CUIHudStatesWnd::SwitchLA( bool state, ALife::EInfluenceType type )
{
	if ( state == m_cur_state_LA[type] )
	{
		return;
	}

	if ( state )
	{
		m_indik[type]->SetClrLightAnim( m_lanim_name.c_str(), true, false, false, true );
		m_cur_state_LA[type] = true;
//-		Msg( "LA = 1    type = %d", type );
	}
	else
	{
		m_indik[type]->SetClrLightAnim( NULL, false, false, false, false );//off
		m_cur_state_LA[type] = false;
//-		Msg( "__LA = 0    type = %d", type );
	}
}

float CUIHudStatesWnd::get_zone_cur_power( ALife::EHitType hit_type )
{
	ALife::EInfluenceType iz_type = get_indik_type( hit_type );
	if ( iz_type == ALife::infl_max_count )
	{
		return 0.0f;
	}
	return m_zone_cur_power[iz_type];
}
