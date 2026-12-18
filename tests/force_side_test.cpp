/*
Which side of the Force each power belongs to.

WHAT THIS FILE IS FOR, and it is not "the table is copied correctly". Academy
shipped forcePowerDarkLight fully written out with NO READERS AT ALL, and with
its three saber entries named in the wrong order - harmless only because all
three were nought. So the risk here is not arithmetic, it is a power quietly
getting somebody else's answer. Everything below is written by NAME for that
reason, and the expectations are transcribed from the shipped table rather than
derived from the list under test: a test that asks the list what the list says
proves nothing.

THREE THINGS GUARD THIS, and they are different questions:

  this file                    every power's SIDE, and the shape of the whole
                               classification (four, four and eight);
  the compiler, anywhere       a power added to forcePowers_t and not
                               classified does not compile - the list is counted
                               against NUM_FORCE_POWERS in the header;
  check_force_side.py          the NAMES and their ORDER are the same in
                               q_shared.h, in the header, and in this file.

The stand-in enum below therefore does not have to carry the real numbers, and
it does not: nothing here reads a power's value. What it has to carry is the
real NAMES, and that is what the gate checks.
*/

#include <stdio.h>
#include <stdlib.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

typedef enum {
	FP_HEAL,
	FP_LEVITATION,
	FP_SPEED,
	FP_PUSH,
	FP_PULL,
	FP_TELEPATHY,
	FP_GRIP,
	FP_LIGHTNING,
	FP_SABERTHROW,
	FP_SABER_DEFENSE,
	FP_SABER_OFFENSE,
	FP_RAGE,
	FP_PROTECT,
	FP_ABSORB,
	FP_DRAIN,
	FP_SEE,
	NUM_FORCE_POWERS
} forcePowers_t;

#include "../src/core/force_side.h"
#include "../src/core/campaign.h"
#include "../src/core/dfscript.h"
#include "../src/core/game_desc.h"
#include "../src/game/common/sim/g_force_progression.h"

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

static const char *sideName( int side )
{
	switch ( side ) {
	case DF3_FORCE_NEUTRAL:	return "neutral";
	case DF3_FORCE_LIGHT:	return "light";
	case DF3_FORCE_DARK:	return "dark";
	default:		return "NOT A SIDE";
	}
}

/*
The answer, transcribed by hand from src/game/ja/game/wp_saber.cpp:173 as shipped.

Read the shipped table by its COMMENTS for the first eight and the last five;
the three saber entries are the ones whose comments are in the wrong order, and
all three are nought there, so nought is what they get here too - by name.
*/
struct expectation_t {
	forcePowers_t	power;
	const char	*name;
	int		side;
};

static const expectation_t expected[] = {
	{ FP_HEAL,          "FP_HEAL",          DF3_FORCE_LIGHT   },
	{ FP_LEVITATION,    "FP_LEVITATION",    DF3_FORCE_NEUTRAL },
	{ FP_SPEED,         "FP_SPEED",         DF3_FORCE_NEUTRAL },
	{ FP_PUSH,          "FP_PUSH",          DF3_FORCE_NEUTRAL },
	{ FP_PULL,          "FP_PULL",          DF3_FORCE_NEUTRAL },
	{ FP_TELEPATHY,     "FP_TELEPATHY",     DF3_FORCE_LIGHT   },
	{ FP_GRIP,          "FP_GRIP",          DF3_FORCE_DARK    },
	{ FP_LIGHTNING,     "FP_LIGHTNING",     DF3_FORCE_DARK    },
	{ FP_SABERTHROW,    "FP_SABERTHROW",    DF3_FORCE_NEUTRAL },
	{ FP_SABER_DEFENSE, "FP_SABER_DEFENSE", DF3_FORCE_NEUTRAL },
	{ FP_SABER_OFFENSE, "FP_SABER_OFFENSE", DF3_FORCE_NEUTRAL },
	{ FP_RAGE,          "FP_RAGE",          DF3_FORCE_DARK    },
	{ FP_PROTECT,       "FP_PROTECT",       DF3_FORCE_LIGHT   },
	{ FP_ABSORB,        "FP_ABSORB",        DF3_FORCE_LIGHT   },
	{ FP_DRAIN,         "FP_DRAIN",         DF3_FORCE_DARK    },
	{ FP_SEE,           "FP_SEE",           DF3_FORCE_NEUTRAL },
};

