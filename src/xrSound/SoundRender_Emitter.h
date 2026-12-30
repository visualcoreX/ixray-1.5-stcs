#ifndef SoundRender_EmitterH
#define SoundRender_EmitterH
#pragma once

#include "soundrender.h"
#include "soundrender_environment.h"

class CSoundRender_Emitter : public CSound_emitter
{
	float						starting_delay;
public:
	enum State
	{
		stStopped		= 0,

		stStartingDelayed,
		stStartingLoopedDelayed,

		stStarting,
		stStartingLooped,

		stPlaying,
		stPlayingLooped,

		stSimulating,
		stSimulatingLooped,

		stFORCEDWORD	= u32(-1)
	};
public:
#ifdef DEBUG
	u32							dbg_ID;
#endif

	CSoundRender_Target*		target;
	IC CSoundRender_Source*		source	()	{return(CSoundRender_Source*)owner_data->handle;};
	ref_sound_data_ptr			owner_data;
	
	u32							get_bytes_total()const;
	float						get_length_sec()const;

	float						priority_scale;
	float						smooth_volume;
	SoundOcclusion              occlusion;
	SoundOcclusion              query_occlusion();
	float						fade_volume;
	float						curve_volume;			// the source's own distance curve, applied by us into AL_GAIN; 1 with OpenAL rolloff
	float						envelope_volume;		// the fade-out laid over this instance (set_fade_out), into AL_GAIN; 1 without one
	sound_fade_out				fade_out;				// end <= 0: none
	sound_fade_out				cut;					// cut_out's linear fade, same time base; end <= 0: none
	struct SDuck				{						// duck(), same time base, levels in dB (<= 0); end <= 0: none
		float					from, depth;			// the level before <start>, and the one held
		float					start, down, up, end;	// starts down / is down / starts up / is back
	}							m_duck;
	float						duck_db					(float t) const;
	Fvector						occluder	[3];

	State						m_current_state;
	u32							m_stream_cursor;
	u32							m_cur_handle_cursor;
	CSound_params				p_source;
	CSoundRender_Environment	e_current;
	CSoundRender_Environment	e_target;

	int							iPaused;
	BOOL						bMoved;
	BOOL						b2D;
	BOOL						bStopping;
	BOOL						bRewind;
	float						fTimeStarted;			// time of "Start"
	float						fTimeToStop;			// time to "Stop"
	float						fTimeToPropagade;

	u32							marker;
	void						i_stop					();
	
	void						set_cursor				(u32 p);
	u32							get_cursor				(bool b_absolute) const;
	void						move_cursor				(int offset);

public:
	void						Event_Propagade			();
	void						Event_ReleaseOwner		();
	BOOL						isPlaying				(void)					{ return m_current_state!=stStopped; }

	virtual BOOL				is_2D					()						{ return b2D; }
	virtual void				switch_to_2D			();
	virtual void				switch_to_3D			();
	virtual void				set_position			(const Fvector &pos);
	virtual void				set_frequency			(float scale)			{ VERIFY(_valid(scale));			p_source.freq=scale;}
	virtual void				set_range				(float min, float max)	{ VERIFY(_valid(min)&&_valid(max));	p_source.min_distance=min; p_source.max_distance=max;}
	virtual void				set_volume				(float vol)				{ if(!_valid(vol)) vol=0.0f;		p_source.volume=vol;}
	virtual void				set_priority			(float p)				{ priority_scale = p;									}
	virtual void				set_fade_out			(const sound_fade_out& fade);
	virtual void				cut_out					(float delay, float length);
	virtual void				duck					(float delay, float attack, float hold, float release, float db);
	bool						own_time				(float& now) const;	// false: over already
	virtual	const CSound_params* get_params				()						{ return &p_source;										}

	void						fill_block				(void*	ptr, u32 size);
	void						fill_data				(u8*	ptr, u32 offset, u32 size);

	float						priority				();
	float						distance_attenuation	(float dist);
	bool						custom_attenuation		();
	void						start					(ref_sound* _owner, BOOL _loop, float delay);
	void						cancel					();						// manager forces out of rendering
	void						update					(float dt);
	BOOL						update_culling			(float dt);
	void						update_environment		(float dt);
	bool						update_fade_out			();		// false: faded out, stop now
	void						rewind					();
	virtual void				stop					(BOOL bDeffered);
	void						pause					(BOOL bVal, int id);

	virtual u32					play_time				();

	CSoundRender_Emitter		();
	~CSoundRender_Emitter		();
};
#endif