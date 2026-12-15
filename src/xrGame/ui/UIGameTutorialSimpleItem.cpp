#include "pch_script.h"
#include "UIGameTutorial.h"
#include "UIWindow.h"
#include "UIStatic.h"
#include "UIFrameWindow.h"
#include "UIXmlInit.h"
#include "object_broker.h"
#include "../../xrEngine/xr_input.h"
#include "../xr_level_controller.h"
#include "../UIGameSp.h"
#include "../HUDManager.h"
#include "../level.h"
#include "UIPdaWnd.h"
#include "UIActorMenu.h"
#include "UITalkWnd.h"
#include "UICarBodyWnd.h"
#include "../../xrServerEntities/script_engine.h"
#include "../ai_space.h"

extern ENGINE_API BOOL bShowPauseString;

extern void gwr_pda_force_zoom(bool on);	// ui\UIPdaWnd.cpp

//-----------------------------------------------------------------------------
// Tutorial Item
//-----------------------------------------------------------------------------
CUISequenceSimpleItem::~CUISequenceSimpleItem()
{
	SubItemVecIt _I			= m_subitems.begin	();
	SubItemVecIt _E			= m_subitems.end	();
	for(;_I!=_E;++_I)		_I->Stop			();
	m_subitems.clear		();
	m_sound.stop			();
	delete_data				(m_UIWindow);
}

bool CUISequenceSimpleItem::IsPlaying()
{
	return (m_time_start+m_time_length)>(Device.dwTimeContinual/1000.0f);
}

CUIWindow* find_child_window(CUIWindow* parent, const shared_str& _name)
{
	CUIWindow::WINDOW_LIST& wl		= parent->GetChildWndList();
	CUIWindow::WINDOW_LIST_it _I	= wl.begin();
	CUIWindow::WINDOW_LIST_it _E	= wl.end();
	for(;_I!=_E;++_I) if((*_I)->WindowName()==_name) return (*_I);
	return NULL;
}

