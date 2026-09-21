/*
The query-pool layout and the zone state machine, with no Vulkan at all.

TWO THINGS CAN BE WRONG HERE WITHOUT A DEVICE SAYING SO, and both are silent:

  1. TWO DIFFERENT THINGS LANDING ON THE SAME QUERY. A timestamp written into
     another zone's slot is not an error the validation layer sees - the query
     index is in range and the write succeeds. What arrives is one pass's time
     filed under another's, which is a plausible table and a wrong one, and the
     whole reason this profiler is being built is to stop guessing.

     So the claim is CONSERVATION, in the same shape as the ambient tokeniser's:
     every query index of every block is used by exactly one (buffer, zone,
     entry, end) - no gaps, no collisions - checked by walking all of them.

  2. A PAIR THAT IS HALF WRITTEN. vkGetQueryPoolResults on a query nothing wrote
     is not a small number, it is undefined; and a zone entered a ninth time
     with eight slots has nowhere to write. The state machine decides both, and
     it is the deciding that is tested rather than the driver call.

RECORDED HERE because the alternative is finding it on a table of numbers that
looks reasonable.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

/* The header names profile rows that live in the engine's enum. This test does
   not need them - it is about the pool and the state - so they are given
   values here rather than dragging df3_profile.h and the engine behind it. */
enum { JP_GPU_SHADOW, JP_GPU_MAIN, JP_GPU_AO, JP_GPU_BLOOM, JP_GPU_POST };

#include "../src/render/vulkan/vk_gpu_zones.h"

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

