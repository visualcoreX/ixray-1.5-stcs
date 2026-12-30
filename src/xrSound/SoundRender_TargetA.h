#ifndef SoundRender_TargetAH
#define SoundRender_TargetAH
#pragma once

#include "soundrender_Target.h"
#include "soundrender_CoreA.h"

class CSoundRender_TargetA: public CSoundRender_Target
{
	typedef CSoundRender_Target	inherited;

// OpenAL
    ALuint						pSource;
	ALuint						pBuffers[sdef_target_count];
    float						cache_gain;
    float						cache_pitch;
	float cache_gain_hf{1.f};
	// the aux slot each send of this source currently goes to; ALuint(-1) = "not applied yet", which
	// is neither a real slot nor AL_EFFECTSLOT_NULL, so the first fill always writes it
	enum { max_sends = 4 };
	ALuint						cache_send[max_sends];

    ALuint						buf_block;
	bool expand_mono{false};
	ALuint cache_send_filter{AL_FILTER_NULL};
private:
	void queue_blocks();
	bool needs_mono_expansion() const;
	void						fill_block				(ALuint BufferID);
public:
								CSoundRender_TargetA	();
	virtual 					~CSoundRender_TargetA	();

	virtual BOOL				_initialize				();
	virtual void				_destroy				();
	virtual void				_restart				();

	virtual void				start					(CSoundRender_Emitter* E);
	virtual void				render					();
	virtual void				rewind					();
	virtual void				stop					();
	virtual void				update					();
	virtual void				fill_parameters			();
			void				source_changed			();
	// Point the sends that go to <slot_> at nothing, now: a slot cannot be deleted while a source still sends
	// to it. The next fill_parameters sends them wherever they belong again.
			void				clear_sends				(ALuint slot_);
};
#endif