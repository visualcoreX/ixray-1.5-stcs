#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_Emitter.h"
#include "SoundRender_Core.h"
#include "SoundRender_Source.h"

#include "..\xrServerEntities\ai_sounds.h"

XRSOUND_API extern float psSoundCull;

SoundOcclusion CSoundRender_Emitter::query_occlusion()
{
	if (b2D || owner_data->g_type == SOUND_TYPE_WORLD_AMBIENT)
		return {};
	return SoundRender->get_occlusion(p_source.position, .2f, occluder);
}

inline u32 calc_cursor(const float& fTimeStarted, float& fTime, const float& fTimeTotal, const WAVEFORMATEX& wfx)
{
	
	if( fTime < fTimeStarted )
			fTime = fTimeStarted;// ������� �����������, ������ ��� ���� ������� �� �� ����� ��� �� �����
	R_ASSERT	((fTime-fTimeStarted)>=0.0f);
	while((fTime-fTimeStarted)>fTimeTotal) //looped
	{
		fTime -= fTimeTotal;
	}
	u32 curr_sample_num = iFloor((fTime-fTimeStarted)*wfx.nSamplesPerSec);
	return				curr_sample_num * (wfx.wBitsPerSample/8) * wfx.nChannels;
}

void CSoundRender_Emitter::update(float dt)
{
	float fTime			= SoundRender->fTimer_Value;
	float fDeltaTime	= SoundRender->fTimer_Delta;

	VERIFY2(!!(owner_data) || (!(owner_data)&&(m_current_state==stStopped)),"owner");
	VERIFY2(owner_data?*(int*)(&owner_data->feedback):1,"owner");

	if (bRewind){
		if (target)		SoundRender->i_rewind	(this);
		bRewind			= FALSE;
	}

	switch (m_current_state)	
	{
	case stStopped:
		break;
	case stStartingDelayed:
		if (iPaused)						break;
	    starting_delay						-= dt;
    	if (starting_delay<=0) 
        	m_current_state					= stStarting;
    	break;
	case stStarting:
		if (iPaused)						break;
		fTimeStarted						= fTime;
		fTimeToStop							= fTime + get_length_sec();
		fTimeToPropagade					= fTime;
		fade_volume							= 1.f;
		occlusion = query_occlusion();
		smooth_volume						= p_source.base_volume*p_source.volume*(owner_data->s_type==st_Effect?psSoundVEffects*psSoundVFactor:psSoundVMusic)*occlusion.gain;
		e_current = e_target= *SoundRender->get_environment	(p_source.position);
		if (update_culling(dt))	
		{
			m_current_state					= stPlaying;
			set_cursor						(0);
			SoundRender->i_start			(this);
		}
		else 
			m_current_state					= stSimulating;
		break;
	case stStartingLoopedDelayed:
		if (iPaused)						break;
	    starting_delay						-= dt;
    	if (starting_delay<=0) 
	    	m_current_state					= stStartingLooped;
    	break;
	case stStartingLooped:
		if (iPaused)						break;
		fTimeStarted						= fTime;
		fTimeToStop							= 0xffffffff;
		fTimeToPropagade					= fTime;
		fade_volume							= 1.f;
		occlusion = query_occlusion();
		smooth_volume						= p_source.base_volume*p_source.volume*(owner_data->s_type==st_Effect?psSoundVEffects*psSoundVFactor:psSoundVMusic)*occlusion.gain;
		e_current = e_target				= *SoundRender->get_environment	(p_source.position);
		if (update_culling(dt))
		{
			m_current_state		  			= stPlayingLooped;
			set_cursor						(0);
			SoundRender->i_start			(this);
		}else 
			m_current_state		  			= stSimulatingLooped;
		break;
	case stPlaying:
		if (iPaused)
		{
			if (target)
			{
				SoundRender->i_stop			(this);
				m_current_state				= stSimulating;
			}
			fTimeStarted					+= fDeltaTime;
			fTimeToStop						+= fDeltaTime;
			fTimeToPropagade				+= fDeltaTime;
			break;
		}
		if(fTime>=fTimeToStop)
		{
			// STOP
			m_current_state					= stStopped;
			SoundRender->i_stop				(this);
		}else{
			if (!update_culling(dt)) 
			{
				// switch to: SIMULATE
				m_current_state				= stSimulating;		// switch state
				SoundRender->i_stop			(this);
			}else
			{
				// We are still playing
				update_environment			(dt);
			}
		}
		break;
	case stSimulating:
		if (iPaused)
		{
			fTimeStarted					+= fDeltaTime;
			fTimeToStop						+= fDeltaTime;
			fTimeToPropagade				+= fDeltaTime;
			break;
		}
		if (fTime>=fTimeToStop)
		{
			// STOP
			m_current_state					= stStopped;
		}else{
			u32 ptr						= calc_cursor(	fTimeStarted, 
														fTime, 
														get_length_sec(), 
														source()->m_wformat); 
			set_cursor					(ptr);

			if (update_culling(dt))
			{
				// switch to: PLAY
				m_current_state				= stPlaying;
/*
				u32 ptr						= calc_cursor(	fTimeStarted, 
															fTime, 
															get_length_sec(), 
															source()->m_wformat); 
				set_cursor					(ptr);
*/
				SoundRender->i_start		(this);
			}
		}
		break;
	case stPlayingLooped:
		if (iPaused)
		{
			if (target)
			{
				SoundRender->i_stop			(this);
				m_current_state				= stSimulatingLooped;
			}
			fTimeStarted					+= fDeltaTime;
			fTimeToPropagade				+= fDeltaTime;
			break;
		}
		if (!update_culling(dt))
		{
			// switch to: SIMULATE
			m_current_state					= stSimulatingLooped;	// switch state
			SoundRender->i_stop				(this);
		}else
		{
			// We are still playing
			update_environment				(dt);
		}
		break;
	case stSimulatingLooped:
		if (iPaused)
		{
			fTimeStarted					+= fDeltaTime;
			fTimeToPropagade				+= fDeltaTime;
			break;
		}
		if (update_culling(dt))
		{
			// switch to: PLAY
			m_current_state				=	stPlayingLooped;	// switch state
			u32 ptr						= calc_cursor(	fTimeStarted, 
														fTime, 
														get_length_sec(), 
														source()->m_wformat);
			set_cursor					(ptr);

			SoundRender->i_start			(this);
		}
		break;
	}

	// if deffered stop active and volume==0 -> physically stop sound
	if (bStopping&&fis_zero(fade_volume)) 
		i_stop();

	// a fade-out that has reached silence frees the voice instead of playing the rest of the file mute
	if (m_current_state!=stStopped && !update_fade_out())
		i_stop();

	VERIFY2(!!(owner_data) || (!(owner_data)&&(m_current_state==stStopped)),"owner");
	VERIFY2(owner_data?*(int*)(owner_data->feedback):1,"owner");

	// footer
	bMoved									= FALSE;
	if (m_current_state != stStopped)
	{
		if (fTime	>=	fTimeToPropagade)		
			Event_Propagade					();
	}else 
	if (owner_data)	
	{
		VERIFY(this==owner_data->feedback);
		owner_data->feedback				= 0; 
		owner_data							= 0; 
	}
}

