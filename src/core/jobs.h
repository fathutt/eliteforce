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
THE FIRST THREAD THIS ENGINE HAS EVER HAD, and the point of starting with the
pool rather than with a user is that a pool can be proved and a user cannot.

WHO IT IS FOR, from the roadmap and all three are measured or blocked rather
than guessed at:

  the Ghoul2 bone stage    stays on the processor even with GPU skinning, and
                           G2_TransformGhoulBones is independent per entity. Its
                           blocker was the ragdoll's file statics and that is
                           now five lines rather than seventeen globals.
  map load                 entirely blocking today: reading the BSP, mip chains
                           built on the CPU, tangents through MikkTSpace, the
                           IBL bake.
  command buffer recording several passes that do not depend on each other.

NOTHING IS WIRED TO IT IN THIS COMMIT. The frame numbers say skin costs 0.078 ms
on six characters, which is not a case for threads; the case has to come from a
crowd, and the crowd needs a machine this bench does not have. So the pool is
built, proved, and left switched off until a measurement asks for it.

A MUTEX AND A CONDITION VARIABLE, NOT A WORK-STEALING DEQUE, and that is a
decision rather than a shortcut. The roadmap says work-stealing; nothing here
has a measurement saying the contention matters, and a Chase-Lev deque whose
memory ordering nobody has tested is worse than a lock that is obviously right.
When a profile says the queue is hot, the queue can change behind this interface
without a caller noticing - which is the other reason the interface comes first.

NO ALLOCATION IN THE HOT PATH. The groups live in a fixed ring; a dispatch that
does not fit runs on the calling thread instead of growing anything, and says so
in a counter. A limit that is handled rather than silent - see the standard.

THE WAITER HELPS. Wait() runs groups while it waits, so a job that dispatches
and waits cannot deadlock the pool against itself, and the calling thread is not
idle while the workers are busy. That is the property with the most ways to be
subtly wrong and it is what tests/jobs_test.cpp spends most of its checks on.
*/

#include <stdint.h>

#ifdef __cplusplus

#include <atomic>

namespace df3Jobs {

// One index of the dispatched range. Not a std::function: a pointer and a void
// star allocate nothing and copy nothing.
typedef void (*JobFn)( void *user, unsigned index ) noexcept;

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
