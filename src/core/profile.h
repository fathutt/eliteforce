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

// WHERE A FRAME GOES, in nanoseconds, as percentiles rather than as an average.
//
// WHY THIS EXISTS AT ALL. Every performance task in this project's backlog was
// written from READING the code: no vertex buffers, skinning on the processor,
// a second skinning on every collision trace, a sort by pointer value. Those are
// facts about the source and none of them is a measurement.
//
// The neighbouring tree already paid for the difference. Its roadmap carried a
// three-week task - a batcher, a texture atlas and a sort by material - and the
// first frame breakdown taken on real hardware said the sort costs TWO
// MICROSECONDS and the whole engine spends 0.24 ms of a 16.7 ms frame. The task
// was rewritten from the numbers. Nothing here has numbers yet.
//
// PERCENTILES AND NOT AN AVERAGE, and that is the second lesson from the same
// measurement. The one real stutter in that table was a submit whose median was
// 0.045 ms and whose worst frame was 15.5 - a texture upload, once per thousand
// frames. An average hides that completely; it is the tail that the player
// feels, and the tail is the only thing worth chasing.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// THE ZONES, AS ONE LIST. The enum, the names and the count all come from here,
// so a zone added in one place cannot be missing from another - which is the
// defect this project has already paid for twice in the shader uniform block.
//
// Deliberately coarse. A profiler with two hundred zones measures itself; what
// is wanted first is which QUARTER of the frame is expensive, and the fine
// division comes after that question is answered and against the answer.
//
// THE gpu/ ROWS ARE THE CARD'S OWN CLOCK, not the processor's, and they are the
// division this list said to wait for. gpu is the whole submission and has been
// in the tree since 9d4e0ce; it answered its question - on the bench it comes
// back within half a millisecond of present, which is what being GPU-bound
// looks like - and the question it cannot answer is WHICH PASS. These five are
// that. They are filled by Prof_Add out of a query pool a frame later, never by
// a scope, and they do not nest: see src/render/vulkan/vk_gpu_zones.h.
//
// A SLASH AND NOT A COLON in the names, and the reason is a lane rather than
// taste: tools/verify/profile_table.py takes its arguments as ZONE:N and
// OUTER:INNER, so a zone called g:main made --calls g:main:1 three fields and
// the whole lane died in a traceback. Found on the first run with the rows in.
#define DF3_PROFILE_ZONES(X) \
	X( JP_FRAME,      "frame" ) \
	X( JP_SERVER,     "server" ) \
	X( JP_CLIENT,     "client" ) \
	X( JP_SCENE,      "scene" ) \
	X( JP_CULL,       "cull" ) \
	X( JP_SKIN,       "skin" ) \
	X( JP_G2TRACE,    "g2trace" ) \
	X( JP_TRACE_SKIN, "traceskin" ) \
	X( JP_SORT,       "sort" ) \
	X( JP_RECORD,     "record" ) \
	X( JP_SHADOWFILL, "shadowfil" ) \
	X( JP_VIEW,       "view" ) \
	X( JP_DRAWSURFS,  "drawsurfs" ) \
	X( JP_UI2D,       "ui2d" ) \
	X( JP_SWAP,       "swap" ) \
	X( JP_ACQUIRE,    "acquire" ) \
	X( JP_SUBMIT,     "submit" ) \
	X( JP_PRESENT,    "present" ) \
	X( JP_GPU,        "gpu" ) \
	X( JP_GPU_SHADOW, "gpu/shadow" ) \
	X( JP_GPU_MAIN,   "gpu/main" ) \
	X( JP_GPU_AO,     "gpu/ao" ) \
	X( JP_GPU_BLOOM,  "gpu/bloom" ) \
	X( JP_GPU_POST,   "gpu/post" )

typedef enum {
#define DF3_PROFILE_ENUM(id, name) id,
	DF3_PROFILE_ZONES( DF3_PROFILE_ENUM )
#undef DF3_PROFILE_ENUM
	JP_COUNT
} df3ProfileZone_t;

// HOW MANY FRAMES ARE KEPT. A ring, so a long session reports its last stretch
// rather than its first: the interesting frames are the ones after the level
// has settled, and the first hundred of any run are texture uploads.
//
// Four thousand at 60 Hz is a bit over a minute, and at nine zones of eight
// bytes it is 288 kilobytes - small enough to be always allocated and never
// thought about.
#define DF3_PROFILE_FRAMES	4096

