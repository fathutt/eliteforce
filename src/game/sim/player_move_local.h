// GAME-11: Shared internal declarations for bg_pmove.cpp and bg_pmove_slopes.cpp
#ifndef __BG_PMOVE_LOCAL_H__
#define __BG_PMOVE_LOCAL_H__

#include "sim_legacy_types.h"
#include "sim_public.h"
#include "sim_shared.h"

// pmove, just to make sure we don't have
// any differences when running on client or server
typedef struct {
	vec3_t		forward, left, up;
	vec3_t		flat_forward, flat_left, flat_up;
   //float       forward_speed, side_speed;
	float		frametime;

	int			msec;

	qboolean	walking;
	qboolean	groundPlane;
	trace_t		groundTrace;

	float		impactSpeed;

	vec3_t		previous_origin;
	vec3_t		previous_velocity;
	int			previous_waterlevel;
} pml_t;

extern pmove_t *pm;
extern pml_t pml;
extern qboolean slopeSlideFlag;
extern const float pm_swimScale;
extern const float pm_slipperyfriction;
extern const float pm_leaninspeed;
extern const float pm_leanoutspeed;
extern const float pm_leanmaxdelta;
extern int c_pmove;

void PM_AddTouchEnt( int entityNum );
void PM_ClipVelocity( const vec3_t in, const vec3_t normal, vec3_t out, float overbounce );
qboolean PM_SlideMove( qboolean gravity );
float PM_TryStepSlideMove( qboolean gravity, float stepSize );
void PM_StepSlideMove( qboolean gravity );
void PM_Friction( void );
void PM_Accelerate( const vec3_t wishdir, float wishspeed, float accel );
float PM_CmdScale( const usercmd_t *cmd );
void PM_CrashLand( void );
qboolean PM_ShouldCrashLand( void );

#endif /* __BG_PMOVE_LOCAL_H__ */
