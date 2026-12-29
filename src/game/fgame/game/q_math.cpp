//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/q_math.c                                      $
// $Revision:: 15                                                             $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 9:11a                                                 $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// stateless support routines that are included in each code dll
#include <qcommon/platform.h>
#include "q_shared.h"
#include <math.h>
#include "float.h"

#define X 0
#define Y 1
#define Z 2
#define W 3

// Core math/color globals & helpers unified in src/core/q_math.cpp and src/core/q_color.cpp (GAME-02).

#define SCALAR_EPSILON (0.000001f)
#define SCALAR_IDENTITY (0.0f)

//===========================================================================
//
// Global functions base on type float
//
//===========================================================================
float fEpsilon(void)
{
	return SCALAR_EPSILON;
}

float fIdentity(void)
{
	return SCALAR_IDENTITY;
}

float fDistance (const float value1, const float value2 )
{
	return fabs ( value1 - value2);
}

qboolean fCloseEnough(const float value1, const float value2, const float epsilon )
{
	return fDistance( value1, value2) < epsilon;
}

qboolean fSmallEnough(const float value, const float epsilon )
{
	return fDistance( fIdentity(), value ) < epsilon;
} 

//===========================================================================
//
// Global functions base on type int
//
//===========================================================================
int iClamp( const int value, const int min, const int max )
{
	assert( min <= max );
	if ( value < min )
	{
		return min;
	}
	if ( value > max )
	{
		return max;
	}
	return value;
}


float vectoyaw( const vec3_t vec ) {
	float	yaw;

	if ( ( vec[YAW] == 0.0f ) && ( vec[PITCH] == 0.0f ) ) {
		yaw = 0.0f;
	} else {
		if (vec[PITCH]) {
			yaw = ( atan2( vec[YAW], vec[PITCH]) * 180.0f / M_PI );
		} else if (vec[YAW] > 0.0f) {
			yaw = 90.0f;
		} else {
			yaw = 270.0f;
		}
		if (yaw < 0.0f) {
			yaw += 360.0f;
		}
	}

	return yaw;
}


//============================================================================

/*
===============
LerpAngleFromCurrent

===============
*/
float LerpAngleFromCurrent (float from, float to, float current, float frac) {
	float	a;

	if ( to - current > 180.0f ) {
		to -= 360.0f;
	}
	if ( to - current < -180.0f ) {
		to += 360.0f;
	}
	a = from + ( frac * (to - from) );

	return a;
}


/*
=================
AngleNormalizeArbitrary

returns angle normalized to the range [minimumAngle < angle <= minimumAngle + 360]
=================
*/
float AngleNormalizeArbitrary ( const float angle, const float minimumAngle ) {
	float maximumAngle			= minimumAngle + 360.0f;
	float normalizedAngle	   = angle;


	while( normalizedAngle > maximumAngle )
		normalizedAngle -= 360.0f;

	while( normalizedAngle < minimumAngle )
		normalizedAngle += 360.0f;

	return( normalizedAngle );
}

//============================================================



#define BOUNDS_CLEAR_VALUE 100000


qboolean BoundsClear( const vec3_t mins, const vec3_t maxs )
   {
   if (
         ( mins[ 0 ] == BOUNDS_CLEAR_VALUE ) &&
         ( mins[ 1 ] == BOUNDS_CLEAR_VALUE ) &&
         ( mins[ 2 ] == BOUNDS_CLEAR_VALUE ) &&
         ( maxs[ 0 ] == -BOUNDS_CLEAR_VALUE ) &&
         ( maxs[ 1 ] == -BOUNDS_CLEAR_VALUE ) &&
         ( maxs[ 2 ] == -BOUNDS_CLEAR_VALUE )
      )
      {
      return qtrue;
      }
   else
      {
      return qfalse;
      }
   }


/*
================
R_ConcatRotations
================
*/
void R_ConcatRotations ( const float in1[3][3], const float in2[3][3], float out[3][3] )
{
	out[0][0] = ( in1[0][0] * in2[0][0] ) + ( in1[0][1] * in2[1][0] ) +
				( in1[0][2] * in2[2][0] );
	out[0][1] = ( in1[0][0] * in2[0][1] ) + ( in1[0][1] * in2[1][1] ) +
				( in1[0][2] * in2[2][1] );
	out[0][2] = ( in1[0][0] * in2[0][2] ) + ( in1[0][1] * in2[1][2] ) +
				( in1[0][2] * in2[2][2] );
	out[1][0] = ( in1[1][0] * in2[0][0] ) + ( in1[1][1] * in2[1][0] ) +
				( in1[1][2] * in2[2][0] );
	out[1][1] = ( in1[1][0] * in2[0][1] ) + ( in1[1][1] * in2[1][1] ) +
				( in1[1][2] * in2[2][1] );
	out[1][2] = ( in1[1][0] * in2[0][2] ) + ( in1[1][1] * in2[1][2] ) +
				( in1[1][2] * in2[2][2] );
	out[2][0] = ( in1[2][0] * in2[0][0] ) + ( in1[2][1] * in2[1][0] ) +
				( in1[2][2] * in2[2][0] );
	out[2][1] = ( in1[2][0] * in2[0][1] ) + ( in1[2][1] * in2[1][1] ) +
				( in1[2][2] * in2[2][1] );
	out[2][2] = ( in1[2][0] * in2[0][2] ) + ( in1[2][1] * in2[1][2] ) +
				( in1[2][2] * in2[2][2] );
}