IC void	volume_lerp(float& c, float t, float s, float dt)
{
	float diff		= t - c;
	float diff_a	= _abs(diff);
	if (diff_a<EPS_S) { c = t; return; }
	float mot		= s*dt;
	if (mot>diff_a) mot=diff_a;
	c				+= (diff/diff_a)*mot;
}

BOOL CSoundRender_Emitter::update_culling(float dt)
{
	// The cull decision must NOT depend on the master volume sliders. Both tests below compare an
	// amplitude that already carries the master volume as a factor, so playing at snd_volume_eff 0.1
	// used to shrink every effect's cull radius 10x: the fade_scale test flipped negative and
	// fade_volume dropped to 0 in 100 ms *while the sound was still playing* -> distant sounds come
	// out chopped. Quiet-authored ones go first: an NPC step is base_volume 0.45 * power 0.9 (run) /
	// 0.25 (walk), which put the fade radius at ~8 m / ~2 m instead of ~81 m / ~22 m.
	// Scaling the threshold by the same master volume cancels it out of both tests, so the audible
	// radius is a property of the sound and the distance only -- the slider just makes it quieter.
	const float	master_volume	= (owner_data->s_type==st_Effect)?psSoundVEffects*psSoundVFactor:psSoundVMusic;
	if (master_volume<=EPS_S)											{ smooth_volume = 0; return FALSE; }
	const float	cull			= psSoundCull*master_volume;

	if (b2D)
	{
		occlusion = {};
		curve_volume		= 1.f;
		fade_volume			+= dt*10.f*(bStopping?-1.f:1.f);
	}else{
		// Check range
		float	dist		= SoundRender->listener_position().distance_to	(p_source.position);
		if (dist>p_source.max_distance)										{ smooth_volume = 0; return FALSE; }

		// Calc attenuated volume
		float att			= distance_attenuation(dist);
		curve_volume		= custom_attenuation() ? att : 1.f;
		float fade_scale	= bStopping||(att*p_source.base_volume*p_source.volume*master_volume<cull)?-1.f:1.f;
		fade_volume			+=	dt*10.f*fade_scale;

		// Update occlusion
		const SoundOcclusion wanted = query_occlusion();
		volume_lerp(occlusion.gain, wanted.gain, 1.f, dt);
		volume_lerp(occlusion.gain_hf, wanted.gain_hf, 1.f, dt);
		clamp(occlusion.gain, 0.f, 1.f);
		clamp(occlusion.gain_hf, 0.f, 1.f);
	}
	clamp				(fade_volume,0.f,1.f);
	// Update smoothing
	smooth_volume		= .9f*smooth_volume + .1f*(p_source.base_volume*p_source.volume*master_volume*occlusion.gain*fade_volume);
	if (smooth_volume<cull)									return FALSE;	// allow volume to go up
	// Here we has enought "PRIORITY" to be soundable
	// If we are playing already, return OK
	// --- else check availability of resources
	if (target)			return	TRUE;
	else				return	SoundRender->i_allow_play	(this);
}

float CSoundRender_Emitter::priority()
{
	float	dist		= SoundRender->listener_position().distance_to	(p_source.position);
	float	att			= distance_attenuation(dist);
	return	smooth_volume*att*priority_scale;
}

bool CSoundRender_Emitter::custom_attenuation()
{
	return				source()->m_bCustomAttenuation;
}

// How loud the distance leaves the sound, for culling and priority. A source with a curve of its own
// gets exactly that (and it is what reaches AL_GAIN); the rest keep the old estimate of OpenAL's rolloff.
float CSoundRender_Emitter::distance_attenuation(float dist)
{
	if (custom_attenuation())
		return			b2D ? 1.f : source()->m_Attenuation.gain(dist, p_source.min_distance, p_source.max_distance);

	float	att			= p_source.min_distance/(psSoundRolloff*dist);	clamp(att,0.f,1.f);
	return	att;
}

void CSoundRender_Emitter::update_environment(float dt)
{
	if (bMoved)			e_target	= *SoundRender->get_environment	(p_source.position);
	e_current.lerp		(e_current,e_target, dt);

}
