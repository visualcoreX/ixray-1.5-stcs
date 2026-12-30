#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_CoreA.h"
#include "SoundRender_TargetA.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Environment.h"
#include <AL/alext.h>

CSoundRender_CoreA*	SoundRenderA = nullptr; 

CSoundRender_CoreA::CSoundRender_CoreA	():CSoundRender_Core()
{
	pDevice = nullptr;
	pDeviceList = nullptr;
	pContext = nullptr;
	for (int i=0; i<srs_count; ++i)
	{
		conv_space& C	= m_conv[i];
		C.slot			= 0;
		C.effect		= 0;
		C.buffer		= 0;
		C.weight		= 0.f;
		C.applied_gain	= -1.f;
		C.idle			= 0.f;
		C.ok			= false;
		C.live			= false;
	}
}

CSoundRender_CoreA::~CSoundRender_CoreA	()
{
    if (m_is_supported)
    {
        alDeleteEffects(1, &effect);
        if (alIsAuxiliaryEffectSlot(slot))
            alDeleteAuxiliaryEffectSlots(1, &slot);
    }
}

// load_reverb loads the given initial reverb properties into the given OpenAL
//  effect object, and returns non-zero on success.
int CSoundRender_CoreA::load_reverb(ALuint effect_, const EFXEAXREVERBPROPERTIES* reverb)
{
    ALenum err;

    // Prepare the effect for EAX Reverb.
    alEffecti(effect_, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
    if ((err = alGetError()) != AL_NO_ERROR)
    {
        Msg("Failed to load the EAX reverb effect: %s (0x%04x)\n", alGetString(err), err);
        return 0;
    }

    // Load the reverb properties.
    A_CHK(alEffectf(effect_, AL_EAXREVERB_DENSITY, reverb->flDensity));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_DIFFUSION, reverb->flDiffusion));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_GAIN, reverb->flGain));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_GAINHF, reverb->flGainHF));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_GAINLF, reverb->flGainLF));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_DECAY_TIME, reverb->flDecayTime));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_DECAY_HFRATIO, reverb->flDecayHFRatio));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_DECAY_LFRATIO, reverb->flDecayLFRatio));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_REFLECTIONS_GAIN, reverb->flReflectionsGain));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_REFLECTIONS_DELAY, reverb->flReflectionsDelay));
    A_CHK(alEffectfv(effect_, AL_EAXREVERB_REFLECTIONS_PAN, reverb->flReflectionsPan));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_LATE_REVERB_GAIN, reverb->flLateReverbGain));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_LATE_REVERB_DELAY, reverb->flLateReverbDelay));
    A_CHK(alEffectfv(effect_, AL_EAXREVERB_LATE_REVERB_PAN, reverb->flLateReverbPan));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_ECHO_TIME, reverb->flEchoTime));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_ECHO_DEPTH, reverb->flEchoDepth));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_MODULATION_TIME, reverb->flModulationTime));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_MODULATION_DEPTH, reverb->flModulationDepth));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, reverb->flAirAbsorptionGainHF));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_HFREFERENCE, reverb->flHFReference));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_LFREFERENCE, reverb->flLFReference));
    A_CHK(alEffectf(effect_, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, reverb->flRoomRolloffFactor));
    A_CHK(alEffecti(effect_, AL_EAXREVERB_DECAY_HFLIMIT, reverb->iDecayHFLimit));

    // Check if an error occured, and return failure if so.
    if ((err = alGetError()) != AL_NO_ERROR)
    {
        Msg("Error setting up reverb effect: %s\n", alGetString(err));
        return 0;
    }
   
    return 1;
}

ALuint CSoundRender_CoreA::get_send_slot(int send, CSoundRender_Emitter* E) const
{
    // m_is_supported says the slot and the effect were created; snd_efx is the player's switch,
    // which until now nothing in xrSound read. Gating the send here is enough to turn the
    // reverb off completely -- with no source feeding it, the slot has nothing to process.
    if (!m_is_supported)                return AL_EFFECTSLOT_NULL;
    if (!psSoundFlags.test(ss_EFX))     return AL_EFFECTSLOT_NULL;

    // kept dry: music, the paths sound_reverb.ltx excludes, recordings that carry their own reverb
    if (E && E->owner_data)
    {
        if (E->owner_data->s_type==st_Music)                    return AL_EFFECTSLOT_NULL;
        if (s_reverb.exclude_tagged && E->owner_data->no_reverb) return AL_EFFECTSLOT_NULL;
        if (E->owner_data->handle && E->source()->m_bNoReverb)  return AL_EFFECTSLOT_NULL;
    }

    if (conv_active())
        return (send<srs_count && m_conv[send].live) ? m_conv[send].slot : AL_EFFECTSLOT_NULL;
    return (send==0) ? slot : AL_EFFECTSLOT_NULL;
}