static dfscript::ReadFn DirReader( const std::filesystem::path& baseDir )
{
	return [baseDir]( const std::string& relPath, std::string& out, std::string& err ) -> bool {
		std::filesystem::path p = baseDir / relPath;
		std::ifstream f( p, std::ios::binary );
		if ( !f ) {
			err = "cannot open: " + p.string();
			return false;
		}
		std::ostringstream ss;
		ss << f.rdbuf();
		out = ss.str();
		return true;
	};
}

int main( int argc, char **argv )
{
	printf( "force_side_test\n" );

	const int count = (int)( sizeof( expected ) / sizeof( expected[0] ) );
	CHECK( count == (int)NUM_FORCE_POWERS,
		"the expectations name %d power(s), the enum has %d",
		count, (int)NUM_FORCE_POWERS );

	/* ---- EVERY POWER, BY NAME ---- */
	for ( int i = 0; i < count; i++ ) {
		const int got = DF3_ForceSideOf( expected[i].power );
		CHECK( got == expected[i].side,
			"%s is %s, expected %s",
			expected[i].name, sideName( got ), sideName( expected[i].side ) );
	}

	/* ---- AND THE SHAPE OF THE CLASSIFICATION ----
	 *
	 * Four, four and eight. This is here because the per-power loop above
	 * cannot see a mutation that moves TWO powers at once in opposite
	 * directions... it can, of course - but it can be made to pass by an
	 * expectations table edited to match a broken header, and the counts are
	 * a fact about Academy's design that a person reviewing such an edit
	 * would have to break knowingly rather than by accident.
	 */
	int light = 0, dark = 0, neutral = 0;
	for ( int i = 0; i < count; i++ ) {
		switch ( DF3_ForceSideOf( expected[i].power ) ) {
		case DF3_FORCE_LIGHT:	light++;	break;
		case DF3_FORCE_DARK:	dark++;		break;
		case DF3_FORCE_NEUTRAL:	neutral++;	break;
		default:
			CHECK( 0, "%s got %d, which is not a side",
				expected[i].name, DF3_ForceSideOf( expected[i].power ) );
			break;
		}
	}
	CHECK( light == 4, "light powers: %d, expected 4", light );
	CHECK( dark == 4, "dark powers: %d, expected 4", dark );
	CHECK( neutral == 8, "neutral powers: %d, expected 8", neutral );

	/* ---- THE THREE SIDES ARE THREE DIFFERENT NUMBERS ----
	 *
	 * Neutral has to be nought, because Academy's ps.forceSide is nought
	 * until something sets it and "no side yet" and "neither side" are the
	 * same state. Light and dark have to be 1 and 2, because that is what
	 * FORCE_LIGHTSIDE and FORCE_DARKSIDE have been since 2003 and the game
	 * writes ps.forceSide with those. The call site static_asserts the tie;
	 * this says the numbers here are at least distinct and in that order.
	 */
	CHECK( DF3_FORCE_NEUTRAL == 0, "neutral is %d", DF3_FORCE_NEUTRAL );
	CHECK( DF3_FORCE_LIGHT == 1, "light is %d", DF3_FORCE_LIGHT );
	CHECK( DF3_FORCE_DARK == 2, "dark is %d", DF3_FORCE_DARK );

	/* ---- THE SECOND READER AGREES WITH THE FIRST ---- */
	for ( int i = 0; i < count; i++ ) {
		const int aligned = DF3_ForceSideIsAligned( expected[i].power );
		const int want = ( expected[i].side != DF3_FORCE_NEUTRAL );
		CHECK( aligned == want,
			"%s: aligned says %d, side says %s",
			expected[i].name, aligned, sideName( expected[i].side ) );
	}

	/* ---- AND NOTHING OUTSIDE THE ENUM IS CLASSIFIED ----
	 *
	 * NUM_FORCE_POWERS is a marker, not a power. It reaches the switch as a
	 * case of its own precisely so that -Wswitch stays useful, and what it
	 * has to answer is "no side".
	 */
	CHECK( DF3_ForceSideOf( NUM_FORCE_POWERS ) == DF3_FORCE_NEUTRAL,
		"the marker got a side" );
	CHECK( DF3_ForceSideIsAligned( NUM_FORCE_POWERS ) == 0,
		"the marker is aligned" );

	/* ---- FRC-09: Outcast player has no dark powers; JA allows all ---- */
	for ( int i = 0; i < count; i++ ) {
		const int joAllowed = DF3_IsPlayerForcePowerAllowed( expected[i].power, 1 );
		const int jaAllowed = DF3_IsPlayerForcePowerAllowed( expected[i].power, 0 );
		CHECK( jaAllowed == 1, "JA allows %s", expected[i].name );
		CHECK( joAllowed == ( expected[i].side != DF3_FORCE_DARK ? 1 : 0 ),
			"JO player allowed mismatch for %s (got %d)", expected[i].name, joAllowed );
	}

	/* ---- UI-55 / ARC-99: act-end Force point awards & dedup driven by game.dfscript ---- */
	if ( argc > 1 ) {
		const std::filesystem::path gamesDir( argv[1] );
		df3GameDesc_t joDesc = {}, jaDesc = {};
		std::string err;
		CHECK( DF3_GameDesc_LoadFromReader( "game.dfscript", DirReader( gamesDir / "jo" ), joDesc, err ),
			"load jo game.dfscript: %s", err.c_str() );
		CHECK( DF3_GameDesc_LoadFromReader( "game.dfscript", DirReader( gamesDir / "ja" ), jaDesc, err ),
			"load ja game.dfscript: %s", err.c_str() );

		const df3ForceActAward_t kejim = DF3_ForceActForMap( &joDesc, "kejim" );
		CHECK( kejim.actId == nullptr && kejim.points == 0, "JO kejim awards 0 points" );

		const df3ForceActAward_t valley = DF3_ForceActForMap( &joDesc, "valley" );
		const df3ForceActAward_t trial = DF3_ForceActForMap( &joDesc, "yavin_trial" );
		CHECK( valley.points == 4 && trial.points == 4 && std::strcmp( valley.actId, trial.actId ) == 0,
			"JO valley and yavin_trial share canonical actId and award +4" );

		const df3ForceActAward_t cairn = DF3_ForceActForMap( &joDesc, "cairn" );
		CHECK( cairn.points == 5 && std::strcmp( cairn.actId, "jo_cairn" ) == 0,
			"JO cairn awards +5" );

		const df3ForceActAward_t t1 = DF3_ForceActForMap( &jaDesc, "t1_sour" );
		CHECK( t1.points == 1 && std::strcmp( t1.actId, "t1_sour" ) == 0,
			"JA tier mission awards +1" );

		const df3ForceActAward_t wedge = DF3_ForceActForMap( &jaDesc, "t2_wedge" );
		CHECK( wedge.points == 1 && std::strcmp( wedge.actId, "t2_wedge" ) == 0,
			"JA tier mission with map flags still awards +1" );

		const df3ForceActAward_t hoth = DF3_ForceActForMap( &jaDesc, "hoth2" );
		CHECK( hoth.points == 1 && std::strcmp( hoth.actId, "hoth2" ) == 0,
			"JA story mission hoth2 awards +1" );

		char buf[128] = "";
		CHECK( DF3_AppendForceAct( buf, "jo_valley", buf, sizeof( buf ) ), "first append succeeds" );
		CHECK( DF3_ForceActAlreadyAwarded( buf, "jo_valley" ), "act recorded" );
		CHECK( !DF3_AppendForceAct( buf, "jo_valley", buf, sizeof( buf ) ), "duplicate act refused" );
		CHECK( DF3_AppendForceAct( buf, "jo_cairn", buf, sizeof( buf ) ), "second distinct act succeeds" );
		CHECK( DF3_ForceActAlreadyAwarded( buf, "jo_cairn" ), "second act recorded" );
	}

	printf( "force side: %d check(s), %d failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