void CUISequenceSimpleItem::Load(CUIXml* xml, int idx)
{
	CUISequenceItem::Load	(xml,idx);

	XML_NODE* _stored_root	= xml->GetLocalRoot();
	xml->SetLocalRoot		(xml->NavigateToNode("item",idx));
	
	LPCSTR m_snd_name		= xml->Read				("sound",0,""			);
	if (m_snd_name&&m_snd_name[0]){
		m_sound.create		(m_snd_name,st_Effect,sg_Undefined);	
		VERIFY				(m_sound._handle() || strstr(Core.Params,"-nosound"));
	}
	m_time_length			= xml->ReadFlt			("length_sec",0,0		);
	m_desired_cursor_pos.x	= xml->ReadAttribFlt	("cursor_pos",0,"x",0);
	m_desired_cursor_pos.y	= xml->ReadAttribFlt	("cursor_pos",0,"y",0	);
	xr_strcpy					(m_pda_section, xml->Read("pda_section",0,"")	);

	LPCSTR str				= xml->Read				("pause_state",0,"ignore");
	m_flags.set										(etiNeedPauseOn, 0==_stricmp(str, "on"));
	m_flags.set										(etiNeedPauseOff, 0==_stricmp(str, "off"));

	LPCSTR str2				= xml->Read				("pause_sound",0,"ignore");
	m_flags.set										(etiNeedPauseSound, 0==_stricmp(str2, "on"));

	str						= xml->Read				("guard_key",0,NULL		);
	m_continue_dik_guard	= -1;
	if (str && !_stricmp(str,"any")){
		m_continue_dik_guard = 9999;
		str					= NULL;
	}
	if(str){
		EGameActions cmd		= action_name_to_id	(str);
		m_continue_dik_guard	= get_action_dik	(cmd);
	}

	m_flags.set						(etiCanBeStopped,	(m_continue_dik_guard==-1));
	m_flags.set						(etiGrabInput,		1==xml->ReadInt("grab_input",0,1));
	
	int actions_count				= xml->GetNodesNum	(0,0,"action");
	m_actions.resize				(actions_count);
	for(int idx_=0; idx_<actions_count; ++idx_)
	{
		SActionItem& itm			= m_actions[idx_];
		LPCSTR str_					= xml->ReadAttrib("action", idx_, "id");
		itm.m_action				= action_name_to_id(str_);
		itm.m_bfinalize				= !!xml->ReadAttribInt("action", idx_, "finalize", FALSE);
		itm.m_functor				= xml->Read(xml->GetLocalRoot(), "action", idx_, "");
	}

	//ui-components
	m_UIWindow						= xr_new<CUIWindow>();
	m_UIWindow->SetAutoDelete		(false);
	XML_NODE* _lsr					= xml->GetLocalRoot();
	CUIXmlInit xml_init;

	// <frame> nodes in main_wnd: a 9-slice frame (CUIFrameWindow -- the texture is a base name, its pieces
	// are <name>_lt/_t/_rt/_l/_back/_r/_lb/_b/_rb, e.g. ui_icons_PDA_tooltips, the PDA map tooltip box).
	// Shown for the whole item, under the statics: attached before InitWindow creates those. x/y are the
	// top-left corner (no alignment); on a wide screen the frame narrows like the statics below (/1.2),
	// around its own centre, so a box centred on x=512 stays centred.
	{
		XML_NODE* _fr				= xml->GetLocalRoot();
		xml->SetLocalRoot			(xml->NavigateToNode("main_wnd",0));
		int fcnt					= xml->GetNodesNum(xml->GetLocalRoot(), "frame");
		for(int i=0;i<fcnt;++i)
		{
			CUIFrameWindow* pFrame	= xr_new<CUIFrameWindow>();
			pFrame->SetAutoDelete	(true);
			xml_init.InitFrameWindow(*xml, "frame", i, pFrame);
			if(UI()->is_widescreen())
			{
				Fvector2 pos		= pFrame->GetWndPos();
				Fvector2 size		= pFrame->GetWndSize();
				float w				= size.x/1.2f;
				pos.x				+= (size.x - w)*0.5f;
				size.x				= w;
				pFrame->InitFrameWindow(pos, size);
			}
			m_UIWindow->AttachChild	(pFrame);
		}
		xml->SetLocalRoot			(_fr);
	}

	xml_init.InitWindow				(*xml, "main_wnd", 0,	m_UIWindow);
//.	xml_init.InitAutoStaticGroup	(*xml, "main_wnd",		m_UIWindow);
	xml->SetLocalRoot				(_lsr);

	// initialize auto_static
	int cnt							= xml->GetNodesNum	("main_wnd",0,"auto_static");
	m_subitems.resize				(cnt);
	string64						sname;
	for(int i=0;i<cnt;++i){
		XML_NODE* _sr				= xml->GetLocalRoot();
		xml->SetLocalRoot			(xml->NavigateToNode("main_wnd",0));

		xr_sprintf						(sname,"auto_static_%d", i);

		SSubItem* _si				= &m_subitems[i];
		_si->m_start				= xml->ReadAttribFlt("auto_static",i,"start_time",0);
		_si->m_length				= xml->ReadAttribFlt("auto_static",i,"length_sec",0);
		_si->m_visible				= false;
		_si->m_wnd					= smart_cast<CUIStatic*>(find_child_window(m_UIWindow, sname)); VERIFY(_si->m_wnd);
		_si->m_wnd->SetTextComplexMode(true);
		_si->m_wnd->Show			(false);
		// The animated black cover must reach both edges, including the space
		// outside the centered 16:9 tutorial canvas. Keep other images unchanged.
		XML_NODE* node = xml->NavigateToNode("auto_static", i);
		LPCSTR texture = xml->Read(node, "texture", 0, "");
		if (ui_core::side_margin() > 0.f && texture && !xr_strcmp(texture, "intro\\intro_back")
			&& _si->m_wnd->GetWidth() >= UI_BASE_WIDTH && _si->m_wnd->GetHeight() >= UI_BASE_HEIGHT)
			_si->m_wnd->SetWndRect(UI()->ScreenRect());
		else if (UI()->is_widescreen())
			_si->m_wnd->SetWidth(_si->m_wnd->GetWidth()/1.2f);

		xml->SetLocalRoot			(_sr);
	}
	xml->SetLocalRoot				(_stored_root);
}

void CUISequenceSimpleItem::SSubItem::Start	()
{
	m_wnd->Show						(true);
	m_wnd->ResetClrAnimation			();
	m_visible						= true;
}

void CUISequenceSimpleItem::SSubItem::Stop	()
{
	m_wnd->Show						(false);
	m_visible						= false;
}

