/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for pure non-lethal Academy hub sparring rules (src/core/sparring_rules.h).

#include "core/sparring_rules.h"

#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
		g_failures++; \
	} \
} while ( 0 )

int main( void )
{
	df3SparringState_t s;
	DF3_SparringReset( &s );

	CHECK( !DF3_SparringIsActive( &s ) );
	CHECK( !DF3_SparringIsOpponent( &s, 12 ) );
	CHECK( !DF3_SparringShouldBlockDismember( &s, 0 ) );
	CHECK( DF3_SparringCheckNonLethal( &s, 0, 10, 50 ) == DF3_SPAR_CONTINUE );

	// Start Jedi Trainer duel.
	CHECK( DF3_SparringStart( &s, DF3_SPAR_DUEL, 85, 40 ) );
	CHECK( DF3_SparringIsActive( &s ) );
	CHECK( s.savedHealth == 85 && s.savedArmor == 40 );
	CHECK( DF3_SparringAddOpponent( &s, 42 ) );
	CHECK( DF3_SparringIsOpponent( &s, 42 ) );
	CHECK( !DF3_SparringIsOpponent( &s, 43 ) );
	CHECK( DF3_SparringShouldBlockDismember( &s, 0 ) );
	CHECK( DF3_SparringShouldBlockDismember( &s, 42 ) );
	CHECK( !DF3_SparringShouldBlockDismember( &s, 99 ) );
	CHECK( DF3_SparringSuppressRewards( &s, 42 ) );
	CHECK( !DF3_SparringSuppressRewards( &s, 99 ) );

	// Non-lethal hits continue; lethal hits end the bout without death.
	CHECK( DF3_SparringCheckNonLethal( &s, 0, 100, 30 ) == DF3_SPAR_CONTINUE );
	CHECK( DF3_SparringCheckNonLethal( &s, 42, 100, 99 ) == DF3_SPAR_CONTINUE );
	CHECK( DF3_SparringCheckNonLethal( &s, 0, 20, 20 ) == DF3_SPAR_TRAINER_WON );
	CHECK( DF3_SparringCheckNonLethal( &s, 42, 15, 25 ) == DF3_SPAR_PLAYER_WON );

	DF3_SparringFinishRound( &s, true );
	CHECK( !DF3_SparringIsActive( &s ) );
	CHECK( s.roundsCompleted == 1 && s.playerWins == 1 && s.trainerWins == 0 );
	CHECK( !DF3_SparringIsOpponent( &s, 42 ) );

	// Training remotes bout: remotes can be popped individually; last remote ends round.
	CHECK( DF3_SparringStart( &s, DF3_SPAR_REMOTES, 100, 50 ) );
	CHECK( DF3_SparringAddOpponent( &s, 10 ) );
	CHECK( DF3_SparringAddOpponent( &s, 11 ) );
	CHECK( DF3_SparringCheckNonLethal( &s, 10, 10, 50 ) == DF3_SPAR_CONTINUE );
	CHECK( DF3_SparringCheckNonLethal( &s, 0, 5, 10 ) == DF3_SPAR_TRAINER_WON );
	CHECK( !DF3_SparringRemoveOpponent( &s, 10 ) );
	CHECK( DF3_SparringIsOpponent( &s, 11 ) );
	CHECK( DF3_SparringRemoveOpponent( &s, 11 ) );

	DF3_SparringFinishRound( &s, false );
	CHECK( s.roundsCompleted == 2 && s.playerWins == 1 && s.trainerWins == 1 );

	// Manual stop clears state cleanly.
	CHECK( DF3_SparringStart( &s, DF3_SPAR_DUEL, 100, 0 ) );
	CHECK( DF3_SparringAddOpponent( &s, 77 ) );
	DF3_SparringStop( &s );
	CHECK( !DF3_SparringIsActive( &s ) );
	CHECK( s.opponentCount == 0 );

	if ( g_failures ) {
		return 1;
	}
	std::printf( "sparring_rules_test: OK\n" );
	return 0;
}
