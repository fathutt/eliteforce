/*
The job pool, with the claim that matters written as CONSERVATION.

WHAT A JOB POOL CAN GET WRONG QUIETLY. Not "does it run" - a pool that runs
everything twice looks exactly like one that runs everything once, from the
outside, until something counts. So:

    every index of the dispatched range runs EXACTLY ONCE

checked by counting per index rather than in total, because a total is satisfied
by one index running twice and another not at all. Everything else here -
waiting, nesting, the empty pool, the ring overflowing - is a variation on that
one claim plus "and Wait did not return early".

RUN TWICE. Once under address and undefined-behaviour sanitisers, and once under
the THREAD sanitiser, which is the only one of the three that can see the defect
this file is most likely to have. tools/ci/local.sh builds both; a pool checked
only under asan is a pool whose races nothing looked for.

AND IT IS CHECKED WITH NO WORKERS AT ALL, first. Init(0) is a legitimate state -
it is what the engine runs with until a measurement asks for threads - and a
pool that only works when it has threads is a pool that cannot be switched off.
*/

#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <thread>
#include <type_traits>
#include <vector>

#include "../src/core/jobs.h"

static int checks = 0;
static int failures = 0;

#define CHECK( cond, ... ) do { \
	checks++; \
	if ( !(cond) ) { \
		failures++; \
		printf( "FAIL %s:%d: ", __FILE__, __LINE__ ); \
		printf( __VA_ARGS__ ); \
		printf( "\n" ); \
		if ( failures > 40 ) { printf( "too many failures\n" ); exit( 1 ); } \
	} \
} while ( 0 )

struct Tally {
	std::vector<std::atomic<int> >	hits;

	explicit Tally( unsigned n ) : hits( n ) {
		for ( unsigned i = 0; i < n; i++ ) hits[i].store( 0 );
	}

	/* once, never, twice-or-more */
	void count( int *once, int *never, int *more ) const {
		*once = *never = *more = 0;
		for ( size_t i = 0; i < hits.size(); i++ ) {
			const int h = hits[i].load();
			if ( h == 1 ) (*once)++;
			else if ( h == 0 ) (*never)++;
			else (*more)++;
		}
	}
};

static_assert( std::is_nothrow_invocable_v<df3Jobs::JobFn, void *, unsigned>,
	"FND-64: JobFn must be noexcept so worker threads cannot throw" );

static void Touch( void *user, unsigned index ) noexcept
{
	Tally *t = (Tally *)user;
	t->hits[index].fetch_add( 1 );
}

/* Every index exactly once, at one worker count and one group size. */
static void OneShape( int workers, unsigned count, unsigned groupSize )
{
	df3Jobs::Init( workers );

	Tally				t( count );
	df3Jobs::Counter	c;

	df3Jobs::Dispatch( Touch, &t, count, groupSize, &c );
	df3Jobs::Wait( &c );

	int once, never, more;
	t.count( &once, &never, &more );

	CHECK( (unsigned)once == count,
		"%d worker(s), %u index(es) in groups of %u: %d ran once, %d never, %d more than once",
		workers, count, groupSize, once, never, more );
	CHECK( !df3Jobs::IsBusy( &c ), "Wait returned with the counter still at %u",
		c.pending.load() );

	df3Jobs::Shutdown();
}

