#include "stdafx.h"
#pragma hdrstop

#include "soundrender_TargetA.h"
#include "soundrender_emitter.h"
#include "soundrender_source.h"
#include <AL/alext.h>

xr_vector<u8> g_target_temp_data;

CSoundRender_TargetA::CSoundRender_TargetA():CSoundRender_Target()
{
    cache_gain			= 0.f;
    cache_pitch			= 1.f;
    for (int i=0; i<max_sends; ++i)
        cache_send[i]	= ALuint(-1);
    pSource				= 0;
}

CSoundRender_TargetA::~CSoundRender_TargetA()
{
}

BOOL	CSoundRender_TargetA::_initialize		()
{
	inherited::_initialize();
    cache_gain_hf = 1.f;
    // initialize buffer
	A_CHK(alGenBuffers	(sdef_target_count, pBuffers));	
    alGenSources		(1, &pSource);
    ALenum error_		= alGetError();
    if (AL_NO_ERROR==error_){
        A_CHK(alSourcei	(pSource, AL_LOOPING, AL_FALSE));
        A_CHK(alSourcef	(pSource, AL_MIN_GAIN, 0.f));
        A_CHK(alSourcef	(pSource, AL_MAX_GAIN, 1.f));
        A_CHK(alSourcef	(pSource, AL_GAIN, 	cache_gain));
        A_CHK(alSourcef	(pSource, AL_PITCH,	cache_pitch));
		// a brand new source sends nowhere; _restart comes through here too
        for (int i=0; i<max_sends; ++i)
            cache_send[i]	= ALuint(-1);
        return			TRUE;
    }else{
    	Msg				("! sound: OpenAL: Can't create source. Error: %s.",(LPCSTR)alGetString(error_));
        return 			FALSE;
    }
}

void	CSoundRender_TargetA::_destroy		()
{
	// clean up target
	if (alIsSource(pSource))	
		alDeleteSources	(1, &pSource);
	A_CHK(alDeleteBuffers		(sdef_target_count, pBuffers));
}

void CSoundRender_TargetA::_restart()
{
	_destroy();
	_initialize();
}

void CSoundRender_TargetA::start			(CSoundRender_Emitter* E)
{
    inherited::start(E);

	// Calc storage
	buf_block		= sdef_target_block * E->source()->m_wformat.nAvgBytesPerSec / 1000;
}

bool CSoundRender_TargetA::needs_mono_expansion() const
{
	return SoundRenderA && SoundRenderA->hrtf_direct_channels() &&
		m_pEmitter->b2D && m_pEmitter->source()->channels_num() == 1;
}

// All buffers in a queue must have the same format. Reset the route on
// every new queue since the previous emitter may have used direct channels.
void CSoundRender_TargetA::queue_blocks()
{
	const bool stereo = m_pEmitter->source()->channels_num() == 2;
	const bool bypass = SoundRenderA && SoundRenderA->hrtf_direct_channels();
	expand_mono = needs_mono_expansion();
	if (bypass)
	{
		A_CHK(alSourcei(pSource, AL_DIRECT_CHANNELS_SOFT, (stereo || expand_mono) ? AL_TRUE : AL_FALSE));
	}

	for (u32 i = 0; i < sdef_target_count; ++i)
		fill_block(pBuffers[i]);
	A_CHK(alSourceQueueBuffers(pSource, sdef_target_count, pBuffers));
	A_CHK(alSourcePlay(pSource));
}

void	CSoundRender_TargetA::render		()
{
	queue_blocks();

    inherited::render();
}

void	CSoundRender_TargetA::stop			()
{
	if (rendering)
	{
		A_CHK		(alSourceStop(pSource));
		A_CHK		(alSourcei	(pSource, AL_BUFFER,   NULL));
		A_CHK		(alSourcei	(pSource, AL_SOURCE_RELATIVE,	TRUE));
	}
    inherited::stop	();
}