typedef struct {
	// The whole ring, one row per frame. Nanoseconds.
	int64_t		zone[DF3_PROFILE_FRAMES][JP_COUNT];

	// AND HOW MANY TIMES EACH ZONE WAS ENTERED IN THAT FRAME, which is a
	// different question from how long it took and the one this project
	// actually has open.
	//
	// The audit's claim about the collision-trace skinning is a claim about
	// FREQUENCY: the whole model is skinned again for every trace against it.
	// A duration alone cannot tell one expensive trace from forty cheap ones,
	// and those two findings lead to opposite work - the first is an algorithm
	// to replace, the second is a cache to switch on. G2API_CollisionDetectCache
	// already exists in the tree and nothing calls it.
	//
	// Counted on the OUTERMOST entry only, so it counts the times the frame
	// went into the zone rather than the depth it reached.
	int32_t		count[DF3_PROFILE_FRAMES][JP_COUNT];

	// How many frames have been written since the last reset, which is NOT the
	// same as how many the ring holds: past DF3_PROFILE_FRAMES the two differ
	// and every reader wants the smaller one.
	int			written;

	// The frame being filled now, and the depth of each zone so that a zone
	// entered twice in one frame - which happens the moment a view is drawn
	// through a portal - accumulates rather than overwriting.
	int64_t		open[JP_COUNT];
	int			depth[JP_COUNT];
	int64_t		accum[JP_COUNT];
	int32_t		accumCount[JP_COUNT];
} df3Profile_t;

// THE PERCENTILE, ON AN ARRAY THE CALLER OWNS.
//
// Written as arithmetic in a header rather than as a method on the ring, for
// the same reason tr_cluster.h is: this is the part with a claim in it, and a
// claim is worth a test. The rest - a clock, a cvar, a console command - is
// bookkeeping that a test would only restate.
//
// It SORTS ITS INPUT and leaves it ascending. A percentile is a position in a
// sorted sequence; hiding that would mean copying inside a function whose whole
// job is to be cheap, so it is said instead of surprising the caller.
//
// NEAREST RANK, not interpolated: the p-th percentile is the value at position
// ceil( p/100 * n ), counting from one. These are measurements of frames that
// happened, and the answer should be one of them - an interpolated 95th
// percentile is a frame nobody rendered.
static inline int64_t Prof_Percentile( int64_t *values, int count, int percent )
{
	int i, j, rank;

	if ( count <= 0 ) {
		return 0;
	}

	if ( percent < 0 ) percent = 0;
	if ( percent > 100 ) percent = 100;

	// Insertion sort, and it is the right one here: the array is at most
	// DF3_PROFILE_FRAMES long, this runs when a person types a command, and the
	// alternative is a comparator function and a cast through void.
	for ( i = 1; i < count; i++ ) {
		const int64_t v = values[i];

		for ( j = i - 1; j >= 0 && values[j] > v; j-- ) {
			values[j + 1] = values[j];
		}

		values[j + 1] = v;
	}

	// ceil( percent * count / 100 ) in integers, then one-based to zero-based.
	// The clamp at both ends is what makes percent 0 mean the smallest sample
	// rather than an index of minus one.
	rank = (int)( ( (int64_t)percent * (int64_t)count + 99 ) / 100 );

	if ( rank < 1 ) rank = 1;
	if ( rank > count ) rank = count;

	return values[rank - 1];
}


// Everything worth saying about one zone, in one pass.
typedef struct {
	int64_t		p50, p95, p99, worst, total;

	// Entries per frame: the median, and the sum over the whole ring. The
	// median rather than the mean for the same reason as everything else here -
	// a single frame that fired four hundred traces would otherwise be
	// reported as the ordinary case.
	int64_t		calls, callsTotal;

	int			frames;
} df3ProfileStat_t;


