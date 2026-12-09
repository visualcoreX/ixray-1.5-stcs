#include "StdAfx.h"
#include "UIMagCheck.h"

#include "../Actor.h"
#include "../Inventory.h"
#include "../WeaponMagazined.h"
#include "../player_hud.h"
#include "../Level.h"
#include "../game_cl_single.h"
#include "../HUDManager.h"
#include "../ui_base.h"
#include "../ui_defs.h"
#include "../Include/xrRender/UIShader.h"
#include "../Include/xrRender/UIRender.h"
#include "../Include/xrRender/Kinematics.h"

extern ENGINE_API float psHUD_FOV;

namespace mag_check
{

static CInifile*					s_ini		= NULL;
static bool							s_loaded	= false;
static bool							s_enabled	= false;
static u32							s_hold_ms	= 300;
static int							s_min_diff	= egdNovice;
static int							s_approx_diff= egdMaster;
static bool							s_debug		= false;	// [mag_check] debug: say in the log why nothing is drawn
static u32							s_dbg_check	= 0;		// the check (its start time) the log already spoke about
static u32							s_dbg_step	= 0;		// ...and at which step
static u32							s_dbg_bones	= 0;		// the check whose bones were logged
static xr_map<shared_str, SProfile*>	s_profiles;		// by profile section
static xr_map<shared_str, SProfile*>	s_by_weapon;	// weapon section -> profile (NULL = none), filled as asked
// the icons' shader, made on first use and kept: a FactoryPtr must not outlive the renderer at exit
static ui_shader*					s_shader	= NULL;
static shared_str					s_shader_tex;

// the anchor of a check that does not follow its bone: where it was on the check's first frame
static u16							s_frozen_id	= u16(-1);
static u32							s_frozen_tm	= 0;
static Fvector2						s_frozen_pt	= { 0.f, 0.f };

static void clear()
{
	for (xr_map<shared_str, SProfile*>::iterator it = s_profiles.begin(); it != s_profiles.end(); ++it)
		xr_delete(it->second);
	s_profiles.clear	();
	s_by_weapon.clear	();
	xr_delete			(s_ini);
	s_loaded			= false;
	s_enabled			= false;
}

static int read_diff(LPCSTR key, int def)
{
	if (!s_ini->line_exist("mag_check", key))	return def;
	LPCSTR d		= s_ini->r_string("mag_check", key);
	return !xr_strcmp(d, "master") ? egdMaster : !xr_strcmp(d, "veteran") ? egdVeteran :
		   !xr_strcmp(d, "stalker") ? egdStalker : !xr_strcmp(d, "novice") ? egdNovice : def;
}

static void load()
{
	if (s_loaded)	return;
	s_loaded		= true;

	string_path		fn;
	FS.update_path	(fn, "$game_config$", "ui\\mag_check.ltx");
	if (!FS.exist(fn))
	{
		Msg("! [mag_check] no %s", fn);
		return;
	}
	s_ini			= xr_new<CInifile>(fn, TRUE, TRUE, FALSE);
	if (!s_ini->section_exist("mag_check"))	return;

	s_enabled		= !!READ_IF_EXISTS(s_ini, r_bool, "mag_check", "enabled", TRUE);
	s_debug			= !!READ_IF_EXISTS(s_ini, r_bool, "mag_check", "debug", FALSE);
	s_hold_ms		= iFloor(READ_IF_EXISTS(s_ini, r_float, "mag_check", "hold_time", 0.3f) * 1000.f);
	s_min_diff		= read_diff("min_difficulty", egdNovice);
	s_approx_diff	= read_diff("approx_difficulty", egdMaster);
}

static u32 read_color(LPCSTR sect, LPCSTR key, u32 def)
{
	if (!s_ini->line_exist(sect, key))	return def;
	Fvector4 c	= s_ini->r_fvector4(sect, key);		// r, g, b, a
	return color_rgba(iFloor(c.x), iFloor(c.y), iFloor(c.z), iFloor(c.w));
}

static int read_align(LPCSTR sect, LPCSTR key, int def)
{
	if (!s_ini->line_exist(sect, key))	return def;
	LPCSTR v = s_ini->r_string(sect, key);
	return !xr_strcmp(v, "left") ? SElem::aLeft : !xr_strcmp(v, "right") ? SElem::aRight : SElem::aCenter;
}

// <name>_src / _pos / _size / _px / _align / _color. Without _size the drawn size is the src's times _px (default
// the profile's icon_px), so icons cut to different sizes keep one scale.
static void read_elem(LPCSTR sect, LPCSTR name, SElem& e, float def_px, bool src_needed = true)
{
	string128 k;
	xr_sprintf(k, "%s_src", name);		e.on	= !src_needed || s_ini->line_exist(sect, k);
	e.src.set(0.f, 0.f, 0.f, 0.f);
	if (s_ini->line_exist(sect, k))	e.src = s_ini->r_fvector4(sect, k);
	xr_sprintf(k, "%s_pos", name);		e.pos	= READ_IF_EXISTS(s_ini, r_fvector2, sect, k, Fvector2().set(0.f, 0.f));
	xr_sprintf(k, "%s_size", name);		e.size_set = !!s_ini->line_exist(sect, k);
	e.size			= e.size_set ? s_ini->r_fvector2(sect, k) : Fvector2().set(0.f, 0.f);
	xr_sprintf(k, "%s_px", name);		e.px	= READ_IF_EXISTS(s_ini, r_float, sect, k, def_px);
	xr_sprintf(k, "%s_align", name);	e.align	= read_align(sect, k, SElem::aCenter);
	xr_sprintf(k, "%s_color", name);	e.color	= read_color(sect, k, 0xffffffff);
	if (e.size_set && (e.size.x <= 0.f || e.size.y <= 0.f))	e.on = false;
}

static SProfile* read_profile(const shared_str& sect)
{
	xr_map<shared_str, SProfile*>::iterator it = s_profiles.find(sect);
	if (it != s_profiles.end())		return it->second;
	if (!s_ini->section_exist(sect.c_str()))
	{
		Msg("! [mag_check] no profile [%s]", sect.c_str());
		return (s_profiles[sect] = NULL);
	}
	LPCSTR S		= sect.c_str();
	SProfile* P		= xr_new<SProfile>();
	P->name			= sect;
	P->hands_anim	= READ_IF_EXISTS(s_ini, r_string, S, "hands_anim", "anm_fakeshoot");
	P->hands_state	= READ_IF_EXISTS(s_ini, r_string, S, "hands_state", "_jammed");
	P->anim_speed	= _max(READ_IF_EXISTS(s_ini, r_float, S, "anim_speed", 1.f), 0.05f);
	P->own_item		= !xr_strcmp(READ_IF_EXISTS(s_ini, r_string, S, "item_anim", "idle"), "own");
	P->hands_sound	= READ_IF_EXISTS(s_ini, r_string, S, "hands_sound", "");
	P->exact		= !!READ_IF_EXISTS(s_ini, r_bool, S, "exact", FALSE);

	LPCSTR bones	= READ_IF_EXISTS(s_ini, r_string, S, "bone", "wpn_body");
	string128 b;
	for (int i = 0, n = _GetItemCount(bones); i < n; ++i)
		P->bones.push_back(_Trim(_GetItem(bones, i, b)));
	P->bone_offset	= READ_IF_EXISTS(s_ini, r_fvector3, S, "bone_offset", Fvector().set(0.f, 0.f, 0.f));
	P->screen_offset= READ_IF_EXISTS(s_ini, r_fvector2, S, "screen_offset", Fvector2().set(0.f, 0.f));
	P->follow		= !!READ_IF_EXISTS(s_ini, r_bool, S, "follow_bone", TRUE);

	P->texture		= READ_IF_EXISTS(s_ini, r_string, S, "texture", "ui\\ui_mag_check");
	P->scale		= READ_IF_EXISTS(s_ini, r_float, S, "scale", 1.f);
	P->fade_in		= READ_IF_EXISTS(s_ini, r_float, S, "fade_in", 0.15f);
	P->fade_out		= READ_IF_EXISTS(s_ini, r_float, S, "fade_out", 0.25f);
	P->show_delay	= READ_IF_EXISTS(s_ini, r_float, S, "show_delay", 0.f);
	P->hide_early	= READ_IF_EXISTS(s_ini, r_float, S, "hide_early", 0.f);
	P->count_mode	= !xr_strcmp(READ_IF_EXISTS(s_ini, r_string, S, "mode", "mag"), "count");

	const float px	= READ_IF_EXISTS(s_ini, r_float, S, "icon_px", 0.5f);
	read_elem		(S, "back",			P->back, 1.f);
	P->back_auto	= !!s_ini->line_exist(S, "back_pad");
	P->back_pad		= READ_IF_EXISTS(s_ini, r_fvector2, S, "back_pad", Fvector2().set(0.f, 0.f));
	read_elem		(S, "mag_outline",	P->mag_outline, px);
	read_elem		(S, "mag_fill",		P->mag_fill, px);
	LPCSTR ef		= READ_IF_EXISTS(s_ini, r_string, S, "mag_empty_from", "top");
	P->empty_from	= !xr_strcmp(ef, "bottom") ? SProfile::eBottom : !xr_strcmp(ef, "left") ? SProfile::eLeft :
					  !xr_strcmp(ef, "right") ? SProfile::eRight : SProfile::eTop;
	const bool horz	= (P->empty_from == SProfile::eLeft || P->empty_from == SProfile::eRight);
	const float flen= horz ? P->mag_fill.src.z : P->mag_fill.src.w;
	P->fill_range	= READ_IF_EXISTS(s_ini, r_fvector2, S, "mag_fill_range", Fvector2().set(0.f, flen));
	read_elem		(S, "ammo",			P->ammo, px, false);
	P->ammo_count	= _max(READ_IF_EXISTS(s_ini, r_s32, S, "ammo_count", 1), 1);
	P->ammo_gap		= READ_IF_EXISTS(s_ini, r_float, S, "ammo_gap", 2.f);
	P->ammo_empty_color	= read_color(S, "ammo_empty_color", color_rgba(255, 255, 255, 110));
	P->ammo_icons	= READ_IF_EXISTS(s_ini, r_string, S, "ammo_icons", "mag_check_ammo");

	P->font			= READ_IF_EXISTS(s_ini, r_string, S, "font", "letterica18");
	P->count_pos	= READ_IF_EXISTS(s_ini, r_fvector2, S, "count_pos", Fvector2().set(0.f, 0.f));
	P->count_align	= read_align(S, "count_align", SElem::aCenter);
	P->count_height	= READ_IF_EXISTS(s_ini, r_float, S, "count_height", 0.f);
	P->count_color	= read_color(S, "count_color", 0xffffffff);
	read_elem		(S, "shell",		P->shell, px, false);
	P->shell_gap	= READ_IF_EXISTS(s_ini, r_float, S, "shell_gap", 2.f);
	P->shell_count	= READ_IF_EXISTS(s_ini, r_s32, S, "shell_count", 3);
	return (s_profiles[sect] = P);
}

bool Enabled()
{
	load();
	return s_enabled && int(g_SingleGameDifficulty) >= s_min_diff;
}

bool Debug()
{
	load();
	return s_debug;
}

bool Approximate(const SProfile& P)
{
	load();
	return !P.exact && int(g_SingleGameDifficulty) >= s_approx_diff;
}

u32 HoldTimeMs()
{
	load();
	return s_hold_ms;
}

const SProfile* FindProfile(const shared_str& wpn)
{
	load();
	if (!s_ini || !wpn.size())	return NULL;
	xr_map<shared_str, SProfile*>::iterator it = s_by_weapon.find(wpn);
	if (it != s_by_weapon.end())	return it->second;

	SProfile* P = NULL;
	LPCSTR map = "mag_check_weapons";
	if (s_ini->section_exist(map))
	{
		if (s_ini->line_exist(map, wpn.c_str()))
			P = read_profile(s_ini->r_string(map, wpn.c_str()));
		else if (pSettings->line_exist(wpn.c_str(), "hud"))
		{
			LPCSTR hud = pSettings->r_string(wpn.c_str(), "hud");
			if (s_ini->line_exist(map, hud))
				P = read_profile(s_ini->r_string(map, hud));
		}
	}
	return (s_by_weapon[wpn] = P);
}

void Reload()
{
	clear	();
	load	();
	Msg		("- [mag_check] %s re-read (%s)", "configs\\ui\\mag_check.ltx", s_enabled ? "on" : "off");
}

// ---------------------------------------------------------------------------------------------------

static ui_shader& shader(const shared_str& tex)
{
	if (!s_shader)	s_shader = xr_new<ui_shader>();
	if (s_shader_tex != tex)
	{
		(*s_shader)->create	("hud\\default", tex.c_str());
		s_shader_tex		= tex;
	}
	return			*s_shader;
}

static u32 with_alpha(u32 c, float a)
{
	return subst_alpha(c, iFloor(float(color_get_A(c)) * a + 0.5f));
}

// one textured rect: the destination in UI units, the src on the texture in px, and the part of the src that is
// drawn (src-local px, clip.x1 < 0 = the whole of it) -- the destination is cut the same way
static void quad(const Fvector2& ts, const Frect& dst, const Fvector4& src, u32 c, const Frect& clip)
{
	Frect k			= clip;
	if (k.x2 < 0.f)	k.set(0.f, 0.f, src.z, src.w);
	if (k.x2 <= k.x1 || k.y2 <= k.y1 || src.z <= 0.f || src.w <= 0.f)	return;
	const float w	= dst.width(), h = dst.height();
	const float x0	= dst.x1 + w * k.x1 / src.z,	x1 = dst.x1 + w * k.x2 / src.z;
	const float y0	= dst.y1 + h * k.y1 / src.w,	y1 = dst.y1 + h * k.y2 / src.w;

	Fvector2 lt, rb;
	UI()->ClientToScreenScaled	(lt, x0, y0);
	UI()->ClientToScreenScaled	(rb, x1, y1);
	const float off	= (UI()->m_currentPointType == IUIRender::pttLIT) ? 0.f : -0.5f;
	lt.x += off;	lt.y += off;	rb.x += off;	rb.y += off;

	const float u0 = (src.x + k.x1) / ts.x,		u1 = (src.x + k.x2) / ts.x;
	const float v0 = (src.y + k.y1) / ts.y,		v1 = (src.y + k.y2) / ts.y;

	UIRender->StartPrimitive	(6, IUIRender::ptTriList, UI()->m_currentPointType);
	UIRender->PushPoint			(lt.x, lt.y, 0, c, u0, v0);
	UIRender->PushPoint			(rb.x, lt.y, 0, c, u1, v0);
	UIRender->PushPoint			(rb.x, rb.y, 0, c, u1, v1);
	UIRender->PushPoint			(lt.x, lt.y, 0, c, u0, v0);
	UIRender->PushPoint			(rb.x, rb.y, 0, c, u1, v1);
	UIRender->PushPoint			(lt.x, rb.y, 0, c, u0, v1);
	UIRender->FlushPrimitive	();
}

struct SCtx
{
	Fvector2	ts;			// texture size
	Fvector2	anchor;		// UI units
	float		kx;			// widescreen: x shrinks so the icons keep their shape
	float		scale;
	float		alpha;
};

// what is drawn this frame, gathered first so the back can be sized to it
struct SCmd
{
	Fvector4	src;
	Frect		dst;
	Frect		clip;
	u32			color;
};

static Frect no_clip()	{ Frect r; r.set(0.f, 0.f, -1.f, -1.f); return r; }

// where an element goes: `pos` (+ extra) places its centre or the middle of its left / right edge
static Frect elem_rect(const SCtx& C, const SElem& e, const Fvector4& s, const Fvector2* extra)
{
	const float w		= (e.size_set ? e.size.x : s.z * e.px) * C.scale * C.kx;
	const float h		= (e.size_set ? e.size.y : s.w * e.px) * C.scale;
	float x				= C.anchor.x + e.pos.x * C.scale * C.kx;
	float y				= C.anchor.y + e.pos.y * C.scale;
	if (extra)			{ x += extra->x * C.scale * C.kx; y += extra->y * C.scale; }
	if		(e.align == SElem::aLeft)	{}
	else if	(e.align == SElem::aRight)	x -= w;
	else								x -= w * 0.5f;
	Frect r;			r.set(x, y - h * 0.5f, x + w, y + h * 0.5f);
	return				r;
}

static void add(xr_vector<SCmd>& out, const SCtx& C, const SElem& e, const Fvector4* src = NULL, u32 color = 0,
				const Fvector2* extra = NULL, const Frect* clip = NULL)
{
	if (!e.on)	return;
	const Fvector4& s	= src ? *src : e.src;
	if (s.z <= 0.f || s.w <= 0.f)	return;
	SCmd c;
	c.src				= s;
	c.dst				= elem_rect(C, e, s, extra);
	c.clip				= clip ? *clip : no_clip();
	c.color				= with_alpha(color ? color : e.color, C.alpha);
	out.push_back		(c);
}

// a row of icons that goes on from the element's pos: to the right (align left / center) or the left (align right),
// `gap` UI units (before scale) between one and the next, whatever each one's width
static void add_row(xr_vector<SCmd>& out, const SCtx& C, const SElem& e, const xr_vector<Fvector4>& srcs,
					const xr_vector<u32>& colors, float gap)
{
	float x = 0.f, prev_w = 0.f;
	for (u32 i = 0; i < srcs.size(); ++i)
	{
		const float w	= e.size_set ? e.size.x : srcs[i].z * e.px;
		Fvector2 off;
		if (e.align == SElem::aCenter)
		{
			if (i)		x += prev_w * 0.5f + gap + w * 0.5f;
			off.set		(x, 0.f);
		}
		else
		{
			off.set		(e.align == SElem::aRight ? -x : x, 0.f);
			x			+= w + gap;
		}
		prev_w			= w;
		add				(out, C, e, &srcs[i], colors[i], &off);
	}
}

static bool ammo_src(const SProfile& P, LPCSTR ammo, Fvector4& out)
{
	LPCSTR S = P.ammo_icons.c_str();
	if (!ammo || !S || !s_ini->section_exist(S))	return false;
	if (s_ini->line_exist(S, ammo))			{ out = s_ini->r_fvector4(S, ammo);			return true; }
	if (s_ini->line_exist(S, "default"))	{ out = s_ini->r_fvector4(S, "default");	return true; }
	return false;
}

static CGameFont* font_by_name(LPCSTR n)
{
	CFontManager& F = *UI()->Font();
	if (!xr_strcmp(n, "graffiti19"))	return F.pFontGraffiti19Russian;
	if (!xr_strcmp(n, "graffiti22"))	return F.pFontGraffiti22Russian;
	if (!xr_strcmp(n, "graffiti32"))	return F.pFontGraffiti32Russian;
	if (!xr_strcmp(n, "graffiti50"))	return F.pFontGraffiti50Russian;
	if (!xr_strcmp(n, "letterica16"))	return F.pFontLetterica16Russian;
	if (!xr_strcmp(n, "letterica25"))	return F.pFontLetterica25;
	if (!xr_strcmp(n, "arial_14"))		return F.pFontArial14;
	if (!xr_strcmp(n, "medium"))		return F.pFontMedium;
	return F.pFontLetterica18Russian;
}

// where the bone (plus its offset) shows on screen, in UI units: the hud's own projection (hud fov), the way
// r_dsgraph_render_hud draws the weapon
// A bone the motion does not move can be parked at the model's origin, which on a hud model is next to the eye
// (the AK's `shell` sits there outside the jam and ejection motions): it projects miles off the screen. Such a
// bone -- nearer the eye than this along the view -- is passed over for the next one in the list.
static const float MIN_BONE_DEPTH	= 0.05f;	// m

static bool project_bone(attachable_hud_item* hi, const SProfile& P, Fvector2& out, bool log)
{
	IKinematics* K	= hi->m_model;
	if (!K)			return false;

	Fmatrix Ph, FT;
	Ph.build_projection	(deg2rad(psHUD_FOV * Device.fFOV_HUD), Device.fASPECT, VIEWPORT_NEAR, 100.f);
	FT.mul				(Ph, Device.mView);

	bool got		= false;
	const u32 n		= P.bones.size();
	for (u32 i = 0; i <= n; ++i)
	{
		const u16 id	= (i < n) ? K->LL_BoneID(P.bones[i]) : K->LL_GetBoneRoot();	// the root goes last
		LPCSTR name		= (i < n) ? P.bones[i].c_str() : "<root>";
		if (id == BI_NONE)
		{
			if (log)	Msg("~ [mag_check]   bone [%s]: not in the model", name);
			continue;
		}
		Fvector p;
		K->LL_GetTransform(id).transform_tiny(p, P.bone_offset);
		hi->m_item_transform.transform_tiny(p);
		Fvector4 c;
		FT.transform	(c, p);
		const bool ok	= c.w >= MIN_BONE_DEPTH && _valid(c.x) && _valid(c.y);
		if (log)
			Msg("~ [mag_check]   bone [%s]: depth %.3f m, screen %.1f, %.1f%s", name, c.w,
				(c.x * 0.5f + 0.5f) * UI_BASE_WIDTH, (0.5f - c.y * 0.5f) * UI_BASE_HEIGHT,
				ok ? (got ? "" : "  <- used") : "  (too near the eye, passed over)");
		if (ok && !got)
		{
			out.set		((c.x * 0.5f + 0.5f) * UI_BASE_WIDTH, (0.5f - c.y * 0.5f) * UI_BASE_HEIGHT);
			got			= true;
			if (!log)	break;
		}
	}
	return			got;
}

// debug: one line per step reached, once per check
static void dbg(u32 check, u32 step, LPCSTR fmt, ...)
{
	if (!s_debug)	return;
	if (check == s_dbg_check && step <= s_dbg_step)	return;
	s_dbg_check	= check;
	s_dbg_step	= step;
	string1024	buf;
	va_list		args;
	va_start	(args, fmt);
	vsprintf_s	(buf, sizeof(buf), fmt, args);
	va_end		(args);
	Msg			("~ [mag_check] %s", buf);
}

void Draw()
{
	if (!s_ini)		return;
	CActor* A		= smart_cast<CActor*>(Level().CurrentViewEntity());
	if (!A || !A->g_Alive() || !A->HUDview())	return;
	CWeaponMagazined* W = smart_cast<CWeaponMagazined*>(A->inventory().ActiveItem());
	if (!W || !W->IsMagCheckPlaying())			return;
	const u32 chk		= W->MagCheckStartTm();
	const SProfile* P	= FindProfile(W->cNameSect());
	attachable_hud_item* hi = W->HudItemData();
	dbg					(chk, 1, "[%s] check on: profile [%s], hud item %s, motion [%s]", W->cNameSect().c_str(),
						 P ? P->name.c_str() : "-", hi ? "yes" : "NO", W->CurrentMotion().c_str());
	if (!P || !hi)		return;

	// alpha: in after the start (+ delay), out to the end (- early)
	const float t		= float(Device.dwTimeGlobal - W->MagCheckStartTm()) * 0.001f;
	const float len		= float(W->MagCheckEndTm() - W->MagCheckStartTm()) * 0.001f;
	const float a_in	= (t - P->show_delay) / _max(P->fade_in, 0.001f);
	const float a_out	= (len - P->hide_early - t) / _max(P->fade_out, 0.001f);
	SCtx C;
	C.alpha				= _min(a_in, a_out);
	clamp				(C.alpha, 0.f, 1.f);
	if (C.alpha <= 0.f)	return;
	dbg					(chk, 2, "visible: t %.2f of %.2f s, alpha %.2f", t, len, C.alpha);

	Fvector2 pt;
	if (P->follow || s_frozen_id != W->ID() || s_frozen_tm != W->MagCheckStartTm())
	{
		const bool log_bones = s_debug && s_dbg_bones != chk;	// every bone of the list, once per check
		s_dbg_bones	= chk;
		if (!project_bone(hi, *P, pt, log_bones))
		{
			// debug: put it in the middle of the screen, so the icons can be told apart from the projection
			if (!s_debug)	return;
			dbg			(chk, 3, "the bone did not project -- drawn in the middle instead");
			pt.set		(UI_BASE_WIDTH * 0.5f, UI_BASE_HEIGHT * 0.5f);
		}
		s_frozen_id		= W->ID();
		s_frozen_tm		= W->MagCheckStartTm();
		s_frozen_pt		= pt;
	}
	else
		pt				= s_frozen_pt;

	C.kx				= UI()->get_current_kx();
	C.scale				= P->scale;
	C.anchor.set		(pt.x + P->screen_offset.x * C.kx, pt.y + P->screen_offset.y);

	UIRender->SetShader	(*shader(P->texture));
	UIRender->GetActiveTextureResolution(C.ts);
	dbg					(chk, 4, "anchor %.1f, %.1f (UI 1024x768), texture [%s] %.0fx%.0f, kx %.3f, hud fov %.3f x %.1f",
						 C.anchor.x, C.anchor.y, P->texture.c_str(), C.ts.x, C.ts.y, C.kx, psHUD_FOV, Device.fFOV_HUD);
	if (C.ts.x <= 0.f || C.ts.y <= 0.f)	return;

	xr_vector<SCmd> cmds;
	const int rounds	= W->MagCheckRounds();
	const bool approx	= Approximate(*P);
	// the count's text, drawn after the icons; its rect counts for the back too
	CGameFont* F		= NULL;
	string16 txt;		txt[0] = 0;
	float txt_h = 0.f, txt_k = 1.f;		// the line's height (screen px) and its scale to the font's own
	Frect text_r;		text_r.set(0.f, 0.f, 0.f, 0.f);
	if (!P->count_mode)
	{
		// the fill goes from the empty_from side: along that axis, of its [fill_range.x, fill_range.y) the far
		// share k stays lit
		const int cap	= W->MagCheckCapacity();
		float k			= float(rounds) / float(cap);
		clamp			(k, 0.f, 1.f);
		// roughly: full, 3/4, 2/4, 1/4, empty -- only a full one reads full and only an empty one empty
		if (approx && k > 0.f && k < 1.f)
			k			= float(_min(_max(iFloor(k * 4.f + 0.5f), 1), 3)) * 0.25f;
		if (k > 0.f && P->mag_fill.on)
		{
			const Fvector4& fs	= P->mag_fill.src;
			const float lo		= P->fill_range.x, up = P->fill_range.y;
			Frect clip;			clip.set(0.f, 0.f, fs.z, fs.w);
			if (k < 1.f)
			{
				switch (P->empty_from)
				{
				case SProfile::eTop:	clip.y1 = lo + (1.f - k) * (up - lo);	break;
				case SProfile::eBottom:	clip.y2 = lo + k * (up - lo);			break;
				case SProfile::eLeft:	clip.x1 = lo + (1.f - k) * (up - lo);	break;
				case SProfile::eRight:	clip.x2 = lo + k * (up - lo);			break;
				}
			}
			add			(cmds, C, P->mag_fill, NULL, 0, NULL, &clip);
		}
		add				(cmds, C, P->mag_outline);

		// the next rounds in the order they go, the chamber (back()) first: a type changed at a reload leaves
		// the old one in the chamber. Empty: the type that will be loaded, dimmed.
		xr_vector<Fvector4> srcs;
		xr_vector<u32> colors;
		const xr_vector<CCartridge>& mag = W->MagCheckCartridges();
		const int n		= _min(P->ammo_count, int(mag.size()));
		for (int i = 0; i < n; ++i)
		{
			Fvector4 src;
			if (!ammo_src(*P, mag[mag.size() - 1 - i].m_ammoSect.c_str(), src))	continue;
			srcs.push_back(src);	colors.push_back(P->ammo.color);
		}
		Fvector4 src;
		if (!n && ammo_src(*P, W->MagCheckAmmoSect(), src))
		{
			srcs.push_back(src);	colors.push_back(P->ammo_empty_color);
		}
		add_row			(cmds, C, P->ammo, srcs, colors, P->ammo_gap);
	}
	else
	{
		// the rounds in the order they go: the chamber (back()) first
		xr_vector<Fvector4> srcs;
		xr_vector<u32> colors;
		const xr_vector<CCartridge>& mag = W->MagCheckCartridges();
		const int n		= _min(P->shell_count, int(mag.size()));
		for (int i = 0; i < n; ++i)
		{
			Fvector4 src;
			if (!ammo_src(*P, mag[mag.size() - 1 - i].m_ammoSect.c_str(), src))	continue;
			srcs.push_back(src);	colors.push_back(P->shell.color);
		}
		add_row			(cmds, C, P->shell, srcs, colors, P->shell_gap);

		F				= font_by_name(P->font.c_str());
		if (F)
		{
			// roughly, short of full: ~4 for 4-5, ~6 for 6-7 and so on; up to 3 the rounds' icons tell anyway
			const int cap	= W->MagCheckCapacity();
			if (approx && rounds > 3 && rounds < cap)
				xr_sprintf	(txt, "~%d", rounds & ~1);
			else
				xr_sprintf	(txt, "%d", rounds);
			// the font measures in screen px; back to UI units
			Fvector2 one;	UI()->ClientToScreenScaled(one, 1.f, 1.f);
			Fvector2 zero;	UI()->ClientToScreenScaled(zero, 0.f, 0.f);
			const float sx	= one.x - zero.x, sy = one.y - zero.y;
			// count_height: the line drawn that tall (both ways), the font's own height otherwise
			txt_h			= P->count_height > 0.f ? P->count_height * C.scale * sy : F->GetHeight();
			txt_k			= F->GetHeight() > 0.f ? txt_h / F->GetHeight() : 1.f;
			const float w	= F->SizeOf_(txt) * txt_k / sx;
			const float h	= txt_h / sy;
			float x			= C.anchor.x + P->count_pos.x * C.scale * C.kx;
			const float y	= C.anchor.y + P->count_pos.y * C.scale;
			if		(P->count_align == SElem::aRight)	x -= w;
			else if	(P->count_align == SElem::aCenter)	x -= w * 0.5f;
			text_r.set		(x, y - h * 0.5f, x + w, y + h * 0.5f);
		}
	}

	// the back: sized to what is drawn (back_pad), or where the profile puts it
	if (P->back.on)
	{
		if (P->back_auto && (cmds.size() || txt[0]))
		{
			Frect b;	b.set(flt_max, flt_max, -flt_max, -flt_max);
			for (u32 i = 0; i < cmds.size(); ++i)
			{
				const Frect& d = cmds[i].dst;
				b.x1 = _min(b.x1, d.x1);	b.y1 = _min(b.y1, d.y1);	b.x2 = _max(b.x2, d.x2);	b.y2 = _max(b.y2, d.y2);
			}
			if (txt[0])
			{
				b.x1 = _min(b.x1, text_r.x1);	b.y1 = _min(b.y1, text_r.y1);
				b.x2 = _max(b.x2, text_r.x2);	b.y2 = _max(b.y2, text_r.y2);
			}
			const float pxx = P->back_pad.x * C.scale * C.kx, pyy = P->back_pad.y * C.scale;
			b.x1 -= pxx;	b.x2 += pxx;	b.y1 -= pyy;	b.y2 += pyy;
			quad		(C.ts, b, P->back.src, with_alpha(P->back.color, C.alpha), no_clip());
		}
		else if (!P->back_auto)
		{
			Frect b		= elem_rect(C, P->back, P->back.src, NULL);
			quad		(C.ts, b, P->back.src, with_alpha(P->back.color, C.alpha), no_clip());
		}
	}
	for (u32 i = 0; i < cmds.size(); ++i)
		quad			(C.ts, cmds[i].dst, cmds[i].src, cmds[i].color, cmds[i].clip);

	if (F && txt[0])
	{
		Fvector2 fp;
		UI()->ClientToScreenScaled(fp, text_r.x1, text_r.y1);
		// the font keeps the height and width scale per string, at Out(): set them for this one, then put back
		const float h0	= F->GetHeight(), k0 = F->GetWidthScale();
		F->SetHeight	(txt_h);
		F->SetWidthScale(txt_k);
		F->SetAligment	(CGameFont::alLeft);
		F->SetColor		(with_alpha(P->count_color, C.alpha));
		F->Out			(fp.x, fp.y, "%s", txt);
		F->SetHeight	(h0);
		F->SetWidthScale(k0);
	}
}

} // namespace mag_check
