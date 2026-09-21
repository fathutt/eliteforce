/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// tr_noise.c

#include "../../server/exe_headers.h"

#include "tr_common.h"

#define NOISE_SIZE 256
#define NOISE_MASK ( NOISE_SIZE - 1 )

#define VAL( a ) s_noise_perm[ ( a ) & ( NOISE_MASK )]
#define INDEX( x, y, z, t ) VAL( x + VAL( y + VAL( z + VAL( t ) ) ) )

static float s_noise_table[NOISE_SIZE];
static int s_noise_perm[NOISE_SIZE];

#define LERP( a, b, w ) ( a * ( 1.0f - w ) + b * w )

static float GetNoiseValue( int x, int y, int z, int t )
{
	int index = INDEX( ( int ) x, ( int ) y, ( int ) z, ( int ) t );

	return s_noise_table[index];
}

float GetNoiseTime( int t )
{
	int index = VAL( t );

	return (1+s_noise_table[index]);
}

// THIS TABLE IS A CONSTANT, AND THE GENERATOR THAT FILLS IT IS ITS OWN.
//
// Two hundred and fifty-six numbers, drawn once at startup, read for the rest of
// the process by every shader that deforms or waves. Nothing about it wants to
// vary, which is why the seed was a literal 1001 to begin with.
//
// It used to be drawn from the C library's rand(), and that made it a constant
// PER PLATFORM rather than a constant: glibc's generator and the Microsoft one
// answer 1001 differently, so the Linux build and the Windows build have never
// had the same noise. Q_random has an explicit seed and one implementation, so
// now they do.
//
// AND THE LINE THAT IS GONE. This function used to end with
//
//     srand( com_frameTime );
//
// which reads nothing and returns nothing - it exists only to leave the C
// library's generator somewhere unpredictable on the way out. That generator is
// PROCESS-WIDE, and the game module draws its rand() from it: which way a Seeker
// dodges, which spawn point a client gets, which footstep sound plays. So
// initialising the renderer's noise moved the AI's dice, and did it with the
// clock, which is the one thing nothing in a save file can put back. See DET-01.
void R_NoiseInit( void )
{
	int i;
	int seed = 1001;

	for ( i = 0; i < NOISE_SIZE; i++ )
	{
		s_noise_table[i] = Q_random( &seed ) * 2.0f - 1.0f;
		s_noise_perm[i] = ( unsigned char ) ( Q_random( &seed ) * 255.0f );
	}
}

float R_NoiseGet4f( float x, float y, float z, float t )
{
	int i;
	int ix, iy, iz, it;
	float fx, fy, fz, ft;
	float front[4];
	float back[4];
	float fvalue, bvalue, value[2], finalvalue;

	ix = ( int ) floor( x );
	fx = x - ix;
	iy = ( int ) floor( y );
	fy = y - iy;
	iz = ( int ) floor( z );
	fz = z - iz;
	it = ( int ) floor( t );
	ft = t - it;

	for ( i = 0; i < 2; i++ )
	{
		front[0] = GetNoiseValue( ix, iy, iz, it + i );
		front[1] = GetNoiseValue( ix+1, iy, iz, it + i );
		front[2] = GetNoiseValue( ix, iy+1, iz, it + i );
		front[3] = GetNoiseValue( ix+1, iy+1, iz, it + i );

		back[0] = GetNoiseValue( ix, iy, iz + 1, it + i );
		back[1] = GetNoiseValue( ix+1, iy, iz + 1, it + i );
		back[2] = GetNoiseValue( ix, iy+1, iz + 1, it + i );
		back[3] = GetNoiseValue( ix+1, iy+1, iz + 1, it + i );

		fvalue = LERP( LERP( front[0], front[1], fx ), LERP( front[2], front[3], fx ), fy );
		bvalue = LERP( LERP( back[0], back[1], fx ), LERP( back[2], back[3], fx ), fy );

		value[i] = LERP( fvalue, bvalue, fz );
	}

	finalvalue = LERP( value[0], value[1], ft );

	return finalvalue;
}