//============================================================================


float	anglemod(float a)
{
	a = (360.0f / 65536.0f ) * (float)( (int)(a*(65536.0f/360.0f)) & 65535 );
	return a;
}

float angledist( float ang )
	{
	float a;

	a = anglemod( ang );
	if ( a > 180.0f )
		{
		a -= 360.0f;
		}

	return a;
	}

/*
=================
CalculateRotatedBounds2
=================
*/
void CalculateRotatedBounds2( float trans[3][3], vec3_t mins, vec3_t maxs )
   {
   int i;
   vec3_t rotmins, rotmaxs;

   ClearBounds( rotmins, rotmaxs );
	for ( i = 0; i < 8; i++ )
   	{
		vec3_t   tmp, rottemp;

		if ( i & 1 )
			tmp[0] = mins[0];
		else
			tmp[0] = maxs[0];

		if ( i & 2 )
			tmp[1] = mins[1];
		else
			tmp[1] = maxs[1];

		if ( i & 4 )
			tmp[2] = mins[2];
		else
			tmp[2] = maxs[2];

      MatrixTransformVector( tmp, trans, rottemp );
      AddPointToBounds( rottemp, rotmins, rotmaxs );
		}
   VectorCopy( rotmins, mins );
   VectorCopy( rotmaxs, maxs );
   }

//====================================================================


void MatrixTransformVector
	(
	const vec3_t in,
	const float mat[ 3 ][ 3 ],
	vec3_t out
	)

	{
	out[ 0 ] = ( in[ 0 ] * mat[ 0 ][ 0 ] ) + ( in[ 1 ] * mat[ 1 ][ 0 ] ) + ( in[ 2 ] * mat[ 2 ][ 0 ] );
	out[ 1 ] = ( in[ 0 ] * mat[ 0 ][ 1 ] ) + ( in[ 1 ] * mat[ 1 ][ 1 ] ) + ( in[ 2 ] * mat[ 2 ][ 1 ] );
	out[ 2 ] = ( in[ 0 ] * mat[ 0 ][ 2 ] ) + ( in[ 1 ] * mat[ 1 ][ 2 ] ) + ( in[ 2 ] * mat[ 2 ][ 2 ] );
	}

void MatrixToEulerAngles
	(
	const float mat[ 3 ][ 3 ],
	vec3_t ang
	)

	{
	double theta;
	double cp;
	double sp;

	sp = mat[ 0 ][ 2 ];

	// cap off our sin value so that we don't get any NANs
	if ( sp > 1.0 )
		{
		sp = 1.0;
		}
	if ( sp < -1.0 )
		{
		sp = -1.0;
		}

	theta = -asin( sp );
	cp = cos( theta );

	if ( cp > ( 8192.0 * FLT_EPSILON ) )
		{
		ang[ 0 ] = (float)( theta * 180.0 / M_PI );
		ang[ 1 ] = (float)( atan2( mat[ 0 ][ 1 ], mat[ 0 ][ 0 ] ) * 180.0 / M_PI );
		ang[ 2 ] = (float)( atan2( mat[ 1 ][ 2 ], mat[ 2 ][ 2 ] ) * 180.0 / M_PI );
		}
	else
		{
		ang[ 0 ] = (float)( theta * 180.0 / M_PI );
		ang[ 1 ] = (float)( -atan2( mat[ 1 ][ 0 ], mat[ 1 ][ 1 ] ) * 180.0 / M_PI );
		ang[ 2 ] = 0.0f;
		}
	}

void TransposeMatrix
	(
	const float in[ 3 ][ 3 ],
	float out[ 3 ][ 3 ]
	)

	{
	out[ 0 ][ 0 ] = in[ 0 ][ 0 ];
	out[ 0 ][ 1 ] = in[ 1 ][ 0 ];
	out[ 0 ][ 2 ] = in[ 2 ][ 0 ];
	out[ 1 ][ 0 ] = in[ 0 ][ 1 ];
	out[ 1 ][ 1 ] = in[ 1 ][ 1 ];
	out[ 1 ][ 2 ] = in[ 2 ][ 1 ];
	out[ 2 ][ 0 ] = in[ 0 ][ 2 ];
	out[ 2 ][ 1 ] = in[ 1 ][ 2 ];
	out[ 2 ][ 2 ] = in[ 2 ][ 2 ];
	}

