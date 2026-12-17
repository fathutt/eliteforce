/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "jobs.h"

#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace df3Jobs {

// A power of two, so the ring's wrap is a mask rather than a modulo. 1024 groups
// is a dispatch of a thousand entities at one entity each, which is more than
// anything here has.
static const unsigned	RING = 1024;
static const unsigned	RING_MASK = RING - 1;

struct Group {
	JobFn		fn;
	void		*user;
	unsigned	first;		// the first index of this group
	unsigned	count;		// how many indices
	Counter		*counter;
};

namespace {

struct Pool {
	std::mutex					lock;
	std::condition_variable		work;		// a group arrived
	std::vector<std::thread>	workers;

	// THE RING ON THE HEAP AND AT EXACTLY ITS SIZE, so that a mask gone wrong is
	// something a sanitiser can see. As a member array it lived inside the Pool
	// object, and asan does not detect overflow WITHIN an object: dropping the
	// mask wrote over head, tail and the stop flag, and every check still
	// passed. An exact heap allocation is what makes asan the judge.
	std::vector<Group>			ring;
	unsigned					head = 0;	// next to run
	unsigned					tail = 0;	// next free
	bool						stopping = false;

	std::atomic<unsigned>		inlineDispatches{ 0 };

	Pool() : ring( RING ) {}
};

Pool	*pool = nullptr;

// The caller must hold the lock. Returns false when there is nothing to take.
bool TakeGroup( Group *out )
{
	if ( pool->head == pool->tail ) {
		return false;
	}
	*out = pool->ring[pool->head & RING_MASK];
	pool->head++;
	return true;
}

/*
RUN THE GROUP AND THEN DROP THE COUNTER, in that order and never the other way.

The counter reaching nought is what releases a Wait, so decrementing before the
work is done would let the waiter read a result the job had not written yet.
Release ordering on the decrement pairs with the acquire in Wait: without it the
waiter is allowed to see the counter at nought and the job's writes not yet.
*/
void RunGroup( const Group &g ) noexcept
{
	unsigned i;

	for ( i = 0; i < g.count; i++ ) {
		g.fn( g.user, g.first + i );
	}
	if ( g.counter != nullptr ) {
		g.counter->pending.fetch_sub( 1, std::memory_order_release );
	}
}

void WorkerMain( void )
{
	for ( ;; ) {
		Group	g;

		{
			std::unique_lock<std::mutex> held( pool->lock );

			// The predicate covers both wake reasons, which is what makes a
			// spurious wake harmless and a missed notify impossible: the
			// condition is a fact about the queue rather than the notify.
			pool->work.wait( held, [] {
				return pool->stopping || pool->head != pool->tail;
			} );

			if ( pool->stopping && pool->head == pool->tail ) {
				return;
			}
			if ( !TakeGroup( &g ) ) {
				continue;
			}
		}

		RunGroup( g );
	}
}

}	// namespace


void Init( int workers )
{
	int		i;

	Shutdown();

	pool = new Pool();

	if ( workers < 0 ) {
		// One per hardware thread less the one that called us, which is a
		// worker too whenever it waits. hardware_concurrency is allowed to
		// answer 0 - "not computable" - and then this is a pool of none, which
		// still runs everything, on the caller.
		unsigned hw = std::thread::hardware_concurrency();

		workers = ( hw > 1 ) ? (int)( hw - 1 ) : 0;
	}

	for ( i = 0; i < workers; i++ ) {
		pool->workers.push_back( std::thread( WorkerMain ) );
	}
}


void Shutdown( void )
{
	size_t	i;

	if ( pool == nullptr ) {
		return;
	}

	{
		std::lock_guard<std::mutex> held( pool->lock );
		pool->stopping = true;
	}
	pool->work.notify_all();

	for ( i = 0; i < pool->workers.size(); i++ ) {
		pool->workers[i].join();
	}

	delete pool;
	pool = nullptr;
}


int WorkerCount( void )
{
	return ( pool != nullptr ) ? (int)pool->workers.size() : 0;
}


unsigned InlineDispatches( void )
{
	return ( pool != nullptr ) ? pool->inlineDispatches.load( std::memory_order_relaxed ) : 0;
}