void CSoundRender_CoreA::commit()
{
    // Tell the effect slot to use the loaded effect object. Note that this
    // effectively copies the effect properties. You can modify or delete the
    // effect object afterward without affecting the effect slot.
    // Only while the EAX zones are what is heard (snd_efx on, the convolution reverb off or missing): a slot
    // with an effect runs it whether anything sends to it or not, so otherwise it is left empty.
    const bool	eax			= psSoundFlags.test(ss_EFX) && !conv_active();
    if (!eax)
    {
        if (m_eax_attached)
        {
            A_CHK(alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL));
            m_eax_attached	= false;
        }
        return;
    }
    A_CHK(alAuxiliaryEffectSlotf(slot, AL_EFFECTSLOT_GAIN, 1.f));
    A_CHK(alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_AUXILIARY_SEND_AUTO, false));
    A_CHK(alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, effect));
    m_eax_attached			= true;
}

void CSoundRender_CoreA::set_listener(const CSoundRender_Environment& env)
{
    A_CHK(alEffectf(effect, AL_EAXREVERB_DENSITY, env.Density));
    A_CHK(alEffectf(effect, AL_EAXREVERB_DIFFUSION, env.EnvironmentDiffusion));
    A_CHK(alEffectf(effect, AL_EAXREVERB_GAIN, env.Room));
    A_CHK(alEffectf(effect, AL_EAXREVERB_GAINHF, env.RoomHF));
    A_CHK(alEffectf(effect, AL_EAXREVERB_GAINLF, env.RoomLF));
    A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_TIME, env.DecayTime));
    A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_HFRATIO, env.DecayHFRatio));
    A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_LFRATIO, env.DecayLFRatio));
    A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, env.Reflections));
    A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, env.ReflectionsDelay));
    //A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_PAN, *env.ReflectionsPan));
    A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, env.Reverb));
    A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, env.ReverbDelay));
    A_CHK(alEffectf(effect, AL_EAXREVERB_ECHO_TIME, env.EchoTime));
    A_CHK(alEffectf(effect, AL_EAXREVERB_ECHO_DEPTH, env.EchoDepth));
    //A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_PAN, *env.ReverbPan));
    A_CHK(alEffectf(effect, AL_EAXREVERB_MODULATION_TIME, env.ModulationTime));
    A_CHK(alEffectf(effect, AL_EAXREVERB_MODULATION_DEPTH, env.ModulationDepth));
    A_CHK(alEffectf(effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, env.AirAbsorptionHF));
    A_CHK(alEffectf(effect, AL_EAXREVERB_HFREFERENCE, env.HFReference));
    A_CHK(alEffectf(effect, AL_EAXREVERB_LFREFERENCE, env.LFReference));
    A_CHK(alEffectf(effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, env.RoomRolloffFactor));
    A_CHK(alEffecti(effect, AL_EAXREVERB_DECAY_HFLIMIT, env.DecayHFLimit));
}

void CSoundRender_CoreA::get_listener(CSoundRender_Environment& env)
{
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_DENSITY, &env.Density));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_DIFFUSION, &env.EnvironmentDiffusion));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_GAIN, &env.Room));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_GAINHF, &env.RoomHF));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_GAINLF, &env.RoomLF));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_DECAY_TIME, &env.DecayTime));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_DECAY_HFRATIO, &env.DecayHFRatio));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_DECAY_LFRATIO, &env.DecayLFRatio));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, &env.Reflections));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, &env.ReflectionsDelay));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, &env.Reverb));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_REFLECTIONS_PAN, env.ReflectionsPan));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, &env.ReverbDelay));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_ECHO_TIME, &env.EchoTime));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_ECHO_DEPTH, &env.EchoDepth));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_LATE_REVERB_PAN, env.ReverbPan));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_MODULATION_TIME, &env.ModulationTime));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_MODULATION_DEPTH, &env.ModulationDepth));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, &env.AirAbsorptionHF));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_HFREFERENCE, &env.HFReference));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_LFREFERENCE, &env.LFReference));
    A_CHK(alGetEffectf(effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, &env.RoomRolloffFactor));
    A_CHK(alEffecti(effect, AL_EAXREVERB_DECAY_HFLIMIT, (ALint)env.DecayHFLimit));
}

