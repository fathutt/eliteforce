/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Pure non-lethal Academy hub sparring state and rules (unit-testable, no engine deps).

#pragma once

#include <cstdint>

constexpr int DF3_SPAR_MAX_OPPONENTS = 4;

enum df3SparringMode_t : uint8_t {
	DF3_SPAR_NONE    = 0,
	DF3_SPAR_DUEL    = 1,
	DF3_SPAR_REMOTES = 2,
};

enum df3SparringOutcome_t : uint8_t {
	DF3_SPAR_CONTINUE    = 0,
	DF3_SPAR_PLAYER_WON  = 1,
	DF3_SPAR_TRAINER_WON = 2,
};

struct df3SparringState_t {
	df3SparringMode_t mode;
	int               opponentEntNums[DF3_SPAR_MAX_OPPONENTS];
	int               opponentCount;
	int               savedHealth;
	int               savedArmor;
	int               roundsCompleted;
	int               playerWins;
	int               trainerWins;
};

inline void DF3_SparringReset( df3SparringState_t *s )
{
	if ( !s ) {
		return;
	}
	s->mode = DF3_SPAR_NONE;
	for ( int i = 0; i < DF3_SPAR_MAX_OPPONENTS; ++i ) {
		s->opponentEntNums[i] = -1;
	}
	s->opponentCount = 0;
	s->savedHealth = 0;
	s->savedArmor = 0;
	s->roundsCompleted = 0;
	s->playerWins = 0;
	s->trainerWins = 0;
}

inline bool DF3_SparringIsActive( const df3SparringState_t *s )
{
	return s != nullptr && s->mode != DF3_SPAR_NONE;
}

inline bool DF3_SparringIsOpponent( const df3SparringState_t *s, int entNum )
{
	if ( !DF3_SparringIsActive( s ) || entNum <= 0 ) {
		return false;
	}
	for ( int i = 0; i < s->opponentCount && i < DF3_SPAR_MAX_OPPONENTS; ++i ) {
		if ( s->opponentEntNums[i] == entNum ) {
			return true;
		}
	}
	return false;
}

inline bool DF3_SparringStart( df3SparringState_t *s, df3SparringMode_t mode,
	int playerHealth, int playerArmor )
{
	if ( !s || mode == DF3_SPAR_NONE ) {
		return false;
	}
	s->mode = mode;
	for ( int i = 0; i < DF3_SPAR_MAX_OPPONENTS; ++i ) {
		s->opponentEntNums[i] = -1;
	}
	s->opponentCount = 0;
	s->savedHealth = ( playerHealth > 0 ) ? playerHealth : 100;
	s->savedArmor = ( playerArmor >= 0 ) ? playerArmor : 0;
	return true;
}

inline bool DF3_SparringAddOpponent( df3SparringState_t *s, int entNum )
{
	if ( !DF3_SparringIsActive( s ) || entNum <= 0 || s->opponentCount >= DF3_SPAR_MAX_OPPONENTS ) {
		return false;
	}
	if ( DF3_SparringIsOpponent( s, entNum ) ) {
		return true;
	}
	s->opponentEntNums[s->opponentCount++] = entNum;
	return true;
}

// Removes an opponent slot; returns true if that cleared the last active opponent.
inline bool DF3_SparringRemoveOpponent( df3SparringState_t *s, int entNum )
{
	if ( !DF3_SparringIsActive( s ) || entNum <= 0 ) {
		return false;
	}
	for ( int i = 0; i < s->opponentCount && i < DF3_SPAR_MAX_OPPONENTS; ++i ) {
		if ( s->opponentEntNums[i] == entNum ) {
			for ( int j = i; j + 1 < s->opponentCount; ++j ) {
				s->opponentEntNums[j] = s->opponentEntNums[j + 1];
			}
			s->opponentCount--;
			s->opponentEntNums[s->opponentCount] = -1;
			return s->opponentCount == 0;
		}
	}
	return false;
}

// Checks whether incoming damage would be lethal to the player or a non-lethal
// sparring partner. Remotes are allowed to explode individually and finish the
// bout when the last remote falls.
inline df3SparringOutcome_t DF3_SparringCheckNonLethal( const df3SparringState_t *s,
	int targetEntNum, int currentHealth, int damage )
{
	if ( !DF3_SparringIsActive( s ) || damage <= 0 ) {
		return DF3_SPAR_CONTINUE;
	}
	if ( currentHealth - damage >= 1 ) {
		return DF3_SPAR_CONTINUE;
	}
	if ( targetEntNum == 0 ) {
		return DF3_SPAR_TRAINER_WON;
	}
	if ( s->mode == DF3_SPAR_DUEL && DF3_SparringIsOpponent( s, targetEntNum ) ) {
		return DF3_SPAR_PLAYER_WON;
	}
	return DF3_SPAR_CONTINUE;
}

inline bool DF3_SparringShouldBlockDismember( const df3SparringState_t *s, int targetEntNum )
{
	if ( !DF3_SparringIsActive( s ) ) {
		return false;
	}
	return targetEntNum == 0 || DF3_SparringIsOpponent( s, targetEntNum );
}

inline bool DF3_SparringSuppressRewards( const df3SparringState_t *s, int victimEntNum )
{
	return DF3_SparringIsOpponent( s, victimEntNum );
}

inline void DF3_SparringFinishRound( df3SparringState_t *s, bool playerWon )
{
	if ( !DF3_SparringIsActive( s ) ) {
		return;
	}
	s->roundsCompleted++;
	if ( playerWon ) {
		s->playerWins++;
	} else {
		s->trainerWins++;
	}
	s->mode = DF3_SPAR_NONE;
	for ( int i = 0; i < DF3_SPAR_MAX_OPPONENTS; ++i ) {
		s->opponentEntNums[i] = -1;
	}
	s->opponentCount = 0;
}

inline void DF3_SparringStop( df3SparringState_t *s )
{
	if ( !s ) {
		return;
	}
	s->mode = DF3_SPAR_NONE;
	for ( int i = 0; i < DF3_SPAR_MAX_OPPONENTS; ++i ) {
		s->opponentEntNums[i] = -1;
	}
	s->opponentCount = 0;
}
