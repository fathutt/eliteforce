/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/
#pragma once

#include <cstdint>

// Two-pass emergency timer pool reclaim:
// Pass 1: reclaim all timers attached to unused entity slots (safe for TIMER_Done2).
// Pass 2 (only if pass 1 freed nothing): reclaim expired timers (time < now) on active entities.
template <typename TimerNode, typename EntityInUseFn>
inline int G_TimerReclaimPool(
	TimerNode **lists,
	int numEntities,
	TimerNode *&freeList,
	int64_t now,
	EntityInUseFn &&isEntityInUse )
{
	int reclaimed = 0;

	// Pass 1: dead / unused entity slots.
	for ( int i = 0; i < numEntities; ++i ) {
		if ( !lists[i] || isEntityInUse( i ) ) {
			continue;
		}
		TimerNode *cur = lists[i];
		lists[i] = nullptr;
		while ( cur ) {
			TimerNode *next = cur->next;
			cur->next = freeList;
			freeList = cur;
			++reclaimed;
			cur = next;
		}
	}

	if ( reclaimed > 0 ) {
		return reclaimed;
	}

	// Pass 2: expired timers on live entities.
	for ( int i = 0; i < numEntities; ++i ) {
		TimerNode **pp = &lists[i];
		while ( *pp ) {
			TimerNode *cur = *pp;
			if ( cur->time < now ) {
				*pp = cur->next;
				cur->next = freeList;
				freeList = cur;
				++reclaimed;
			} else {
				pp = &cur->next;
			}
		}
	}

	return reclaimed;
}
