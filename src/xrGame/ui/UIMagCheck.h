#pragma once

// Mag check (experimental). A hold of the reload key plays the jam inspect's hands over the weapon's own idle
// pose (CWeaponMagazined::StartMagCheck), and while that runs a small block next to a bone of the weapon shows
// what is in it: a magazine icon that empties with the rounds plus the type of the next round, or -- for a
// weapon loaded a round at a time (pump shotguns) -- the count and the first few rounds in the order they go.
// Everything is set in configs\ui\mag_check.ltx; `mag_check_reload` in the console re-reads it.

namespace mag_check
{
	// an icon: where it is on the texture (px) and where it goes (UI units, relative to the anchor)
	struct SElem
	{
		enum { aCenter, aLeft, aRight };
		Fvector4	src;		// x, y, w, h on the texture, px
		Fvector2	pos;		// offset from the anchor: of its centre, or of the middle of its left / right edge
		Fvector2	size;		// drawn size, when size_set...
		bool		size_set;
		float		px;			// ...else the src size times this (UI units per texture px)
		int			align;		// what `pos` places: aCenter, aLeft (left edge), aRight (right edge)
		u32			color;
		bool		on;
	};

	struct SProfile
	{
		shared_str	name;
		// motion
		shared_str	hands_anim;		// alias the hands play (default anm_fakeshoot)...
		shared_str	hands_state;	// ...with this state token forced (default _jammed, "" = none)
		float		anim_speed;		// the motion (and its camera anm) plays this many times as fast
		bool		own_item;		// true: the weapon plays the hands motion's own part (anm_bore), not its idle
		shared_str	hands_sound;	// the weapon's sound alias played with it (sndBore), "" = none
		bool		exact;			// the exact count at any difficulty (a magazine with witness holes)
		// anchor
		xr_vector<shared_str> bones;	// the first one the hud model has
		Fvector		bone_offset;	// in the bone's space, m
		Fvector2	screen_offset;	// UI units, added after the projection
		bool		follow;			// false: the anchor stays where it was when the check started
		// look
		shared_str	texture;
		float		scale;
		float		fade_in, fade_out;	// s
		float		show_delay;			// s after the motion starts before the fade-in begins
		float		hide_early;			// s before the motion ends that the fade-out is over
		bool		count_mode;			// true: number + rounds in order (pump shotguns); false: magazine
		SElem		back;
		Fvector2	back_pad;			// back_pad set: the back is sized to what is drawn, plus this on each side
		bool		back_auto;
		SElem		mag_outline;
		SElem		mag_fill;
		enum { eTop, eBottom, eLeft, eRight };
		int			empty_from;			// the side of the magazine the fill goes from as it empties
		Fvector2	fill_range;			// px of mag_fill.src along that axis (from its top / left) at full .. at empty
		SElem		ammo;				// mag mode: the first of the row of the next rounds (src from the ammo map)
		int			ammo_count;			// ...how many of them
		float		ammo_gap;			// ...UI units between one and the next
		u32			ammo_empty_color;	// ...when the magazine is empty (the type that will be loaded)
		shared_str	ammo_icons;			// section: ammo section = x, y, w, h
		// count mode
		shared_str	font;
		Fvector2	count_pos;
		float		count_height;		// UI units the font's line is drawn at (0 = the font's own)
		int			count_align;		// SElem::aCenter / aLeft / aRight: what count_pos places
		u32			count_color;
		SElem		shell;				// the first of the row; src from the ammo map
		float		shell_gap;			// UI units between one round and the next
		int			shell_count;
	};

	bool			Enabled			();
	bool			Debug			();	// [mag_check] debug = true: log what the check does
	u32				HoldTimeMs		();
	// from [mag_check] approx_difficulty on (master), a profile without `exact` shows the count roughly
	bool			Approximate		(const SProfile& P);
	// the weapon section's profile, else its hud section's, else NULL
	const SProfile*	FindProfile		(const shared_str& weapon_sect);
	void			Reload			();
	// the UI pass (CUI::Render), whatever the indicators are set to
	void			Draw			();
}
