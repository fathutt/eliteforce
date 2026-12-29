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

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// THE ZONES, AS ONE LIST. The enum, the names and the count all come from here,
// so a zone added in one place cannot be missing from another - which is the
// defect this project has already paid for twice in the shader uniform block.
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

// MEM-04: Per-frame allocation tracking alongside timing zones.
typedef enum {
	JP_ALLOC_ZMALLOC = 0,
	JP_ALLOC_NEW = 1,
	JP_ALLOC_COUNT = 2
} df3ProfileAllocKind_t;

#define DF3_PROFILE_MAX_TAGS	64

typedef struct {
	// The whole ring, one row per frame. Nanoseconds.
	int64_t		zone[DF3_PROFILE_FRAMES][JP_COUNT];

	// AND HOW MANY TIMES EACH ZONE WAS ENTERED IN THAT FRAME, which is a
	// different question from how long it took and the one this project
	// actually has open.
	int32_t		count[DF3_PROFILE_FRAMES][JP_COUNT];

	// MEM-04: Per-frame allocation counts and byte totals (Z_Malloc vs C++ new).
	int32_t		allocCalls[DF3_PROFILE_FRAMES][JP_ALLOC_COUNT];
	int64_t		allocBytes[DF3_PROFILE_FRAMES][JP_ALLOC_COUNT];

	// Cumulative Z_Malloc counts/bytes per memtag_t over the profiled window.
	int64_t		tagAllocCalls[DF3_PROFILE_MAX_TAGS];
	int64_t		tagAllocBytes[DF3_PROFILE_MAX_TAGS];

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
	int32_t		accumAllocCalls[JP_ALLOC_COUNT];
	int64_t		accumAllocBytes[JP_ALLOC_COUNT];
} df3Profile_t;

// THE PERCENTILE, ON AN ARRAY THE CALLER OWNS.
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

// MEM-04: Record one allocation directly into a df3Profile_t (testable without engine).
static inline void Prof_RecordAllocAt( df3Profile_t *prof, int kind, int tag, int64_t bytes )
{
	if ( prof == nullptr || kind < 0 || kind >= JP_ALLOC_COUNT || bytes < 0 ) {
		return;
	}
	prof->accumAllocCalls[kind]++;
	prof->accumAllocBytes[kind] += bytes;
	if ( kind == JP_ALLOC_ZMALLOC && tag >= 0 && tag < DF3_PROFILE_MAX_TAGS ) {
		prof->tagAllocCalls[tag]++;
		prof->tagAllocBytes[tag] += bytes;
	}
}

// MEM-04: Percentile stats for per-frame allocation calls and bytes.
static inline void Prof_AllocStat( const df3Profile_t *prof, int kind,
	int64_t *scratch, df3ProfileStat_t *callsOut, df3ProfileStat_t *bytesOut )
{
	int n, i;

	if ( callsOut ) {
		callsOut->p50 = callsOut->p95 = callsOut->p99 = callsOut->worst = callsOut->total = 0;
		callsOut->calls = callsOut->callsTotal = 0;
		callsOut->frames = 0;
	}
	if ( bytesOut ) {
		bytesOut->p50 = bytesOut->p95 = bytesOut->p99 = bytesOut->worst = bytesOut->total = 0;
		bytesOut->calls = bytesOut->callsTotal = 0;
		bytesOut->frames = 0;
	}
	if ( prof == nullptr || kind < 0 || kind >= JP_ALLOC_COUNT ) {
		return;
	}
	n = prof->written;
	if ( n > DF3_PROFILE_FRAMES ) {
		n = DF3_PROFILE_FRAMES;
	}
	if ( n <= 0 ) {
		return;
	}

	if ( callsOut ) {
		for ( i = 0; i < n; i++ ) {
			const int64_t v = (int64_t)prof->allocCalls[i][kind];
			scratch[i] = v;
			callsOut->total += v;
			if ( v > callsOut->worst ) {
				callsOut->worst = v;
			}
		}
		callsOut->frames = n;
		callsOut->p50 = Prof_Percentile( scratch, n, 50 );
		callsOut->p95 = Prof_Percentile( scratch, n, 95 );
		callsOut->p99 = Prof_Percentile( scratch, n, 99 );
	}
	if ( bytesOut ) {
		for ( i = 0; i < n; i++ ) {
			const int64_t v = prof->allocBytes[i][kind];
			scratch[i] = v;
			bytesOut->total += v;
			if ( v > bytesOut->worst ) {
				bytesOut->worst = v;
			}
		}
		bytesOut->frames = n;
		bytesOut->p50 = Prof_Percentile( scratch, n, 50 );
		bytesOut->p95 = Prof_Percentile( scratch, n, 95 );
		bytesOut->p99 = Prof_Percentile( scratch, n, 99 );
	}
}

// ENTERING AND LEAVING A ZONE, WITH THE CLOCK PASSED IN.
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

	for ( i = 0; i < JP_ALLOC_COUNT; i++ ) {
		prof->allocCalls[at][i] = prof->accumAllocCalls[i];
		prof->allocBytes[at][i] = prof->accumAllocBytes[i];
		prof->accumAllocCalls[i] = 0;
		prof->accumAllocBytes[i] = 0;
	}

	// Saturated rather than wrapped: written is only ever compared against the
	// ring size, and an int that wrapped after two billion frames would compare
	// as negative and report nothing at all.
	if ( prof->written < DF3_PROFILE_FRAMES ) {
		prof->written++;
	}
}


// THE CARD'S OWN CLOCK, TURNED INTO THE SAME NANOSECONDS AS EVERY OTHER ZONE.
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
	// the profile stays integer nanoseconds. Saturate on >= 2^63 to avoid signed
	// float-to-int64 overflow UB on 64-bit wraparound deltas.
	{
		const double ns = (double)delta * (double)period + 0.5;
		if ( ns >= 9223372036854775808.0 ) {
			return INT64_MAX;
		}
		return (int64_t)ns;
	}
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

// MEM-04: Thread-safe allocation hooks (wired in Prof_Init when com_profile is active).
void Prof_RecordZAlloc( int tag, int64_t bytes );
const char *Z_TagName( int tag );
void Z_SetAllocHook( void (*fn)( int tag, int64_t bytes ) );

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