void	CSoundRender_TargetA::rewind			()
{
	inherited::rewind();

	A_CHK			(alSourceStop(pSource));
	A_CHK			(alSourcei	(pSource, AL_BUFFER,   NULL));
	queue_blocks();
}

void	CSoundRender_TargetA::update			()
{
	inherited::update();

	ALint			processed;
    // Get status
    A_CHK			(alGetSourcei(pSource, AL_BUFFERS_PROCESSED, &processed));

    while (processed > 0)
	{
		ALuint			BufferID;
        A_CHK			(alSourceUnqueueBuffers(pSource, 1, &BufferID));
        fill_block		(BufferID);
        A_CHK			(alSourceQueueBuffers(pSource, 1, &BufferID));
        --processed;
    }

    // check play status -- if stopped then queue was not being filled fast enough.
    // On underrun the source goes AL_STOPPED and OpenAL marks ALL its buffers processed, so this
    // must run after the refill too, not only when processed == 0 -- otherwise it never restarts.
    // The engine never pauses sources (no alSourcePause), so any non-playing source is an underrun.
    ALint		state;
    A_CHK		(alGetSourcei(pSource, AL_SOURCE_STATE, &state));
    if (state != AL_PLAYING)
	{
//		Log		("Queuing underrun detected.");
		A_CHK	(alSourcePlay(pSource));
    }
}

void	CSoundRender_TargetA::clear_sends(ALuint slot_)
{
	const int	sends	= SoundRenderA ? _min(int(SoundRenderA->max_sends()), int(max_sends)) : 0;
	for (int i=0; i<sends; ++i)
	{
		// the ones going to <slot_>, and any not known yet
		if (cache_send[i]!=slot_ && cache_send[i]!=ALuint(-1))	continue;
		alSource3i		(pSource, AL_AUXILIARY_SEND_FILTER, AL_EFFECTSLOT_NULL, i, AL_FILTER_NULL);
		cache_send[i]	= ALuint(-1);
	}
}

