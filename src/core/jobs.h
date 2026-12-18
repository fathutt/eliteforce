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

/*
SHARED WORKER POOL (`df3Jobs`).

Used for parallel asset/texture decoding (`tr_image_load.cpp`), batched VFS reads
(`FS_ReadBytesBatch`), and offline/background work without blocking the main frame.

A MUTEX AND A CONDITION VARIABLE, NOT A WORK-STEALING DEQUE, by design:
a lock that is obviously right beats a complex lock-free deque until a profile
proves queue contention. The queue implementation can change behind this header
without callers noticing.

NO ALLOCATION IN THE HOT PATH. The groups live in a fixed ring; a dispatch that
does not fit runs on the calling thread instead of growing anything, and says so
in a counter. A limit that is handled rather than silent.

THE WAITER HELPS. Wait() runs groups while it waits, so a job that dispatches
and waits cannot deadlock the pool against itself, and the calling thread is not
idle while the workers are busy. Covered by tests/jobs_test.cpp.
*/

#include <stdint.h>

#ifdef __cplusplus

#include <atomic>

namespace df3Jobs {

// One index of the dispatched range. Not a std::function: a pointer and a void
// star allocate nothing and copy nothing.
using JobFn = void (*)(void *, unsigned int) noexcept;

// How many groups are still to run. The caller owns it - usually on the stack of
// whatever dispatched - so the pool allocates nothing per dispatch either.
struct Counter {
	std::atomic<unsigned>	pending;

	Counter() : pending( 0 ) {}
};

// workers < 0 asks for one per hardware thread less the caller's own. 0 is a
// legitimate answer and means everything runs on the thread that dispatches:
// the pool still works, and that is what makes it testable without threads.
void	Init( int workers );
void	Shutdown( void );

int		WorkerCount( void );

// fn is called once for every index in [0, count), in groups of groupSize.
// groupSize 0 means one group for everything.
void	Dispatch( JobFn fn, void *user, unsigned count, unsigned groupSize,
			Counter *counter );

// Returns when the counter reaches nought, running groups while it waits.
void	Wait( Counter *counter );

bool	IsBusy( const Counter *counter );

// How many dispatches found the ring full and ran on the calling thread. Not an
// error - the work still happened - but a number that says the ring is too
// small for what it is being asked to do, and a number nobody reads is how a
// limit stays silent.
unsigned	InlineDispatches( void );

}	// namespace df3Jobs

#endif	// __cplusplus