void MatToQuat
	(
	const float srcMatrix[ 3 ][ 3 ],
	float destQuat[ 4 ]
	)

	{
	double  	trace, s;
	int     	i, j, k;
	static constexpr int next[3] = {Y, Z, X};

	trace = srcMatrix[X][X] + srcMatrix[Y][Y]+ srcMatrix[Z][Z];

	if (trace > 0.0)
		{
		s = sqrt(trace + 1.0);
		destQuat[W] = (float)( s * 0.5 );
		s = 0.5 / s;

		destQuat[X] = (float)( (srcMatrix[Z][Y] - srcMatrix[Y][Z]) * s );
		destQuat[Y] = (float)( (srcMatrix[X][Z] - srcMatrix[Z][X]) * s );
		destQuat[Z] = (float)( (srcMatrix[Y][X] - srcMatrix[X][Y]) * s );
		}
	else
		{
		i = X;
		if (srcMatrix[Y][Y] > srcMatrix[X][X])
			i = Y;
		if (srcMatrix[Z][Z] > srcMatrix[i][i])
			i = Z;
		j = next[i];
		k = next[j];

		s = sqrt( (srcMatrix[i][i] - (srcMatrix[j][j]+srcMatrix[k][k])) + 1.0 );
		destQuat[i] = (float)( s * 0.5 );

		s = 0.5 / s;

		destQuat[W] = (srcMatrix[k][j] - srcMatrix[j][k]) * s;
		destQuat[j] = (srcMatrix[j][i] + srcMatrix[i][j]) * s;
		destQuat[k] = (srcMatrix[k][i] + srcMatrix[i][k]) * s;
		}
	}

void QuatToMat
	(
	const float q[ 4 ],
	float m[ 3 ][ 3 ]
	)

	{
	float wx, wy, wz;
	float xx, yy, yz;
	float xy, xz, zz;
	float x2, y2, z2;

	x2 = q[ X ] + q[ X ];
	y2 = q[ Y ] + q[ Y ];
	z2 = q[ Z ] + q[ Z ];

	xx = q[ X ] * x2;
	xy = q[ X ] * y2;
	xz = q[ X ] * z2;

	yy = q[ Y ] * y2;
	yz = q[ Y ] * z2;
	zz = q[ Z ] * z2;

	wx = q[ W ] * x2;
	wy = q[ W ] * y2;
	wz = q[ W ] * z2;

	m[ 0 ][ 0 ] = 1.0f - ( yy + zz );
	m[ 0 ][ 1 ] = xy - wz;
	m[ 0 ][ 2 ] = xz + wy;

	m[ 1 ][ 0 ] = xy + wz;
	m[ 1 ][ 1 ] = 1.0f - ( xx + zz );
	m[ 1 ][ 2 ] = yz - wx;

	m[ 2 ][ 0 ] = xz - wy;
	m[ 2 ][ 1 ] = yz + wx;
	m[ 2 ][ 2 ] = 1.0f - ( xx + yy );
	}

void EulerToQuat
	(
	float ang[ 3 ],
	float q[ 4 ]
	)

	{
	float mat[ 3 ][ 3 ];
   int *i;

   i = ( int * )ang;
   if ( !i[ 0 ] && !i[ 1 ] && !i[ 2 ] )
      {
      q[ 0 ] = 0;
      q[ 1 ] = 0;
      q[ 2 ] = 0;
      q[ 3 ] = 1.0f;
      }
   else
      {
	   AnglesToAxis( ang, mat );
   	MatToQuat( mat, q );
      }
	}

// Folded from q_mathsys.c (GAME-05); AngleVectorsLeft uses +left per Ritual EF2.
void AxisToAngles( vec3_t axis[3], vec3_t angles ) {
	MatrixToEulerAngles( axis, angles );
}

void AngleVectorsLeft( const vec3_t angles, vec3_t forward, vec3_t left, vec3_t up ) {
	float		angle;

	angle = angles[YAW] * ( M_PI * 2.0f / 360.0f );
	const float sy = sin(angle);
	const float cy = cos(angle);
	angle = angles[PITCH] * ( M_PI * 2.0f / 360.0f );
	const float sp = sin(angle);
	const float cp = cos(angle);

	if (forward)
	{
		forward[0] = cp*cy;
		forward[1] = cp*sy;
		forward[2] = -sp;
	}

   if ( left || up )
   {
   	angle = angles[ROLL] * ( M_PI * 2.0f / 360.0f );
   	const float sr = sin(angle);
   	const float cr = cos(angle);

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