int main( void )
{
	printf( "jobs_test\n" );

	/* ---- NO WORKERS AT ALL, first ----

	Init(0) is what the engine runs with until a measurement asks for threads.
	A pool that only works when it has threads is a pool that cannot be switched
	off, so this is checked before anything with a thread in it.
	*/
	{
		df3Jobs::Init( 0 );
		CHECK( df3Jobs::WorkerCount() == 0, "Init(0) made %d worker(s)",
			df3Jobs::WorkerCount() );

		Tally				t( 100 );
		df3Jobs::Counter	c;

		df3Jobs::Dispatch( Touch, &t, 100, 7, &c );
		/* WITHOUT WAITING: with no workers the dispatch itself ran everything,
		   and the counter has to be nought already. A pool that queues work
		   nobody will ever run is the failure this catches. */
		CHECK( !df3Jobs::IsBusy( &c ),
			"with no workers the dispatch left %u group(s) queued for nobody",
			c.pending.load() );

		int once, never, more;
		t.count( &once, &never, &more );
		CHECK( once == 100, "%d ran once, %d never, %d more than once", once, never, more );

		df3Jobs::Shutdown();
	}

	/* ---- and with no Init AT ALL, which is the state before the engine starts ---- */
	{
		Tally				t( 33 );
		df3Jobs::Counter	c;

		df3Jobs::Dispatch( Touch, &t, 33, 4, &c );
		df3Jobs::Wait( &c );

		int once, never, more;
		t.count( &once, &never, &more );
		CHECK( once == 33, "with no pool at all: %d once, %d never, %d more",
			once, never, more );
	}

	/* ---- EVERY SHAPE: workers, counts, group sizes ----

	The group sizes are chosen to land on both sides of every boundary: one that
	divides the count, one that does not, one larger than the count, and one.
	*/
	{
		static const int		kWorkers[] = { 0, 1, 2, 3, 8 };
		static const unsigned	kCounts[] = { 1, 2, 7, 64, 1000 };
		static const unsigned	kGroups[] = { 0, 1, 3, 8, 4096 };

		for ( unsigned w = 0; w < sizeof( kWorkers ) / sizeof( kWorkers[0] ); w++ ) {
			for ( unsigned n = 0; n < sizeof( kCounts ) / sizeof( kCounts[0] ); n++ ) {
				for ( unsigned g = 0; g < sizeof( kGroups ) / sizeof( kGroups[0] ); g++ ) {
					OneShape( kWorkers[w], kCounts[n], kGroups[g] );
				}
			}
		}
	}

	/* ---- a dispatch of nothing leaves the counter alone ---- */
	{
		df3Jobs::Init( 2 );

		Tally				t( 4 );
		df3Jobs::Counter	c;

		c.pending.store( 5 );			/* the caller is accumulating */
		df3Jobs::Dispatch( Touch, &t, 0, 4, &c );
		CHECK( c.pending.load() == 5,
			"a dispatch of nothing moved the counter to %u", c.pending.load() );

		c.pending.store( 0 );
		df3Jobs::Dispatch( 0, &t, 10, 4, &c );
		CHECK( c.pending.load() == 0, "a dispatch with no function set the counter to %u",
			c.pending.load() );

		df3Jobs::Wait( 0 );				/* and a wait on nothing returns */
		CHECK( !df3Jobs::IsBusy( 0 ), "a null counter is busy" );

		df3Jobs::Shutdown();
	}

	/* ---- TWO DISPATCHES INTO ONE COUNTER, waited once ---- */
	{
		df3Jobs::Init( 3 );

		Tally				a( 200 ), b( 300 );
		df3Jobs::Counter	c;

		df3Jobs::Dispatch( Touch, &a, 200, 16, &c );
		df3Jobs::Dispatch( Touch, &b, 300, 16, &c );
		df3Jobs::Wait( &c );

		int once, never, more;
		a.count( &once, &never, &more );
		CHECK( once == 200, "first dispatch: %d once, %d never, %d more", once, never, more );
		b.count( &once, &never, &more );
		CHECK( once == 300, "second dispatch: %d once, %d never, %d more", once, never, more );

		df3Jobs::Shutdown();
	}

	/* ---- WAIT RETURNS ONLY AFTER THE WORK, not when the queue empties ----

	Every job writes into a slot and the check reads those slots AFTER Wait. A
	counter dropped before the work is done - the ordering RunGroup is careful
	about - shows up here as a slot that is still zero.
	*/
	{
		df3Jobs::Init( 4 );

		struct Slow {
			std::vector<int>	out;
			explicit Slow( int n ) : out( n, 0 ) {}
		};
		Slow				s( 400 );
		df3Jobs::Counter	c;

		df3Jobs::Dispatch( []( void *user, unsigned i ) noexcept {
			Slow *me = (Slow *)user;
			/* enough work that a waiter returning early would see zeroes */
			int acc = 0;
			for ( int k = 0; k < 2000; k++ ) acc += (int)( i * 3 + k ) % 7;
			me->out[i] = acc + 1;
		}, &s, 400, 8, &c );

		df3Jobs::Wait( &c );

		int unfinished = 0;
		for ( size_t i = 0; i < s.out.size(); i++ ) {
			if ( s.out[i] == 0 ) unfinished++;
		}
		CHECK( unfinished == 0,
			"Wait returned with %d job(s) not yet finished - the counter was "
			"dropped before the work, or the acquire is missing", unfinished );

		df3Jobs::Shutdown();
	}

	/* ---- A JOB THAT DISPATCHES AND WAITS ----

	The deadlock this is here for: with two workers and both of them inside an
	outer job that waits, the inner groups need a thread and there is none -
	unless the waiter helps. It is the property with the most ways to be subtly
	wrong.
	*/
	{
		df3Jobs::Init( 2 );

		struct Nested {
			Tally	inner;
			Nested() : inner( 2 * 50 ) {}
		};
		Nested				n;
		df3Jobs::Counter	outer;

		df3Jobs::Dispatch( []( void *user, unsigned i ) noexcept {
			Nested *me = (Nested *)user;
			df3Jobs::Counter in;
			struct Arg { Nested *me; unsigned base; } arg = { me, i * 50 };

			df3Jobs::Dispatch( []( void *u, unsigned k ) noexcept {
				Arg *a = (Arg *)u;
				a->me->inner.hits[a->base + k].fetch_add( 1 );
			}, &arg, 50, 5, &in );

			df3Jobs::Wait( &in );
		}, &n, 2, 1, &outer );

		df3Jobs::Wait( &outer );

		int once, never, more;
		n.inner.count( &once, &never, &more );
		CHECK( once == 100, "nested dispatch: %d once, %d never, %d more - a "
			"waiter that does not help would not have got here at all",
			once, never, more );

		df3Jobs::Shutdown();
	}

	/* ---- THE RING OVERFLOWS AND EVERY INDEX STILL RUNS ONCE ----

	More groups than the ring holds. The overflow runs on the calling thread,
	which is the only answer that cannot deadlock: waiting for room while the
	workers are inside jobs of ours is a wait for something we are holding.

	And it is COUNTED, because a limit nobody can see is how a limit stays
	silent.
	*/
	{
		df3Jobs::Init( 2 );

		const unsigned		count = 4000;		/* groups of one: four rings' worth */
		Tally				t( count );
		df3Jobs::Counter	c;

		df3Jobs::Dispatch( Touch, &t, count, 1, &c );
		df3Jobs::Wait( &c );

		int once, never, more;
		t.count( &once, &never, &more );
		CHECK( (unsigned)once == count, "with the ring overflowing: %d once, %d never, %d more",
			once, never, more );
		CHECK( df3Jobs::InlineDispatches() > 0,
			"4000 groups of one did not overflow a ring of 1024, so the overflow "
			"path was never taken and nothing here checked it" );

		/* ---- AND NOW THE RING WRAPS ----

		The dispatch above left the write cursor at the end of the ring, so this
		second one starts by writing at index 1024 of an array of 1024 - unless
		the index is masked. Nothing checked that before: a single dispatch
		holds the lock while it queues, so the cursor stops AT the end and never
		goes past it, and dropping the mask stayed green through everything
		above. It takes a second dispatch after the first has drained.

		The ring is a heap allocation of exactly RING groups for the same
		reason: as a member array the overflow landed inside the Pool object,
		where asan does not look.
		*/
		Tally				t2( 32 );
		df3Jobs::Counter	c2;

		df3Jobs::Dispatch( Touch, &t2, 32, 1, &c2 );
		df3Jobs::Wait( &c2 );

		t.count( &once, &never, &more );
		CHECK( (unsigned)once == count, "the first dispatch after the wrap: "
			"%d once, %d never, %d more", once, never, more );
		t2.count( &once, &never, &more );
		CHECK( once == 32, "across the wrap: %d once, %d never, %d more",
			once, never, more );

		df3Jobs::Shutdown();
	}

	/* ---- Init twice, and Shutdown twice, are not a leak or a crash ---- */
	{
		df3Jobs::Init( 2 );
		df3Jobs::Init( 3 );
		CHECK( df3Jobs::WorkerCount() == 3, "a second Init left %d worker(s)",
			df3Jobs::WorkerCount() );

		Tally				t( 50 );
		df3Jobs::Counter	c;
		df3Jobs::Dispatch( Touch, &t, 50, 4, &c );
		df3Jobs::Wait( &c );

		int once, never, more;
		t.count( &once, &never, &more );
		CHECK( once == 50, "after a second Init: %d once, %d never, %d more", once, never, more );

		df3Jobs::Shutdown();
		df3Jobs::Shutdown();
		CHECK( df3Jobs::WorkerCount() == 0, "after Shutdown there are %d worker(s)",
			df3Jobs::WorkerCount() );
	}

	/* ---- and a pool shut down with a queue behind it does not lose the work ----

	Shutdown joins, and a worker only returns once the queue is empty, so the
	groups still queued run before it can. Otherwise a shutdown between a
	dispatch and its wait silently drops work.
	*/
	{
		df3Jobs::Init( 2 );

		Tally				t( 500 );
		df3Jobs::Counter	c;

		df3Jobs::Dispatch( Touch, &t, 500, 1, &c );
		df3Jobs::Shutdown();

		int once, never, more;
		t.count( &once, &never, &more );
		CHECK( once == 500, "shutting down behind a dispatch: %d once, %d never, %d more",
			once, never, more );
		CHECK( c.pending.load() == 0, "and the counter is at %u", c.pending.load() );
	}

	printf( "%d check(s), %d failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
