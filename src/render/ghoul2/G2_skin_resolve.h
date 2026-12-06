/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef G2_SKIN_RESOLVE_H
#define G2_SKIN_RESOLVE_H

/*
UI-58: Separate the two numbering spaces for Ghoul2 skins.

  - CGhoul2Info::mCustomSkin stores the gamecode CS_CHARSKINS configstring
    index (1..MAX_CHARSKINS-1), 0 for none, or -1 to explicitly disable
    custom skinning. It is game state and survives save/load and vid_restart.
  - CGhoul2Info::mSkin stores the renderer tr.skins[] handle (1..tr.numSkins-1)
    for the current renderer lifetime, populated from cgs.skins[mCustomSkin]
    by G2API_SetGhoul2ModelIndexes (or directly from renderSkin by menu/UI
    callers via G2API_SetSkin(info, 0, handle)).

The renderer must never treat mCustomSkin as a tr.skins[] handle.
*/

static inline int DF3_ResolveGhoul2SkinIndex( int mCustomSkin, int currentSkin,
	const int *skinList, int maxSkins )
{
	if ( mCustomSkin <= 0 || mCustomSkin >= maxSkins ) {
		return 0;
	}
	if ( skinList && skinList[mCustomSkin] > 0 ) {
		return skinList[mCustomSkin];
	}
	/* Keep an in-flight renderSkin set on the same tick until the snapshot
	   configstring update populates skinList[mCustomSkin]. */
	return currentSkin;
}

static inline int DF3_SelectGhoul2RenderSkin( int mCustomSkin, int mSkin,
	int entCustomSkin, int numSkins )
{
	/* -1 explicitly turns off custom skinning (e.g. default saber hilt). */
	if ( mCustomSkin < 0 ) {
		return 0;
	}
	if ( mSkin > 0 && mSkin < numSkins ) {
		return mSkin;
	}
	if ( entCustomSkin > 0 && entCustomSkin < numSkins ) {
		return entCustomSkin;
	}
	return 0;
}

#endif