// The scratch array is the caller's, and it has to hold DF3_PROFILE_FRAMES
// entries. Passed in rather than allocated because this file allocates nothing:
// the renderer wants that memory on the stack of the command that prints, and
// the test wants it to be a local array.
static inline void Prof_Stat( const df3Profile_t *prof, int zone,
	int64_t *scratch, df3ProfileStat_t *out )
{
	int n, i;

	out->p50 = out->p95 = out->p99 = out->worst = out->total = 0;
	out->calls = out->callsTotal = 0;
	out->frames = 0;

	if ( prof == nullptr || zone < 0 || zone >= JP_COUNT ) {
		return;
	}

	n = prof->written;

	if ( n > DF3_PROFILE_FRAMES ) {
		n = DF3_PROFILE_FRAMES;
	}
	if ( n <= 0 ) {
		return;
	}

	// THE RING IS READ FROM THE START AND NOT FROM THE WRITE POSITION, and that
	// is correct for every question asked here: a percentile does not care what
	// order its samples arrived in, and neither does a maximum or a sum. Reading
	// it in time order would only matter to a question about WHEN, and there is
	// no such question here yet - when there is, it needs the write position and
	// this loop is not the place to fake it.
	for ( i = 0; i < n; i++ ) {
		const int64_t v = prof->zone[i][zone];

		scratch[i] = v;
		out->total += v;

		if ( v > out->worst ) {
			out->worst = v;
		}
	}

	out->frames = n;

	// After Prof_Percentile the array is sorted, so the next two calls are
	// sorting an already-sorted array - which insertion sort does in one pass.
	out->p50 = Prof_Percentile( scratch, n, 50 );
	out->p95 = Prof_Percentile( scratch, n, 95 );
	out->p99 = Prof_Percentile( scratch, n, 99 );

	// THE COUNTS GO THROUGH THE SAME ARRAY, and they have to go second: the
	// three lines above leave it holding the sorted durations, so filling it
	// again here is the only order in which one scratch buffer serves both.
	// The alternative is a second buffer of the same size on the caller's
	// stack, for a column.
	for ( i = 0; i < n; i++ ) {
		scratch[i] = (int64_t)prof->count[i][zone];
		out->callsTotal += scratch[i];
	}

	out->calls = Prof_Percentile( scratch, n, 50 );
}

// ENTERING AND LEAVING A ZONE, WITH THE CLOCK PASSED IN.
//
// The reading of the clock is the one thing here that cannot be tested - a
// clock checked against itself proves nothing - so it is the only thing left
// outside. Everything else is bookkeeping with rules in it, and the rules are
// where the mistakes are: what a zone entered twice in one frame should report,
// and what to do with a leave that has no enter.
//
// NESTING IS COUNTED, NOT FORBIDDEN. A view drawn through a portal runs the
// whole scene walk again inside the first one, and a zone that simply
// overwrote its start time would report the inner view's cost as the outer
// view's total. Counting the depth and taking the clock only on the outermost
// entry gives the wall time the frame spent anywhere inside that zone, counted
// once - and the call count follows the same rule, so it says how many times
// the frame went in rather than how deep it got.
static inline void Prof_EnterAt( df3Profile_t *prof, int zone, int64_t now )
{
	if ( prof == nullptr || zone < 0 || zone >= JP_COUNT ) {
		return;
	}

	if ( prof->depth[zone] == 0 ) {
		prof->open[zone] = now;
		prof->accumCount[zone]++;
	}

	prof->depth[zone]++;
}


static inline void Prof_LeaveAt( df3Profile_t *prof, int zone, int64_t now )
{
	if ( prof == nullptr || zone < 0 || zone >= JP_COUNT ) {
		return;
	}

	// A LEAVE WITH NO ENTER, dropped rather than accumulated. It happens the
	// moment the profiler is switched on halfway through a frame, and the
	// duration it would otherwise record is measured from nought - the whole
	// uptime of the process, which puts one row in the ring six orders of
	// magnitude above every other and owns every percentile above the median.
	if ( prof->depth[zone] <= 0 ) {
		prof->depth[zone] = 0;
		return;
	}

	prof->depth[zone]--;

	if ( prof->depth[zone] == 0 ) {
		prof->accum[zone] += now - prof->open[zone];
	}
}


// Commit what the frame accumulated into row `at` of the ring and clear it for
// the next one. Separated from Prof_EndFrame for the same reason as the two
// above: the ring's arithmetic can be checked, the cvar and the clock cannot.
static inline void Prof_CommitFrame( df3Profile_t *prof, int at )
{
	int i;

	if ( prof == nullptr || at < 0 || at >= DF3_PROFILE_FRAMES ) {
		return;
	}

	for ( i = 0; i < JP_COUNT; i++ ) {
		prof->zone[at][i] = prof->accum[i];
		prof->count[at][i] = prof->accumCount[i];

		prof->accum[i] = 0;
		prof->accumCount[i] = 0;
		prof->depth[i] = 0;
		prof->open[i] = 0;
	}

	// Saturated rather than wrapped: written is only ever compared against the
	// ring size, and an int that wrapped after two billion frames would compare
	// as negative and report nothing at all.
	if ( prof->written < DF3_PROFILE_FRAMES ) {
		prof->written++;
	}
}