// EFX copies the filter parameters into the source at assignment. One
// scratch filter serves all voices and leaves the reverb sends untouched.
void CSoundRender_CoreA::apply_occlusion_filter(ALuint source, float gain_hf)
{
	if (!m_occlusion_filter) return;
	if (gain_hf < 1.f)
	{
		A_CHK(alFilterf(m_occlusion_filter, AL_LOWPASS_GAINHF, gain_hf));
		A_CHK(alSourcei(source, AL_DIRECT_FILTER, m_occlusion_filter));
	}
	else
	{
		A_CHK(alSourcei(source, AL_DIRECT_FILTER, AL_FILTER_NULL));
	}
}

void  CSoundRender_CoreA::_restart()
{
	inherited::_restart();
}

void CSoundRender_CoreA::_initialize(int stage)
{
	if(stage==0)
	{
		pDeviceList					= xr_new<ALDeviceList>();

		if (0==pDeviceList->GetNumDevices())
		{ 
			CHECK_OR_EXIT			(0,"OpenAL: Can't create sound device.");
			xr_delete				(pDeviceList);
		}
		return;
	}
	
	pDeviceList->SelectBestDevice	();
	R_ASSERT						(snd_device_id>=0 && snd_device_id<pDeviceList->GetNumDevices());
	const ALDeviceDesc& deviceDesc	= pDeviceList->GetDeviceDesc(snd_device_id);
    // OpenAL device. nullptr means "whatever the OS calls default right now", which is exactly
    // what the first entry of the list stands for -- see ALDeviceList::Enumerate.
    pDevice						= alcOpenDevice		(deviceDesc.system_default ? nullptr : deviceDesc.name);
	if (pDevice == nullptr)
	{
		CHECK_OR_EXIT			(0,"SOUND: OpenAL: Failed to create device.");
		bPresent				= FALSE;
		return;
	}

    // Get the device specifier.
    const ALCchar*		        deviceSpecifier;
    deviceSpecifier         	= alcGetString		(pDevice, ALC_DEVICE_SPECIFIER);

    // Create context. Four aux sends a source, not OpenAL Soft's default two: the convolution reverb
    // feeds one slot per space (three) so it can cross-fade between them. And the mix rate, snd_mix_rate
    // (44.1 kHz; SoundRender_Core.cpp says why): OpenAL Soft takes a rate below the device's and converts,
    // one above it it ignores.
    const ALCint				mix_rate	= (psSoundMixRate>0) ? _max(psSoundMixRate, 8000) : 0;
    const ALCint				ctx_attr[]	= { ALC_MAX_AUXILIARY_SENDS, 4, mix_rate ? ALC_FREQUENCY : 0, mix_rate, 0 };
    pContext					= alcCreateContext	(pDevice,ctx_attr);
	if (pContext == nullptr) {
		CHECK_OR_EXIT			(0,"SOUND: OpenAL: Failed to create context.");
		bPresent				= FALSE;
		alcCloseDevice(pDevice);
		pDevice = nullptr;
		return;
	}
    
    // clear errors
	alGetError					();
	alcGetError					(pDevice);
    
    // Set active context
    AC_CHK				        (alcMakeContextCurrent(pContext));

    ALCint hrtf = ALC_FALSE;
    if (alcIsExtensionPresent(pDevice, "ALC_SOFT_HRTF"))
        alcGetIntegerv(pDevice, ALC_HRTF_SOFT, 1, &hrtf);
    m_hrtf_direct_channels = hrtf == ALC_TRUE && alIsExtensionPresent("AL_SOFT_direct_channels");
    Msg("SOUND: HRTF %s, stereo and 2D bypass %s", hrtf ? "on" : "off", m_hrtf_direct_channels ? "on" : "off");

    ALCint						freq = 0;
    alcGetIntegerv				(pDevice, ALC_FREQUENCY, 1, &freq);
    if (mix_rate)				Msg("SOUND: OpenAL mixes at %d Hz (snd_mix_rate %d)", freq, mix_rate);
    else						Msg("SOUND: OpenAL mixes at %d Hz, the device's own rate (snd_mix_rate 0)", freq);
    if (freq>48000)
        Msg						("! SOUND: mixing at %d Hz makes the convolution reverb several times heavier; snd_mix_rate 44100, or 48000 Hz for the device in Windows, fixes it", freq);

    // initialize listener
    A_CHK				        (alListener3f		(AL_POSITION,0.f,0.f,0.f));
    A_CHK				        (alListener3f		(AL_VELOCITY,0.f,0.f,0.f));
    Fvector	orient[2]	        = {{0.f,0.f,1.f},{0.f,1.f,0.f}};
    A_CHK				        (alListenerfv		(AL_ORIENTATION,&orient[0].x));
    A_CHK				        (alListenerf		(AL_GAIN,1.f));

    // Check for EFX extension

    // Define a macro to help load the function pointers.
#define LOAD_PROC(T, x)  ((x) = FUNCTION_CAST(T, alGetProcAddress(#x)))
    // Filter object functions
    LOAD_PROC(LPALGENFILTERS, alGenFilters);
    LOAD_PROC(LPALDELETEFILTERS, alDeleteFilters);
    LOAD_PROC(LPALISFILTER, alIsFilter);
    LOAD_PROC(LPALFILTERI, alFilteri);
    LOAD_PROC(LPALFILTERIV, alFilteriv);
    LOAD_PROC(LPALFILTERF, alFilterf);
    LOAD_PROC(LPALFILTERFV, alFilterfv);
    LOAD_PROC(LPALGETFILTERI, alGetFilteri);
    LOAD_PROC(LPALGETFILTERIV, alGetFilteriv);
    LOAD_PROC(LPALGETFILTERF, alGetFilterf);
    LOAD_PROC(LPALGETFILTERFV, alGetFilterfv);

    // Effect object functions
    LOAD_PROC(LPALGENEFFECTS, alGenEffects);
    LOAD_PROC(LPALDELETEEFFECTS, alDeleteEffects);
    LOAD_PROC(LPALISEFFECT, alIsEffect);
    LOAD_PROC(LPALEFFECTI, alEffecti);
    LOAD_PROC(LPALEFFECTIV, alEffectiv);
    LOAD_PROC(LPALEFFECTF, alEffectf);
    LOAD_PROC(LPALEFFECTFV, alEffectfv);
    LOAD_PROC(LPALGETEFFECTI, alGetEffecti);
    LOAD_PROC(LPALGETEFFECTIV, alGetEffectiv);
    LOAD_PROC(LPALGETEFFECTF, alGetEffectf);

    // Auxiliary effect slot object functions
    LOAD_PROC(LPALGENAUXILIARYEFFECTSLOTS, alGenAuxiliaryEffectSlots);
    LOAD_PROC(LPALDELETEAUXILIARYEFFECTSLOTS, alDeleteAuxiliaryEffectSlots);
    LOAD_PROC(LPALISAUXILIARYEFFECTSLOT, alIsAuxiliaryEffectSlot);
    LOAD_PROC(LPALAUXILIARYEFFECTSLOTI, alAuxiliaryEffectSloti);
    LOAD_PROC(LPALAUXILIARYEFFECTSLOTIV, alAuxiliaryEffectSlotiv);
    LOAD_PROC(LPALAUXILIARYEFFECTSLOTF, alAuxiliaryEffectSlotf);
    LOAD_PROC(LPALAUXILIARYEFFECTSLOTFV, alAuxiliaryEffectSlotfv);
    LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTI, alGetAuxiliaryEffectSloti);
    LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTIV, alGetAuxiliaryEffectSlotiv);
    LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTF, alGetAuxiliaryEffectSlotf);
    LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTFV, alGetAuxiliaryEffectSlotfv);