int main( void )
{
	printf( "gpu_zones_test\n" );

	/* ---- CONSERVATION: every query used exactly once ----

	Walked for a range of shapes rather than only the one the renderer is built
	with, because the arithmetic is what is being checked and a formula that is
	right for 2 buffers and 5 zones and wrong for 3 and 6 is still wrong.
	*/
	for ( int buffers = 1; buffers <= 4; buffers++ ) {
		for ( int zones = 1; zones <= 8; zones++ ) {
			for ( int slots = 1; slots <= 8; slots++ ) {
				const int per = VkGpu_QueriesPerBuffer( zones, slots );
				const int total = buffers * per;
				std::vector<int> hits( total, 0 );
				int outOfRange = 0;

				for ( int c = 0; c < buffers; c++ ) {
					for ( int h = 0; h < 2; h++ ) {
						int q = VkGpu_FrameQuery( c, h, zones, slots );
						if ( q < 0 || q >= total ) { outOfRange++; continue; }
						hits[q]++;
					}
					for ( int z = 0; z < zones; z++ ) {
						for ( int s = 0; s < slots; s++ ) {
							for ( int h = 0; h < 2; h++ ) {
								int q = VkGpu_ZoneQuery( c, z, s, h, zones, slots );
								if ( q < 0 || q >= total ) { outOfRange++; continue; }
								hits[q]++;
							}
						}
					}
				}

				CHECK( outOfRange == 0, "%d index(es) outside the pool at %d/%d/%d",
					outOfRange, buffers, zones, slots );

				int once = 0, never = 0, twice = 0;
				for ( int i = 0; i < total; i++ ) {
					if ( hits[i] == 1 ) once++;
					else if ( hits[i] == 0 ) never++;
					else twice++;
				}
				CHECK( once == total,
					"at %d buffer(s), %d zone(s), %d slot(s): %d used once, %d never, "
					"%d more than once", buffers, zones, slots, once, never, twice );
			}
		}
	}

	/* ---- and the blocks do not run into each other ---- */
	{
		const int zones = VK_GPU_ZONE_COUNT, slots = VK_GPU_ZONE_SLOTS;

		for ( int c = 0; c + 1 < 4; c++ ) {
			CHECK( VkGpu_BlockBase( c + 1, zones, slots )
					- VkGpu_BlockBase( c, zones, slots )
					== VkGpu_QueriesPerBuffer( zones, slots ),
				"the blocks for buffer %d and %d are not one block apart", c, c + 1 );
		}
		/* the frame pair is inside its own block and before every zone */
		for ( int c = 0; c < 4; c++ ) {
			int base = VkGpu_BlockBase( c, zones, slots );
			CHECK( VkGpu_FrameQuery( c, 0, zones, slots ) == base
				&& VkGpu_FrameQuery( c, 1, zones, slots ) == base + 1,
				"the frame pair of buffer %d is not at the front of its block", c );
			CHECK( VkGpu_ZoneQuery( c, 0, 0, 0, zones, slots ) == base + 2,
				"the first zone slot of buffer %d does not follow the frame pair", c );
		}
	}

	/* ---- out of range writes nothing rather than somewhere else ---- */
	{
		const int zones = VK_GPU_ZONE_COUNT, slots = VK_GPU_ZONE_SLOTS;

		CHECK( VkGpu_ZoneQuery( 0, -1, 0, 0, zones, slots ) == -1, "zone -1 got a query" );
		CHECK( VkGpu_ZoneQuery( 0, zones, 0, 0, zones, slots ) == -1, "zone past the end got a query" );
		CHECK( VkGpu_ZoneQuery( 0, 0, slots, 0, zones, slots ) == -1, "slot past the end got a query" );
		CHECK( VkGpu_ZoneQuery( 0, 0, -1, 0, zones, slots ) == -1, "slot -1 got a query" );
		CHECK( VkGpu_ZoneQuery( -1, 0, 0, 0, zones, slots ) == -1, "buffer -1 got a query" );
	}

	/* ---- the state machine: the ordinary case ---- */
	{
		vkGpuZoneState_t s;
		VkGpu_StateReset( &s, VK_GPU_ZONE_COUNT );

		CHECK( VkGpu_StateBegin( &s, VKZ_MAIN, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) == 0,
			"the first entry of a zone did not get slot 0" );
		{ int z = -2; CHECK( VkGpu_StateEndOpen( &s, &z ) == 0 && z == VKZ_MAIN,
			"the first entry did not close on slot 0 of main" ); }
		CHECK( s.used[VKZ_MAIN] == 1, "%d entry(s) counted, wanted 1", s.used[VKZ_MAIN] );

		CHECK( VkGpu_StateBegin( &s, VKZ_MAIN, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) == 1,
			"the second entry did not get slot 1" );
		CHECK( VkGpu_StateEndOpen( &s, 0 ) == 1, "the second entry did not close" );

		/* another zone has its own slots */
		CHECK( VkGpu_StateBegin( &s, VKZ_AO, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) == 0,
			"a second zone did not start at its own slot 0" );
		CHECK( VkGpu_StateEndOpen( &s, 0 ) == 0, "the second zone did not close" );

		CHECK( s.nested == 0 && s.overflow == 0,
			"an ordinary sequence reported nested=%d overflow=%d", s.nested, s.overflow );
	}

	/* ---- nesting is REFUSED, because the pool cannot express it ---- */
	{
		vkGpuZoneState_t s;
		VkGpu_StateReset( &s, VK_GPU_ZONE_COUNT );

		CHECK( VkGpu_StateBegin( &s, VKZ_MAIN, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) == 0, "outer" );
		CHECK( VkGpu_StateBegin( &s, VKZ_AO, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) == -1,
			"a zone opened inside another was allowed, so the inner end would have "
			"closed the outer pair and credited main with ao's time" );
		CHECK( s.nested == 1, "nested=%d, wanted 1", s.nested );
		CHECK( s.used[VKZ_AO] == 0, "the refused zone counted an entry" );

		/* the outer one still closes, and as ITSELF */
		{ int z = -2; CHECK( VkGpu_StateEndOpen( &s, &z ) == 0 && z == VKZ_MAIN,
			"the refused inner zone took the outer one's pair: closed zone %d", z ); }
	}

	/* ---- an end with nothing open is a no-op, not a defect ----

	vk_end_render_pass is called for instrumented and uninstrumented passes
	alike, so "nothing was open" is the ordinary case. What must NOT happen is
	that it counts an entry, because the read walks used[] and would then ask
	for a query nothing wrote.
	*/
	{
		vkGpuZoneState_t s;
		int z = -2;
		VkGpu_StateReset( &s, VK_GPU_ZONE_COUNT );

		CHECK( VkGpu_StateEndOpen( &s, &z ) == -1 && z == -1,
			"an end with nothing open returned slot/zone %d", z );
		for ( int i = 0; i < VK_GPU_ZONE_COUNT; i++ ) {
			CHECK( s.used[i] == 0, "an end with nothing open counted an entry in zone %d", i );
		}
		CHECK( s.nested == 0 && s.overflow == 0, "an end with nothing open was counted as a defect" );
	}

	/* ---- RUNNING OUT OF SLOTS IS COUNTED, not written over ----

	The ninth entry of a zone with eight slots has nowhere to go. Writing over
	the first would report a sum smaller than the truth and look like a fast
	pass, which is exactly the kind of silent limit the standard forbids.
	*/
	{
		vkGpuZoneState_t s;
		VkGpu_StateReset( &s, VK_GPU_ZONE_COUNT );

		for ( int i = 0; i < VK_GPU_ZONE_SLOTS; i++ ) {
			CHECK( VkGpu_StateBegin( &s, VKZ_SHADOW, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) == i,
				"entry %d did not get slot %d", i, i );
			VkGpu_StateEndOpen( &s, 0 );
		}
		CHECK( s.overflow == 0, "overflow=%d before the pool was full", s.overflow );

		CHECK( VkGpu_StateBegin( &s, VKZ_SHADOW, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) == -1,
			"the ninth entry of an eight-slot zone was given a slot" );
		CHECK( s.overflow == 1, "overflow=%d, wanted 1", s.overflow );
		CHECK( s.used[VKZ_SHADOW] == VK_GPU_ZONE_SLOTS,
			"the refused entry was counted: used=%d", s.used[VKZ_SHADOW] );
		CHECK( s.open == -1, "the refused begin left a zone open" );

		/* another zone is unaffected by a full one */
		CHECK( VkGpu_StateBegin( &s, VKZ_MAIN, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) == 0,
			"a full zone blocked a different one" );
	}

	/* ---- a pair that never ends is not read back ----

	used[] is incremented by the END and not by the begin, so a zone opened and
	abandoned leaves nothing for the read to walk. That is the whole guard
	against reading a query nothing wrote.
	*/
	{
		vkGpuZoneState_t s;
		VkGpu_StateReset( &s, VK_GPU_ZONE_COUNT );

		VkGpu_StateBegin( &s, VKZ_BLOOM, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS );
		CHECK( s.used[VKZ_BLOOM] == 0,
			"an open pair counted as an entry, so the read would ask for a query "
			"whose second half was never written" );
	}

	/* ---- reset clears everything ---- */
	{
		vkGpuZoneState_t s;
		VkGpu_StateReset( &s, VK_GPU_ZONE_COUNT );
		VkGpu_StateBegin( &s, VKZ_POST, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS );
		VkGpu_StateEndOpen( &s, 0 );
		VkGpu_StateBegin( &s, VKZ_POST, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS );
		VkGpu_StateBegin( &s, VKZ_POST, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS );

		VkGpu_StateReset( &s, VK_GPU_ZONE_COUNT );
		CHECK( s.open == -1 && s.nested == 0 && s.overflow == 0,
			"reset left open=%d nested=%d overflow=%d", s.open, s.nested, s.overflow );
		for ( int z = 0; z < VK_GPU_ZONE_COUNT; z++ ) {
			CHECK( s.used[z] == 0, "reset left zone %d with %d entry(s)", z, s.used[z] );
		}
	}

	printf( "%d check(s), %d failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
