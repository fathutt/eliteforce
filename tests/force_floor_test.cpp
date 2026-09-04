/*
The rule behind g_forceManual, on every combination of its four inputs.

WHY IT IS A HEADER AND A TEST rather than four lines inside the engine: the
ENGINE half of this cannot be checked on this bench - observing it takes the
retail start scripts, and the bench has none of them. The DECISION can be
checked, exhaustively, and the wiring is then one call.

WHAT THE RULE HAS TO GET RIGHT, and each of the three is a way of being wrong
that looks reasonable:

  off        with g_forceManual off, nothing changes at all - the assignment is
             what Outcast has always done and what the campaign was balanced on;
  nought     a script setting a power to NOUGHT is a cutscene taking the saber
             and the powers away, and a maximum applied there leaves the player
             armed through a scene written for somebody who is not;
  the NPCs   their levels are a character sheet - a reborn set to Push 1 is a
             weaker reborn on purpose.
*/

#include <stdio.h>
#include <stdlib.h>

#include "../code/qcommon/df3_force_floor.h"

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
	printf( "force_floor_test\n" );

	/* ---- EVERY COMBINATION, and the answer written down beside it ---- */
	for ( int manual = 0; manual <= 1; manual++ ) {
		for ( int isPlayer = 0; isPlayer <= 1; isPlayer++ ) {
			for ( int wanted = 0; wanted <= 3; wanted++ ) {
				for ( int current = 0; current <= 3; current++ ) {
					const int got = DF3_ForceFloorLevel( wanted, current, manual, isPlayer );
					int want;

					if ( !manual || !isPlayer || wanted <= 0 ) {
						want = wanted;
					} else {
						want = ( current > wanted ) ? current : wanted;
					}

					CHECK( got == want,
						"manual=%d player=%d wanted=%d current=%d gave %d, wanted %d",
						manual, isPlayer, wanted, current, got, want );
				}
			}
		}
	}

	/* ---- and the three that are worth naming on their own ---- */

	/* off changes nothing, including downwards */
	CHECK( DF3_ForceFloorLevel( 1, 3, 0, 1 ) == 1,
		"with the cvar off a script lowering a power did not lower it" );

	/* on, the player keeps what they had */
	CHECK( DF3_ForceFloorLevel( 1, 3, 1, 1 ) == 3,
		"the player lost a level the next map's start script wrote down" );
	CHECK( DF3_ForceFloorLevel( 3, 1, 1, 1 ) == 3,
		"the script raising a power did not raise it" );
	CHECK( DF3_ForceFloorLevel( 2, 2, 1, 1 ) == 2, "an equal level moved" );

	/* NOUGHT IS THE CUTSCENE TAKING IT AWAY, and it still takes it away */
	CHECK( DF3_ForceFloorLevel( 0, 3, 1, 1 ) == 0,
		"a cutscene could not take the powers away, so the player walks into a "
		"scene written for somebody unarmed with a saber in hand" );
	CHECK( DF3_ForceFloorLevel( 0, 0, 1, 1 ) == 0, "nought over nought moved" );

	/* an NPC's sheet is its own */
	CHECK( DF3_ForceFloorLevel( 1, 3, 1, 0 ) == 1,
		"an NPC kept a level from whoever held these numbers last" );

	/* a level above the ceiling is not this function's business - it clamps
	   nothing, because the caller's range check is where a bad script is
	   reported and silently correcting one here would hide it */
	CHECK( DF3_ForceFloorLevel( 9, 1, 1, 1 ) == 9, "an out-of-range level was clamped here" );

	printf( "%d check(s), %d failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