#undef LOAD_PROC

    alGenEffects(1, &effect);

    load_reverb(effect, &reverbs[0]);

    // Check if an error occured, and clean up if so.
    ALenum err = alGetError();
    if (err == AL_NO_ERROR)
    {
        m_is_supported = true;
        alGenAuxiliaryEffectSlots(1, &slot);
        if (m_hrtf_direct_channels)
        {
            // EFX sums the two direct channels. Restore the original mono
            // send level with a shared flat filter (HF gain stays at unity).
            alGenFilters(1, &m_mono_send_filter);
            alFilteri(m_mono_send_filter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
            alFilterf(m_mono_send_filter, AL_LOWPASS_GAIN, 0.5f / mono_center_gain);
            if (alGetError() != AL_NO_ERROR)
            {
                if (m_mono_send_filter) alDeleteFilters(1, &m_mono_send_filter);
                m_mono_send_filter = AL_FILTER_NULL;
                Msg("! SOUND: could not compensate 2D mono reverb sends");
            }
        }
    }
    else
    {
        Log("SOUND: OpenAL: Failed to init EFX:", alGetString(err));
        if (alIsEffect(effect))
            alDeleteEffects(1, &effect);
    }

    if (alGenFilters && alFilteri && alFilterf && alDeleteFilters)
    {
        alGetError();
        alGenFilters(1, &m_occlusion_filter);
        if (m_occlusion_filter)
            alFilteri(m_occlusion_filter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
        if (alGetError() != AL_NO_ERROR)
        {
            if (m_occlusion_filter) alDeleteFilters(1, &m_occlusion_filter);
            m_occlusion_filter = AL_FILTER_NULL;
        }
    }
    if (!m_occlusion_filter)
        Msg("! SOUND: no EFX low-pass filter, using volume-only occlusion");

    m_max_sends                 = 1;
    alcGetIntegerv              (pDevice, ALC_MAX_AUXILIARY_SENDS, 1, &m_max_sends);
    m_max_sends                 = _max(m_max_sends, 1);

    inherited::_initialize		(stage);

    // after the core's own init: it reads sound_reverb.ltx
    conv_init                   ();

	if(stage==1)//first initialize
	{
		// Pre-create targets
		CSoundRender_Target* T = nullptr;
		for (u32 tit=0; tit<u32(psSoundTargets); tit++)
		{
			T						=	xr_new<CSoundRender_TargetA>();
			if (T->_initialize())
			{
				s_targets.push_back	(T);
			}else
			{
        		Log					("! SOUND: OpenAL: Max targets - ",tit);
				T->_destroy			();
        		xr_delete			(T);
        		break;
			}
		}
	}
}

void CSoundRender_CoreA::set_master_volume(float f )
{
	if (bPresent)				{
		A_CHK				    (alListenerf	(AL_GAIN,f));
	}
}

void CSoundRender_CoreA::_clear	()
{
	inherited::_clear			();
    // remove targets
	CSoundRender_Target* T = nullptr;
	for (u32 tit=0; tit<s_targets.size(); tit++)
	{
		T						= s_targets[tit];
		T->_destroy				();
        xr_delete				(T);
	}
    s_targets.clear             ();

    // the sources are gone, so nothing holds the slots any more
    conv_destroy                ();
    if (m_occlusion_filter)
    {
        alDeleteFilters(1, &m_occlusion_filter);
        m_occlusion_filter = AL_FILTER_NULL;
    }
    if (m_mono_send_filter)
    {
        alDeleteFilters(1, &m_mono_send_filter);
        m_mono_send_filter = AL_FILTER_NULL;
    }

    // Reset the current context to NULL.
    alcMakeContextCurrent		(NULL);         

    // Release the context and the device.
	alcDestroyContext(pContext);
	pContext = nullptr;

	alcCloseDevice(pDevice);
	pDevice = nullptr;

	xr_delete					(pDeviceList);
}

void CSoundRender_CoreA::update_listener		( const Fvector& P, const Fvector& D, const Fvector& N, float dt )
{
	inherited::update_listener(P,D,N,dt);

	if (!Listener.position.similar(P)){
		Listener.position.set	(P);
		bListenerMoved			= TRUE;
	}
	Listener.orientation[0].set	(D.x,D.y,-D.z);
	Listener.orientation[1].set	(N.x,N.y,-N.z);

	A_CHK						(alListener3f	(AL_POSITION,Listener.position.x,Listener.position.y,-Listener.position.z));
	A_CHK						(alListener3f	(AL_VELOCITY,0.f,0.f,0.f));
	A_CHK						(alListenerfv	(AL_ORIENTATION,&Listener.orientation[0].x));
}
