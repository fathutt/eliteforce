/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Non-lethal Academy hub sparring arena (JA hub: Jedi trainer duel & remotes).

#include "sim/g_sparring.h"
#include "core/sparring_rules.h"
#include "sim/b_local.h"
#include "sim/g_functions.h"

extern gentity_t *NPC_Spawn_Do( gentity_t *ent, qboolean fullSpawnNow );
extern void       NPC_PrecacheByClassName( const char *type );

constexpr int DF3_NSF_DROP_TO_FLOOR = 16;

static df3SparringState_t g_sparring;

static void G_Sparring_ClearOpponents( void )
{
	for ( int i = 0; i < g_sparring.opponentCount && i < DF3_SPAR_MAX_OPPONENTS; ++i ) {
		const int num = g_sparring.opponentEntNums[i];
		if ( num > 0 && num < ENTITYNUM_WORLD ) {
			gentity_t *opp = &g_entities[num];
			if ( opp->inuse ) {
				G_FreeEntity( opp );
			}
		}
	}
}

static void G_Sparring_RestorePlayer( void )
{
	gentity_t *p = &g_entities[0];
	if ( !p->inuse || !p->client ) {
		return;
	}
	const int restoreHp = ( g_sparring.savedHealth > p->max_health )
		? g_sparring.savedHealth : ( p->max_health > 0 ? p->max_health : 100 );
	p->health = restoreHp;
	p->client->ps.stats[STAT_HEALTH] = restoreHp;
	if ( g_sparring.savedArmor > p->client->ps.stats[STAT_ARMOR] ) {
		p->client->ps.stats[STAT_ARMOR] = g_sparring.savedArmor;
	}
	p->client->ps.forcePower = p->client->ps.forcePowerMax;
}

static void G_Sparring_EndRound( qboolean playerWon )
{
	if ( !DF3_SparringIsActive( &g_sparring ) ) {
		return;
	}
	G_Sparring_ClearOpponents();
	DF3_SparringFinishRound( &g_sparring, playerWon != qfalse );
	G_Sparring_RestorePlayer();

	const char *msg = playerWon
		? "Sparring round complete: victory!"
		: "Sparring round complete: trainer wins.";
	gi.Printf( "sparring: %s (wins=%d losses=%d)\n",
		msg, g_sparring.playerWins, g_sparring.trainerWins );
	gi.SendServerCommand( 0, va( "cp \"%s\n\"", msg ) );
}

void G_Sparring_Reset( void )
{
	DF3_SparringReset( &g_sparring );
}

qboolean G_Sparring_IsActive( void )
{
	return DF3_SparringIsActive( &g_sparring ) ? qtrue : qfalse;
}

qboolean G_Sparring_IsOpponent( const gentity_t *ent )
{
	if ( !ent ) {
		return qfalse;
	}
	return DF3_SparringIsOpponent( &g_sparring, ent->s.number ) ? qtrue : qfalse;
}

qboolean G_Sparring_ShouldBlockDismember( const gentity_t *targ )
{
	if ( !targ ) {
		return qfalse;
	}
	return DF3_SparringShouldBlockDismember( &g_sparring, targ->s.number ) ? qtrue : qfalse;
}

qboolean G_Sparring_InterceptLethal( gentity_t *targ, int take )
{
	if ( !targ || !DF3_SparringIsActive( &g_sparring ) ) {
		return qfalse;
	}
	const df3SparringOutcome_t outcome = DF3_SparringCheckNonLethal(
		&g_sparring, targ->s.number, targ->health, take );
	if ( outcome == DF3_SPAR_CONTINUE ) {
		return qfalse;
	}

	targ->health = 1;
	if ( targ->client ) {
		targ->client->ps.stats[STAT_HEALTH] = 1;
	}
	G_Sparring_EndRound( ( outcome == DF3_SPAR_PLAYER_WON ) ? qtrue : qfalse );
	return qtrue;
}

void G_Sparring_OnOpponentDefeated( gentity_t *ent )
{
	if ( !ent || !DF3_SparringIsActive( &g_sparring ) ) {
		return;
	}
	if ( DF3_SparringRemoveOpponent( &g_sparring, ent->s.number ) ) {
		G_Sparring_EndRound( qtrue );
	}
}

void G_Sparring_Stop( void )
{
	if ( !DF3_SparringIsActive( &g_sparring ) ) {
		return;
	}
	G_Sparring_ClearOpponents();
	DF3_SparringStop( &g_sparring );
	G_Sparring_RestorePlayer();
	gi.Printf( "sparring: stopped\n" );
	gi.SendServerCommand( 0, "cp \"Sparring ended.\n\"" );
}