void CUISequenceSimpleItem::Update			()
{
	float gt						= float(Device.dwTimeContinual)/1000.0f;
	SubItemVecIt _I					= m_subitems.begin();
	SubItemVecIt _E					= m_subitems.end();
	for(;_I!=_E;++_I){
		SSubItem& s					= *_I;
		bool bPlaying				= (gt>(m_time_start+s.m_start-EPS))&&(gt<(m_time_start+s.m_start+s.m_length+EPS));
		if (true==bPlaying&&(false==s.m_visible))			s.Start	();
		else if ((false==bPlaying)&&(true==s.m_visible))	s.Stop	();
	}
	
	if (g_pGameLevel){
	CUIGameSP* ui_game_sp	= smart_cast<CUIGameSP*>(HUD().GetUI()->UIGame());

	if(ui_game_sp)
	{
		if(!m_pda_section || 0 == xr_strlen(m_pda_section) )
			if ( ui_game_sp->PdaMenu().IsShown()		||
				ui_game_sp->ActorMenu().IsShown()		||
				ui_game_sp->TalkMenu->IsShown()			||
				ui_game_sp->UIChangeLevelWnd->IsShown()
				)
				m_UIWindow->Show						(false);
			else
				m_UIWindow->Show						(true);
		}
	}
	if(m_desired_cursor_pos.x && m_desired_cursor_pos.y)
		GetUICursor()->SetUICursorPosition(m_desired_cursor_pos);
}

void CUISequenceSimpleItem::Start()
{
	inherited::Start				();
	m_flags.set						(etiStoredPauseState, Device.Paused());
	
	if(m_flags.test(etiNeedPauseOn) && !m_flags.test(etiStoredPauseState)){
		Device.Pause			(TRUE, TRUE, FALSE, "simpleitem_start");
		bShowPauseString		= FALSE;
	}

	if(m_flags.test(etiNeedPauseOff) && m_flags.test(etiStoredPauseState))
		Device.Pause			(FALSE, TRUE, FALSE, "simpleitem_start");

	if(m_flags.test(etiNeedPauseSound))
		Device.Pause			(TRUE, FALSE, TRUE, "simpleitem_start");

	if(m_desired_cursor_pos.x && m_desired_cursor_pos.y)
		GetUICursor()->SetUICursorPosition(m_desired_cursor_pos);

	m_time_start				= float(Device.dwTimeContinual)/1000.0f;
	m_owner->MainWnd()->AttachChild	(m_UIWindow);

	if (m_sound._handle())		m_sound.play(NULL, sm_2D);

	if (g_pGameLevel)
	{
		bool bShowPda			= false;
		CUIGameSP* ui_game_sp	= smart_cast<CUIGameSP*>(HUD().GetUI()->UIGame());

/*		if(!_stricmp(m_pda_section,"pda_contacts"))
		{
			ui_game_sp->PdaMenu->SetActiveSubdialog("eptContacts");
			bShowPda = true;
//.			}else if(!_stricmp(m_pda_section,"pda_map"))
//.			{
//.				ui_game_sp->PdaMenu->SetActiveSubdialog(eptMap);
//.				bShowPda = true;
		}else if(!_stricmp(m_pda_section,"pda_quests"))
		{
			ui_game_sp->PdaMenu->SetActiveSubdialog("eptQuests");
			bShowPda = true;
		}else if(!_stricmp(m_pda_section,"pda_diary"))
		{
			ui_game_sp->PdaMenu->SetActiveSubdialog("eptDiary");
			bShowPda = true;
		}else if(!_stricmp(m_pda_section,"pda_ranking"))
		{
			ui_game_sp->PdaMenu->SetActiveSubdialog("eptRanking");
			bShowPda = true;
		}else if(!_stricmp(m_pda_section,"pda_statistics"))
		{
			ui_game_sp->PdaMenu->SetActiveSubdialog("eptActorStatistic");
			bShowPda = true;
		}else if(!_stricmp(m_pda_section,"pda_encyclopedia"))
		{
			ui_game_sp->PdaMenu->SetActiveSubdialog("eptEncyclopedia");
			bShowPda = true;
		}
*/
		if (     !_stricmp( m_pda_section, "pda_tasks"       ) ) {ui_game_sp->PdaMenu().SetActiveSubdialog("eptTasks");		bShowPda = true;	}
		else if( !_stricmp( m_pda_section, "pda_fraction_war") ) {ui_game_sp->PdaMenu().SetActiveSubdialog("eptFractionWar");bShowPda = true;	}
		else if( !_stricmp( m_pda_section, "pda_ranking"     ) ) {ui_game_sp->PdaMenu().SetActiveSubdialog("eptRanking");	bShowPda = true;	}
		else if( !_stricmp( m_pda_section, "pda_logs"        ) ) {ui_game_sp->PdaMenu().SetActiveSubdialog("eptLogs");		bShowPda = true;	}
		else if( !_stricmp( m_pda_section, "pda_show_second_task_wnd" ) )
		{
			ui_game_sp->PdaMenu().Show_SecondTaskWnd(true);	bShowPda = true;
		}
		/*else if( !_stricmp( m_pda_section, "pda_show_map_legend_wnd"  ) )
		{
			ui_game_sp->PdaMenu().Show_MapLegendWnd(true);//	bShowPda = true;
		}*/
		
		if ( ui_game_sp )
		{
			bool was_shown = !!ui_game_sp->PdaMenu().IsShown();
			// A tutorial step that wants the PDA must get it AT THE FACE, whatever pda_autozoom /
			// pda_savezoomstate are set to: its highlights and its cursor positions are aimed at the
			// screen, and a PDA held down at the hip would leave the player staring past all of them.
			// Must be set before the window opens -- CUIPdaWnd::Show decides the zoom right there.
			gwr_pda_force_zoom( bShowPda );
			if ( ( !was_shown &&  bShowPda ) ||
				(   was_shown && !bShowPda ) )
			{
				HUD().GetUI()->StartStopMenu( &ui_game_sp->PdaMenu(), true );
			}
			// The tutorial points at fixed screen spots, so the map has to be at the view they were
			// drawn against -- otherwise a player who zoomed or panned it earlier gets arrows aimed
			// at nothing. Only on the open, so it stays put while the tutorial walks its steps.
			if ( !was_shown && bShowPda )
				ui_game_sp->PdaMenu().ResetMapView();
		}
	}
}