void Dispatch( JobFn fn, void *user, unsigned count, unsigned groupSize,
	Counter *counter )
{
	unsigned	groups, g, queued = 0;

	if ( fn == nullptr || count == 0 ) {
		// A dispatch of nothing leaves the counter alone rather than setting it
		// to nought: the caller may be accumulating several dispatches into one.
		return;
	}
	if ( groupSize == 0 ) {
		groupSize = count;
	}

	groups = ( count + groupSize - 1 ) / groupSize;

	if ( counter != nullptr ) {
		counter->pending.fetch_add( groups, std::memory_order_relaxed );
	}

	// NO POOL, OR A POOL WITH NO WORKERS, and both run everything right here.
	//
	// The second half was missing and the test caught it: Init(0) built a pool,
	// the dispatch queued into its ring, and nothing ever took the groups out
	// again unless somebody happened to Wait. A caller that dispatches and
	// forgets to wait is a bug in the caller - but with the pool switched off it
	// was a SILENT one, and switched off is what the engine runs with until a
	// measurement asks for threads. The switch has to be a switch.
	if ( pool == nullptr || pool->workers.empty() ) {
		for ( g = 0; g < groups; g++ ) {
			Group one;

			one.fn = fn;
			one.user = user;
			one.first = g * groupSize;
			one.count = ( one.first + groupSize <= count )
				? groupSize : ( count - one.first );
			one.counter = counter;
			RunGroup( one );
		}
		return;
	}

	{
		std::lock_guard<std::mutex> held( pool->lock );

		for ( g = 0; g < groups; g++ ) {
			Group	*slot;

			if ( pool->tail - pool->head >= RING ) {
				break;			// full; the rest run on this thread
			}

			slot = &pool->ring[pool->tail & RING_MASK];
			slot->fn = fn;
			slot->user = user;
			slot->first = g * groupSize;
			slot->count = ( slot->first + groupSize <= count )
				? groupSize : ( count - slot->first );
			slot->counter = counter;
			pool->tail++;
			queued++;
		}
	}

	if ( queued > 0 ) {
		pool->work.notify_all();
	}

	// THE OVERFLOW RUNS HERE rather than being dropped or waited for. Waiting
	// for room while holding nothing would be a deadlock the moment a job
	// dispatches: the workers could all be inside jobs of ours.
	for ( g = queued; g < groups; g++ ) {
		Group one;

		one.fn = fn;
		one.user = user;
		one.first = g * groupSize;
		one.count = ( one.first + groupSize <= count )
			? groupSize : ( count - one.first );
		one.counter = counter;
		RunGroup( one );

		pool->inlineDispatches.fetch_add( 1, std::memory_order_relaxed );
	}
}


bool IsBusy( const Counter *counter )
{
	return ( counter != nullptr )
		&& counter->pending.load( std::memory_order_acquire ) != 0;
}


/*
THE WAITER HELPS, and that is not an optimisation.

A job that dispatches and then waits is ordinary - a parallel loop inside a
parallel loop - and a waiter that only sleeps would hold a worker hostage to
work that needs a worker to run. With every waiter also taking groups, the
number of threads able to make progress never falls below the number of threads
that exist.

The acquire load is what makes the jobs' writes visible here: it pairs with the
release in RunGroup's decrement.
*/
void Wait( Counter *counter )
{
	if ( counter == nullptr ) {
		return;
	}

	while ( counter->pending.load( std::memory_order_acquire ) != 0 ) {
		Group	g;
		bool	got = false;

		if ( pool != nullptr ) {
			std::lock_guard<std::mutex> held( pool->lock );
			got = TakeGroup( &g );
		}

		if ( got ) {
			RunGroup( g );
		} else {
			// Nothing to take and the counter is not nought, so the groups we
			// are waiting for are inside other threads. Yield rather than
			// sleeping on the condition variable: that variable is signalled
			// when work ARRIVES, and what this is waiting for is work
			// FINISHING - a different event, and sleeping on the wrong one is
			// how a waiter misses its wake-up.
			std::this_thread::yield();
		}
	}
}

}	// namespace df3Jobs