// THE CARD'S OWN CLOCK, TURNED INTO THE SAME NANOSECONDS AS EVERY OTHER ZONE.
//
// A timestamp query returns a count of TICKS on a clock that is not the
// processor's, and turning it into a duration needs two numbers the device
// reports: how many nanoseconds a tick is (timestampPeriod, a float, and 1.0 on
// nothing at all - 0.83 on one part here and 38.4 on another) and how many of
// the sixty-four bits actually count (timestampValidBits).
//
// THE VALID BITS ARE THE WHOLE REASON THIS IS A FUNCTION. Some hardware reports
// 32, and a 32-bit tick counter at a nanosecond a tick WRAPS EVERY FOUR
// SECONDS. Subtracting without masking then gives a number near 2^64 for one
// frame in a few hundred - which lands in the 99th percentile and the maximum,
// which are the two columns anybody reads, and looks exactly like a stutter.
//
// Masking both ends and subtracting inside the mask gives the true short delta
// through a wrap, because unsigned arithmetic wraps the same way the counter
// does. That is the one claim here worth a test.
static inline int64_t Prof_GpuNanoseconds( uint64_t begin, uint64_t end,
	float period, int validBits )
{
	uint64_t mask, delta;

	if ( validBits <= 0 || validBits > 64 ) {
		validBits = 64;
	}

	mask = ( validBits >= 64 )
		? ~(uint64_t)0
		: ( ( (uint64_t)1 << validBits ) - 1 );

	// Both ends masked and then the difference masked again. The two inner
	// masks are for the reader and not for the arithmetic: the low bits of a
	// two's-complement subtraction depend only on the low bits of its operands,
	// so the outer mask alone gives the same answer. Written out because
	// "mask the ends" is the rule somebody will need to apply somewhere the
	// shortcut does not hold, and a mutation that removes the inner masks is
	// correctly NOT caught by the test - which is worth saying rather than
	// leaving as a hole somebody finds later and reports as one.
	delta = ( ( end & mask ) - ( begin & mask ) ) & mask;

	// A period of nought means the device said nothing useful, and a duration
	// computed from it would be nought anyway - said here rather than left to
	// arrive as a column of zeroes with no explanation.
	if ( !( period > 0.0f ) ) {
		return 0;
	}

	// The multiply in floating point and the result in integers, so the rest of
	// the profile stays integer nanoseconds. A frame is at most a few hundred
	// million of them; the precision of a double covers that with room to
	// spare.
	//
	// ROUNDED AND NOT TRUNCATED, and the difference is not cosmetic. The period
	// arrives as a float: 0.83 is stored as 0.8299999833, so a million ticks
	// truncate to 829999 nanoseconds instead of 830000. That is a bias in one
	// direction on every sample, small on one frame and systematic over a ring
	// of four thousand.
	return (int64_t)( (double)delta * (double)period + 0.5 );
}


// The frame boundary. Begin closes nothing and End commits the row.
void Prof_BeginFrame( void );
void Prof_EndFrame( void );

void Prof_Enter( int zone );
void Prof_Leave( int zone );

// A DURATION SOMEBODY ELSE MEASURED, added to this frame's row.
//
// The card's clock is read a frame or two after the frame it belongs to - the
// results are only readable once the fence for that submission has been waited
// on - so the number lands in a later row than the one it describes. Over a
// ring of nine hundred frames that shift moves no percentile; over five it
// would, and a reader asking about five frames is asking the wrong instrument.
void Prof_Add( int zone, int64_t nanoseconds );

void Prof_Reset( void );

// Registers com_profile and the profiledump command.
void Prof_Init( void );

// The ring itself, for the dump and for the test.
df3Profile_t *Prof_Data( void );

// Nought when the profiler is off, and every zone checks it. A branch on a
// cached integer is not what makes a frame slow; a clock read in a loop that
// runs per surface is.
extern int prof_active;

#ifdef __cplusplus
}

// The scope form, and the only one worth using inside the renderer: a zone left
// open by an early return reports the rest of the frame as its own cost, and
// every function this is going into has early returns.
class Df3ProfileScope {
public:
	explicit Df3ProfileScope( int zone ) : zone_( zone ) {
		if ( prof_active ) {
			Prof_Enter( zone_ );
		}
	}
	~Df3ProfileScope() {
		if ( prof_active ) {
			Prof_Leave( zone_ );
		}
	}
private:
	Df3ProfileScope( const Df3ProfileScope & );
	Df3ProfileScope &operator=( const Df3ProfileScope & );
	int zone_;
};

#define DF3_PROFILE_PASTE2( a, b )	a##b
#define DF3_PROFILE_PASTE( a, b )	DF3_PROFILE_PASTE2( a, b )
#define DF3_PROFILE_SCOPE( zone ) \
	Df3ProfileScope DF3_PROFILE_PASTE( df3ProfileScope_, __LINE__ )( zone )

#endif