bool CUISequenceSimpleItem::Stop			(bool bForce)
{
	if(!m_flags.test(etiCanBeStopped)&&!bForce) 
		return false;

	m_owner->MainWnd()->DetachChild	(m_UIWindow);
	m_sound.stop				();

	if(m_flags.test(etiNeedPauseOn) && !m_flags.test(etiStoredPauseState))
		Device.Pause			(FALSE, TRUE, FALSE, "simpleitem_stop");

	if(m_flags.test(etiNeedPauseOff) && m_flags.test(etiStoredPauseState))
		Device.Pause			(TRUE, TRUE, FALSE, "simpleitem_stop");

	if(m_flags.test(etiNeedPauseSound))
		Device.Pause			(FALSE, FALSE, TRUE, "simpleitem_stop");

	// NOTE: this used to close the PDA unconditionally, so every step of the tutorial shut it and the
	// next step's Start() reopened it. With a 2D window that toggle was invisible; with the 3D PDA
	// it's a full holster + 1.2s draw between EVERY line. The next item's Start() already closes the
	// PDA when it doesn't want it (see bShowPda there), so the only close still owed is at the end
	// of the tutorial -- CUISequencer::Destroy does that one now.
	inherited::Stop				();
	return true;
}

void CUISequenceSimpleItem::OnKeyboardPress	(int dik)
{
	if	(!m_flags.test(etiCanBeStopped) )
	{
		VERIFY		(m_continue_dik_guard!=-1);
		if(m_continue_dik_guard==-1)m_flags.set(etiCanBeStopped, TRUE); //not binded action :(

		if(m_continue_dik_guard==9999 || dik == m_continue_dik_guard)
			m_flags.set(etiCanBeStopped, TRUE); //match key
	}

	for(u32 idx=0; idx<m_actions.size(); ++idx)
	{
		SActionItem& itm			= m_actions[idx];
		bool b = is_binded(itm.m_action, dik);
		if(b)
		{
			luabind::functor<void>		functor_to_call;
			bool functor_exists			= ai().script_engine().functor(itm.m_functor.c_str() ,functor_to_call);
			THROW3						(functor_exists, "Cannot find script function described in tutorial item ", itm.m_functor.c_str());
			functor_to_call();

			if(itm.m_bfinalize)
			{
				m_flags.set					(etiCanBeStopped, TRUE);
				m_stop_lua_functions.clear	();
				Stop						();
			}
		}
	}
}

