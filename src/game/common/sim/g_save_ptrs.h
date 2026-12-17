/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_G_SAVE_PTRS_H
#define DF3_G_SAVE_PTRS_H

#include <stdint.h>
#include <string.h>

/*
Encodes a pointer field in place as a 64-bit-safe boolean (0 or 1 stored as
intptr_t) for F_BOOLPTR save fields. Testing only the low 32 bits silently
misclassifies valid 64-bit heap pointers whose low 32 bits are 0 (e.g.
0x555500000000), desynchronizing subsequent chunk writes.
*/
static inline void DF3_SaveBoolPtrEncode( void *pv )
{
	void *ptr = nullptr;
	intptr_t flag;
	memcpy( &ptr, pv, sizeof( ptr ) );
	flag = ( ptr != nullptr ) ? (intptr_t)1 : (intptr_t)0;
	memcpy( pv, &flag, sizeof( flag ) );
}

/*
Returns 1 if a saved table index is -1 (NULL) or in [0, count), 0 otherwise.
Used for restored entity, group, item, and vehicleInfo pointers from saves.
*/
static inline int DF3_SavePtrIndexValid( intptr_t idx, intptr_t count )
{
	if ( idx == -1 ) {
		return 1;
	}
	return idx >= 0 && count > 0 && idx < count;
}

/*
Returns 1 if a saved gclient_t index is -1 (NULL), optionally -2 (private NPC
client sentinel when allowNpcSentinel != 0), or in [0, maxClients).
*/
static inline int DF3_SaveClientIndexValid( intptr_t idx, int maxClients, int allowNpcSentinel )
{
	if ( idx == -1 ) {
		return 1;
	}
	if ( allowNpcSentinel && idx == -2 ) {
		return 1;
	}
	return idx >= 0 && maxClients > 0 && idx < (intptr_t)maxClients;
}

#endif /* DF3_G_SAVE_PTRS_H */
