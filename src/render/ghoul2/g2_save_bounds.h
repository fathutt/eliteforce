/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_G2_SAVE_BOUNDS_H
#define DF3_G2_SAVE_BOUNDS_H

#include <stddef.h>
#include <string.h>

/* Minimum serialized record sizes in a GHL2 save chunk (see ghoul2_shared.h). */
enum {
	DF3_G2_MIN_MODEL_BYTES   = 128, /* CGhoul2Info scalars + MAX_QPATH + 3 counts */
	DF3_G2_MIN_SURFACE_BYTES = 24,  /* surfaceInfo_t: 6 x 4-byte fields */
	DF3_G2_MIN_BONE_BYTES    = 512, /* boneInfo_t: matrices + vectors + scalars */
	DF3_G2_MIN_BOLT_BYTES    = 16   /* boltInfo_t: 4 x 4-byte fields */
};

/*
Returns 1 if `count` records of at least `minRecordBytes` each can possibly fit
within `remainingBytes` of the current GHL2 chunk buffer, 0 otherwise.
Rejects negative counts, negative remaining bytes, and oversized counts before
any std::vector::resize allocation happens.
*/
static inline int DF3_G2CountFits( int count, int remainingBytes, int minRecordBytes )
{
	if ( count < 0 || remainingBytes < 0 || minRecordBytes <= 0 ) {
		return 0;
	}
	if ( count == 0 ) {
		return 1;
	}
	return (long long)count <= (long long)remainingBytes / (long long)minRecordBytes;
}

/* Returns 1 if a fixed-size C string buffer from a save contains a NUL byte. */
static inline int DF3_G2StringHasNul( const char *buf, size_t cap )
{
	if ( !buf || cap == 0 ) {
		return 0;
	}
	return memchr( buf, '\0', cap ) != NULL;
}

/*
Returns 1 if a restored bone index is -1 (unused) or within [0, numBones).
When numBones < 0 (model skeleton not loaded), any index >= -1 is accepted.
*/
static inline int DF3_G2BoneIndexValid( int boneNumber, int numBones )
{
	if ( boneNumber == -1 ) {
		return 1;
	}
	if ( boneNumber < 0 ) {
		return 0;
	}
	return ( numBones < 0 ) || ( boneNumber < numBones );
}

/*
Returns 1 if a restored bolt surface index is -1 (unused), a non-negative
generated surface id, or within [0, numSurfaces) for an original surface.
When numSurfaces < 0 (model mesh not loaded), any index >= -1 is accepted.
*/
static inline int DF3_G2BoltSurfaceValid(
	int surfaceNumber, int surfaceType, int numSurfaces, int generatedFlag )
{
	if ( surfaceNumber == -1 ) {
		return 1;
	}
	if ( surfaceNumber < 0 ) {
		return 0;
	}
	if ( ( surfaceType & generatedFlag ) != 0 ) {
		return 1;
	}
	return ( numSurfaces < 0 ) || ( surfaceNumber < numSurfaces );
}

#endif /* DF3_G2_SAVE_BOUNDS_H */