static gentity_t *G_Sparring_SpawnNpc( const char *npcType, const vec3_t origin, const vec3_t angles, qboolean dropToFloor )
{
	gentity_t *spawner = G_Spawn();
	if ( !spawner ) {
		return nullptr;
	}
	spawner->NPC_type = G_NewString( npcType );
	spawner->classname = G_NewString( "NPC_spawner" );
	spawner->count = 1;
	spawner->spawnflags = dropToFloor ? DF3_NSF_DROP_TO_FLOOR : 0;
	VectorCopy( origin, spawner->s.origin );
	VectorCopy( origin, spawner->currentOrigin );
	VectorCopy( angles, spawner->s.angles );
	VectorCopy( angles, spawner->currentAngles );
	G_SetOrigin( spawner, spawner->s.origin );
	G_SetAngles( spawner, spawner->s.angles );

	NPC_PrecacheByClassName( spawner->NPC_type );
	gentity_t *spawned = NPC_Spawn_Do( spawner, qtrue );
	G_FreeEntity( spawner );
	return spawned;
}

static void G_Sparring_StartMode( gentity_t *self, df3SparringMode_t mode, int count )
{
	if ( DF3_SparringIsActive( &g_sparring ) ) {
		G_Sparring_ClearOpponents();
		DF3_SparringStop( &g_sparring );
	}

	gentity_t *p = &g_entities[0];
	const int curHp = ( p->inuse && p->health > 0 ) ? p->health : 100;
	const int curArm = ( p->inuse && p->client ) ? p->client->ps.stats[STAT_ARMOR] : 0;
	DF3_SparringStart( &g_sparring, mode, curHp, curArm );
	G_Sparring_RestorePlayer();

	if ( mode == DF3_SPAR_DUEL ) {
		gentity_t *trainer = G_Sparring_SpawnNpc( "jeditrainer", self->s.origin, self->s.angles, qtrue );
		if ( !trainer || !trainer->client ) {
			DF3_SparringStop( &g_sparring );
			gi.Printf( "sparring: failed to spawn jeditrainer\n" );
			return;
		}
		trainer->client->playerTeam = TEAM_ENEMY;
		trainer->client->enemyTeam = TEAM_PLAYER;
		trainer->flags |= FL_UNDYING;
		if ( p->inuse ) {
			G_SetEnemy( trainer, p );
		}
		DF3_SparringAddOpponent( &g_sparring, trainer->s.number );
		gi.Printf( "sparring: started duel (jeditrainer ent=%d)\n", trainer->s.number );
		gi.SendServerCommand( 0, "cp \"Sparring started: Jedi Trainer (non-lethal).\n\"" );
		return;
	}

	if ( mode == DF3_SPAR_REMOTES ) {
		const int n = ( count >= 1 && count <= DF3_SPAR_MAX_OPPONENTS ) ? count : 2;
		int spawnedCount = 0;
		for ( int i = 0; i < n; ++i ) {
			vec3_t pos;
			VectorCopy( self->s.origin, pos );
			pos[0] += ( i - ( n - 1 ) * 0.5f ) * 96.0f;
			pos[2] += 64.0f;
			gentity_t *rem = G_Sparring_SpawnNpc( "remote", pos, self->s.angles, qfalse );
			if ( rem && rem->client ) {
				rem->client->playerTeam = TEAM_ENEMY;
				rem->client->enemyTeam = TEAM_PLAYER;
				if ( p->inuse ) {
					G_SetEnemy( rem, p );
				}
				DF3_SparringAddOpponent( &g_sparring, rem->s.number );
				spawnedCount++;
			}
		}
		if ( spawnedCount == 0 ) {
			DF3_SparringStop( &g_sparring );
			gi.Printf( "sparring: failed to spawn training remotes\n" );
			return;
		}
		gi.Printf( "sparring: started remotes (count=%d)\n", spawnedCount );
		gi.SendServerCommand( 0, va( "cp \"Sparring started: %d Training Remotes (non-lethal).\n\"", spawnedCount ) );
	}
}

void target_sparring_use( gentity_t *self, gentity_t *other, gentity_t *activator )
{
	(void)other;
	(void)activator;
	if ( !self ) {
		return;
	}
	const char *modeStr = ( self->message && self->message[0] ) ? self->message : "duel";
	if ( !Q_stricmp( modeStr, "stop" ) ) {
		G_Sparring_Stop();
	} else if ( !Q_stricmp( modeStr, "remotes" ) ) {
		G_Sparring_StartMode( self, DF3_SPAR_REMOTES, self->count );
	} else {
		G_Sparring_StartMode( self, DF3_SPAR_DUEL, 1 );
	}
}

void SP_target_sparring( gentity_t *self )
{
	G_SetOrigin( self, self->s.origin );
	G_SetAngles( self, self->s.angles );
	self->e_UseFunc = useF_target_sparring_use;

	// Precache the sparring opponent model on level load so arena start has zero hitch.
	const char *modeStr = ( self->message && self->message[0] ) ? self->message : "duel";
	if ( !Q_stricmp( modeStr, "remotes" ) ) {
		NPC_PrecacheByClassName( "remote" );
	} else if ( Q_stricmp( modeStr, "stop" ) != 0 ) {
		NPC_PrecacheByClassName( "jeditrainer" );
	}
}