void	CSoundRender_TargetA::fill_parameters()
{
	CSoundRender_Emitter* SE = m_pEmitter; VERIFY(SE);

	inherited::fill_parameters();

    // 3D params
	VERIFY2(m_pEmitter, SE->source()->file_name());
    A_CHK(alSourcef	(pSource, AL_REFERENCE_DISTANCE, 	m_pEmitter->p_source.min_distance));

	VERIFY2(m_pEmitter,SE->source()->file_name());
    A_CHK(alSourcef	(pSource, AL_MAX_DISTANCE, 			m_pEmitter->p_source.max_distance));

	VERIFY2(m_pEmitter,SE->source()->file_name                                       ());
	A_CHK(alSource3f(pSource, AL_POSITION,	 			m_pEmitter->p_source.position.x,m_pEmitter->p_source.position.y,-m_pEmitter->p_source.position.z));

	VERIFY2(m_pEmitter,SE->source()->file_name());
    A_CHK(alSourcei	(pSource, AL_SOURCE_RELATIVE,		m_pEmitter->b2D));

	// a source with its own curve is attenuated by us (curve_volume, folded into the gain below), so
	// OpenAL must not roll it off a second time
	A_CHK(alSourcef	(pSource, AL_ROLLOFF_FACTOR,		m_pEmitter->custom_attenuation() ? 0.f : psSoundRolloff));
	// The aux sends (the reverb) have a rolloff of their own, AL_ROOM_ROLLOFF_FACTOR, and it defaults to 0:
	// left alone, a distant sound fed the reverb as loud as one next to the listener, so a far-off radio
	// was heard by its reverb alone. Now the send falls off with the dry sound (sound_reverb.ltx "rolloff"
	// scales it); a custom curve is already in the gain, which the sends get too.
	const float		room_rolloff	= m_pEmitter->custom_attenuation() ? 0.f : psSoundRolloff*(SoundRenderA ? SoundRenderA->reverb_rolloff() : 1.f);
	A_CHK(alSourcef	(pSource, AL_ROOM_ROLLOFF_FACTOR,	room_rolloff));

	// Never carry the previous emitter's direct filter over to a 2D voice.
	const float hf = SE->b2D ? 1.f : SE->occlusion.gain_hf;
	if (SoundRenderA && hf != cache_gain_hf)
	{
		SoundRenderA->apply_occlusion_filter(pSource, hf);
		cache_gain_hf = hf;
	}

	// Feed the reverb. Everything else was already in place -- the auxiliary slot, the EAXREVERB
	// effect and the environment written into it every frame -- but a slot only hears what sources
	// SEND to it, and nothing in xrSound ever set this. That is why the whole EFX chain was silent.
	// With the convolution reverb, send N feeds space N (SoundRender_CoreA_Reverb.cpp).
	const int	sends	= SoundRenderA ? _min(int(SoundRenderA->max_sends()), int(max_sends)) : 0;
	const ALuint filter = needs_mono_expansion() ? SoundRenderA->mono_send_filter() : AL_FILTER_NULL;
	for (int i=0; i<sends; ++i)
	{
		const ALuint _aux = SoundRenderA->get_send_slot(i, m_pEmitter);
		if (_aux != cache_send[i] || filter != cache_send_filter)
		{
			cache_send[i]	= _aux;
			A_CHK(alSource3i(pSource, AL_AUXILIARY_SEND_FILTER, _aux, i, _aux ? filter : AL_FILTER_NULL));
		}
	}

	VERIFY2(m_pEmitter,SE->source()->file_name());
	cache_send_filter = filter;
    float	_gain	= m_pEmitter->smooth_volume*m_pEmitter->curve_volume*m_pEmitter->envelope_volume;	clamp	(_gain,EPS_S,1.f);
    if (!fsimilar(_gain,cache_gain, 0.01f))
	{
        cache_gain	= _gain;
        A_CHK(alSourcef	(pSource, AL_GAIN,				_gain));
    }

	VERIFY2(m_pEmitter,SE->source()->file_name());
    float	_pitch	= m_pEmitter->p_source.freq;			clamp	(_pitch,EPS_L,2.f);
    if (!fsimilar(_pitch,cache_pitch)){
        cache_pitch	= _pitch;
        A_CHK(alSourcef	(pSource, AL_PITCH,				_pitch));
    }
	VERIFY2(m_pEmitter,SE->source()->file_name());
}

void	CSoundRender_TargetA::fill_block	(ALuint BufferID)
{
	R_ASSERT			(m_pEmitter);

	const ALuint bytes = expand_mono ? 2 * buf_block : buf_block;
	if (g_target_temp_data.size() < bytes)
		g_target_temp_data.resize(bytes);
	m_pEmitter->fill_block(&g_target_temp_data.front(), buf_block);

	// Direct channels requires multichannel PCM. Expand backwards in place
	// at OpenAL Soft's stereo center level (about -4.5 dB per channel).
	// The decoder and its playback cursor still use the original mono bytes.
	if (expand_mono)
	{
		s16* pcm = reinterpret_cast<s16*>(&g_target_temp_data.front());
		for (u32 i = buf_block / sizeof(s16); i > 0; --i)
		{
			const s16 sample = static_cast<s16>(pcm[i - 1] * CSoundRender_CoreA::mono_center_gain);
			pcm[2 * i - 2] = pcm[2 * i - 1] = sample;
		}
	}
	const ALenum format = (expand_mono || m_pEmitter->source()->channels_num() == 2) ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
	A_CHK(alBufferData(BufferID, format, &g_target_temp_data.front(), bytes, m_pEmitter->source()->m_wformat.nSamplesPerSec));
}
void CSoundRender_TargetA::source_changed()
{
	dettach();
	attach();
}
