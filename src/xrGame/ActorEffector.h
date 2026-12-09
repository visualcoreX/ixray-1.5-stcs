#pragma once

#include "CameraEffector.h"

class CObjectAnimator;
class CEffectorController;
class CActor;

class CActorCameraManager	:public CCameraManager
{
	typedef CCameraManager	inherited;

	SCamEffectorInfo		m_cam_info_hud;

protected:
	virtual void			UpdateCamEffectors		();
	virtual bool			ProcessCameraEffector	(CEffectorCam* eff);

public:
							CActorCameraManager():inherited(false){}
	virtual					~CActorCameraManager() {}

	IC void					hud_camera_Matrix		(Fmatrix& M){M.set(m_cam_info_hud.r, m_cam_info_hud.n, m_cam_info_hud.d, m_cam_info_hud.p);}
};

typedef fastdelegate::FastDelegate0<float>		GET_KOEFF_FUNC;

void AddEffector		(CActor* A, int type, const shared_str& sect_name);
void AddEffector		(CActor* A, int type, const shared_str& sect_name, float factor);
void AddEffector		(CActor* A, int type, const shared_str& sect_name, GET_KOEFF_FUNC);
void AddEffector		(CActor* A, int type, const shared_str& sect_name, CEffectorController*);
void RemoveEffector		(CActor* A, int type);

class CEffectorController
{
protected:
	CEffectorCam*				m_ce;
	CEffectorPP*				m_pe;
public:
								CEffectorController():m_ce(NULL),m_pe(NULL)	{}
	virtual						~CEffectorController();

				void			SetPP		(CEffectorPP* p)				{m_pe=p;}
				void			SetCam		(CEffectorCam* p)				{m_ce=p;}
	virtual		BOOL			Valid		()								{return m_ce||m_pe;};
	virtual	float xr_stdcall	GetFactor	()								=0;
};

class CAnimatorCamEffector :public CEffectorCam
{
	typedef				CEffectorCam			inherited;
	bool				m_bCyclic;
protected:
	virtual bool		Cyclic					() const		{return m_bCyclic;}
	CObjectAnimator*							m_objectAnimator;
	shared_str			m_anm_name;				// source .anm, so callers can tell which motion owns this effector
	// smooth take-over: blend the camera offset from a captured start offset into this anim so a
	// replacement (e.g. shot cam -> reload cam) eases in instead of snapping.
	Fmatrix				m_blend_from;			// offset to blend from (camera-local, like m_objectAnimator->XFORM())
	float				m_blend_time;			// blend-in duration (0 = no blend)
	float				m_blend_elapsed;
	float				m_speed;				// playback rate of the .anm (1 = as made)
public:
	bool				m_bAbsolutePositioning;

						CAnimatorCamEffector	();
	virtual				~CAnimatorCamEffector	();
			void		Start					(LPCSTR fn);
	const shared_str&	AnimName				() const		{return m_anm_name;}
	const Fmatrix&		OffsetXForm				() const;		// this effector's current camera-local offset
	void				SetBlendFrom			(const Fmatrix& from_offset, float blend_time);
	virtual BOOL		ProcessCam				(SCamEffectorInfo& info);
			void		SetCyclic				(bool b)				{m_bCyclic=b;}
			void		SetSpeed				(float s);			// after Start: plays the anm s times as fast
	virtual	BOOL		Valid					();
			float		GetAnimatorLength		()						{return fLifeTime;};
};

class CAnimatorCamEffectorScriptCB :public CAnimatorCamEffector 
{
	typedef 	CAnimatorCamEffector			inherited;

	shared_str			cb_name;
public:
	CAnimatorCamEffectorScriptCB	(LPCSTR _cb){cb_name =_cb;};
	virtual	BOOL		Valid					();
	virtual BOOL		AllowProcessingIfInvalid()							{return m_bAbsolutePositioning;}
	virtual	void		ProcessIfInvalid		(SCamEffectorInfo& info);
};

class CAnimatorCamLerpEffector :public CAnimatorCamEffector
{
protected:
	typedef				CAnimatorCamEffector		inherited;
	GET_KOEFF_FUNC									m_func;
public:
			void		SetFactorFunc				(GET_KOEFF_FUNC f)	{m_func=f;}
	virtual BOOL		ProcessCam					(SCamEffectorInfo& info);
};

class CAnimatorCamLerpEffectorConst :public CAnimatorCamLerpEffector
{
protected:
	float				m_factor;
public:
						CAnimatorCamLerpEffectorConst	();
	void				SetFactor						(float v)		{m_factor=v; clamp(m_factor,0.0f,1.0f);}
	float	xr_stdcall	GetFactor						()				{return m_factor;}
};

class CCameraEffectorControlled :public CAnimatorCamLerpEffector
{
	CEffectorController*		m_controller;
public:
						CCameraEffectorControlled		(CEffectorController* c);
	virtual				~CCameraEffectorControlled		();
	virtual BOOL		Valid							();
};

class SndShockEffector:public CEffectorController
{
	typedef CEffectorController inherited;
public:
	float						m_snd_length;	//ms
	float						m_cur_length;	//ms
	float						m_stored_volume;
	float						m_end_time;
	float						m_life_time;
	CActor*						m_actor;
public:
								SndShockEffector	();
	virtual						~SndShockEffector	();
	void						Start				(CActor* A, float snd_length, float power);
	void						Update				();

	virtual		BOOL			Valid				();
				BOOL			InWork				();
	virtual	float xr_stdcall	GetFactor			();
};


//////////////////////////////////////////////////////////////////////////
class CControllerPsyHitCamEffector :public CEffectorCam {
	typedef CEffectorCam inherited;
	
	float				m_time_total;
	float				m_time_current;
	Fvector				m_dangle_target;
	Fvector				m_dangle_current;
	Fvector				m_position_source;
	Fvector				m_direction;
	float				m_distance;
	// GS cuts the FLIGHT out of the vanilla tube (its Init() jumps over the setup block in
	// death_glide_start and nops five more places; the comment there blames NaNs from this effector for
	// a CLensFlare assert) and keeps only the small random angular wobble -- the "camera turns aside a
	// little" you see there. With this on, the effector leaves position, aim and FOV alone.
	bool				m_wobble_only;

public:
						CControllerPsyHitCamEffector	(ECamEffectorType type, const Fvector &src_pos, const Fvector &target_pos, float time, bool wobble_only = false);
	virtual BOOL		ProcessCam						(SCamEffectorInfo& info);
};
//////////////////////////////////////////////////////////////////////////
