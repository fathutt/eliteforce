//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/q_mathsys.c                                   $
// $Revision:: 6                                                              $
//   $Author:: Steven                                                         $
//     $Date:: 10/10/02 1:13p                                                 $
//
// Copyright (C) 2001 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:

#include "q_shared.h"
#include "float.h"

// MatrixMultiply, AnglesToAxis, and PerpendicularVector live in src/core/q_math.cpp.
// AngleVectorsLeft stays here because Ritual EF2 expects +left (core AngleVectors uses +right).

void AxisToAngles( vec3_t axis[3], vec3_t angles ) {
	MatrixToEulerAngles( axis, angles );
}

void AngleVectorsLeft( const vec3_t angles, vec3_t forward, vec3_t left, vec3_t up ) {
	float		angle;
	static float		sr, sp, sy, cr, cp, cy;

	angle = angles[YAW] * ( M_PI * 2.0f / 360.0f );
	sy = sin(angle);
	cy = cos(angle);
	angle = angles[PITCH] * ( M_PI * 2.0f / 360.0f );
	sp = sin(angle);
	cp = cos(angle);

	if (forward)
	{
		forward[0] = cp*cy;
		forward[1] = cp*sy;
		forward[2] = -sp;
	}

   if ( left || up )
   {
   	angle = angles[ROLL] * ( M_PI * 2.0f / 360.0f );
   	sr = sin(angle);
   	cr = cos(angle);

	   if (left)
	   {
		   left[0] = ( ( sr * sp * cy ) + ( cr * -sy ) );
		   left[1] = ( ( sr * sp * sy ) + ( cr * cy ) );
		   left[2] = sr * cp;
	   }
	   if (up)
	   {
		   up[0] = ( ( cr * sp * cy ) + ( -sr * -sy ) );
		   up[1] = ( ( cr * sp * sy ) + ( -sr * cy ) );
		   up[2] = cr * cp;
	   }
   }
}

