/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. Enforced by tools/ci/check_game_shared.py.
#include "sim/g_local.h"
#include "sim/objectives.h"
#include "sim/g_functions.h"

/*
=======================================================================

  SESSION DATA

Session data is the only data that stays persistant across level loads
and tournament restarts.
=======================================================================
*/

/*
================
G_WriteClientSessionData

Called on game shutdown
================
*/
void G_WriteClientSessionData( gclient_t *client ) {
	const char	*s;
	const char	*s2;
	const char	*var;
	int		i;

	s = va("%i", client->sess.sessionTeam );
	var = va( "session%i", (int)(client - level.clients) );
	gi.cvar_set( var, s );

	s2 = "";
	// Throw all status info into a string
	for (i=0;i< MAX_OBJECTIVES; i++)
	{
		s2 = va("%s %i %i",	s2, client->sess.mission_objectives[i].display,	client->sess.mission_objectives[i].status);
	}
	var = va( "sessionobj%i", (int)(client - level.clients) );
	gi.cvar_set( var, s2 );

	// Throw all mission stats in to a string
	s2 = va("%i %i %i %i %i %i %i %i %i %i %i %i",
			client->sess.missionStats.secretsFound,
			client->sess.missionStats.totalSecrets,
			client->sess.missionStats.shotsFired,
			client->sess.missionStats.hits,
			client->sess.missionStats.enemiesSpawned,
			client->sess.missionStats.enemiesKilled,
			client->sess.missionStats.saberThrownCnt,
			client->sess.missionStats.saberBlocksCnt,
			client->sess.missionStats.legAttacksCnt,
			client->sess.missionStats.armAttacksCnt,
			client->sess.missionStats.torsoAttacksCnt,
			client->sess.missionStats.otherAttacksCnt
			);

	var = va( "missionstats%i", (int)(client - level.clients) );
	gi.cvar_set( var, s2 );


	s2 = "";
	for (i=0;i< NUM_FORCE_POWERS; i++)
	{
		s2 = va("%s %i",s2, client->sess.missionStats.forceUsed[i]);
	}
	var = va( "sessionpowers%i", (int)(client - level.clients) );
	gi.cvar_set( var, s2 );


	s2 = "";
	for (i=0;i< WP_NUM_WEAPONS; i++)
	{
		s2 = va("%s %i",s2, client->sess.missionStats.weaponUsed[i]);
	}
	var = va( "sessionweapons%i", (int)(client - level.clients) );
	gi.cvar_set( var, s2 );

	// FRC-10/FRC-11: persist RPG state across map/session reconnects.
	const df3RpgState_t *rpg = &client->sess.rpg;
	s2 = va( "%u %u %u %llu %u %u %u %u %u %u %u %u %u",
		static_cast<unsigned>( rpg->xpTotal ),
		static_cast<unsigned>( rpg->spAvail ),
		static_cast<unsigned>( rpg->spSpent ),
		static_cast<unsigned long long>( rpg->skillNodes ),
		static_cast<unsigned>( rpg->perkSlotsMax ),
		static_cast<unsigned>( rpg->ngFlags ),
		static_cast<unsigned>( rpg->equippedPerks[0] ),
		static_cast<unsigned>( rpg->equippedPerks[1] ),
		static_cast<unsigned>( rpg->equippedPerks[2] ),
		static_cast<unsigned>( rpg->equippedPerks[3] ),
		static_cast<unsigned>( rpg->secretsAwarded ),
		static_cast<unsigned>( rpg->workbenchUnlocked ),
		static_cast<unsigned>( rpg->midpointReached ) );
	var = va( "sessionrpg%i", (int)(client - level.clients) );
	gi.cvar_set( var, s2 );
}

/*
================
G_ReadSessionData

Called on a reconnect
================
*/
void G_ReadSessionData( gclient_t *client ) {
	char	s[MAX_STRING_CHARS];
	const char	*var;
	int		i;

	var = va( "session%i", (int)(client - level.clients) );
	gi.Cvar_VariableStringBuffer( var, s, sizeof(s) );

	int tmp;
	sscanf( s, "%i", &tmp );
	client->sess.sessionTeam = (team_t)tmp;

	var = va( "sessionobj%i", (int)(client - level.clients) );
	gi.Cvar_VariableStringBuffer( var, s, sizeof(s) );

	// Clear first, then read what the string actually holds. Outcast read
	// straight over the array and left whatever was there if the cvar was
	// short; Academy clears, and clearing is right whoever writes the string.
	for ( i = 0; i < MAX_OBJECTIVES; i++ )
	{
		client->sess.mission_objectives[i].display = qfalse;
		client->sess.mission_objectives[i].status = OBJECTIVE_STAT_PENDING;
	}

	// WALK THE STRING BY WHAT sscanf CONSUMED, not by a fixed four characters.
	var = s;
	for ( i = 0; i < MAX_OBJECTIVES; i++ )
	{
		int	display = 0, status = 0, consumed = 0;

		if ( sscanf( var, "%i %i%n", &display, &status, &consumed ) != 2 )
		{//the string ran out - the rest keep the cleared values above
			break;
		}

		client->sess.mission_objectives[i].display = display ? qtrue : qfalse;
		client->sess.mission_objectives[i].status = status;
		var += consumed;
	}

	var = va( "missionstats%i", (int)(client - level.clients) );
	gi.Cvar_VariableStringBuffer( var, s, sizeof(s) );
	sscanf( s, "%i %i %i %i %i %i %i %i %i %i %i %i",
		&client->sess.missionStats.secretsFound,
		&client->sess.missionStats.totalSecrets,
		&client->sess.missionStats.shotsFired,
		&client->sess.missionStats.hits,
		&client->sess.missionStats.enemiesSpawned,
		&client->sess.missionStats.enemiesKilled,
		&client->sess.missionStats.saberThrownCnt,
		&client->sess.missionStats.saberBlocksCnt,
		&client->sess.missionStats.legAttacksCnt,
		&client->sess.missionStats.armAttacksCnt,
		&client->sess.missionStats.torsoAttacksCnt,
		&client->sess.missionStats.otherAttacksCnt);


	var = va( "sessionpowers%i", (int)(client - level.clients) );
	gi.Cvar_VariableStringBuffer( var, s, sizeof(s) );

	i=0;
	var = strtok( s, " " );
	// Bounded by the array, not by the string (FND-21, AUD-06): the cvar is
	// text anybody can set, and more numbers than NUM_FORCE_POWERS wrote past the end.
	while( var != nullptr && i < NUM_FORCE_POWERS )
	{
      /* While there are tokens in "s" */
	  client->sess.missionStats.forceUsed[i++] = atoi(var);
      /* Get next token: */
      var = strtok( nullptr, " " );
	}
	assert (i==NUM_FORCE_POWERS);

	var = va( "sessionweapons%i", (int)(client - level.clients) );
	gi.Cvar_VariableStringBuffer( var, s, sizeof(s) );

	i=0;
	var = strtok( s, " " );
	// Bounded by the array, not by the string (FND-21, AUD-06): the cvar is
	// text anybody can set, and more numbers than WP_NUM_WEAPONS wrote past the end.
	while( var != nullptr && i < WP_NUM_WEAPONS )
	{
      /* While there are tokens in "s" */
	  client->sess.missionStats.weaponUsed[i++] = atoi(var);
      /* Get next token: */
      var = strtok( nullptr, " " );
	}
	assert (i==WP_NUM_WEAPONS);

	DF3_RpgInit( &client->sess.rpg );
	var = va( "sessionrpg%i", (int)(client - level.clients) );
	gi.Cvar_VariableStringBuffer( var, s, sizeof(s) );
	if ( s[0] ) {
		unsigned xpTotal = 0, spAvail = 0, spSpent = 0, slots = DF3_RPG_BASE_PERK_SLOTS, ng = 0;
		unsigned p0 = 0, p1 = 0, p2 = 0, p3 = 0, secrets = 0, wb = 0, mid = 0;
		unsigned long long nodes = 0;
		if ( sscanf( s, "%u %u %u %llu %u %u %u %u %u %u %u %u %u",
				&xpTotal, &spAvail, &spSpent, &nodes, &slots, &ng,
				&p0, &p1, &p2, &p3, &secrets, &wb, &mid ) == 13 ) {
			client->sess.rpg.xpTotal = static_cast<uint32_t>( xpTotal );
			client->sess.rpg.spAvail = static_cast<uint16_t>( spAvail );
			client->sess.rpg.spSpent = static_cast<uint16_t>( spSpent );
			client->sess.rpg.skillNodes = static_cast<uint64_t>( nodes );
			client->sess.rpg.perkSlotsMax = static_cast<uint8_t>( slots );
			client->sess.rpg.ngFlags = static_cast<uint8_t>( ng );
			client->sess.rpg.equippedPerks[0] = static_cast<uint16_t>( p0 );
			client->sess.rpg.equippedPerks[1] = static_cast<uint16_t>( p1 );
			client->sess.rpg.equippedPerks[2] = static_cast<uint16_t>( p2 );
			client->sess.rpg.equippedPerks[3] = static_cast<uint16_t>( p3 );
			client->sess.rpg.secretsAwarded = static_cast<uint16_t>( secrets );
			client->sess.rpg.workbenchUnlocked = static_cast<uint8_t>( wb );
			client->sess.rpg.midpointReached = static_cast<uint8_t>( mid );
			DF3_RpgRefreshSlotCap( &client->sess.rpg );
		}
	}
}


/*
================
G_InitSessionData

Called on a first-time connect
================
*/
void G_InitSessionData( gclient_t *client, char *userinfo ) {
	clientSession_t	*sess;

	sess = &client->sess;

	sess->sessionTeam = TEAM_FREE;
	DF3_RpgInit( &sess->rpg );

	G_WriteClientSessionData( client );
}


/*
==================
G_InitWorldSession

==================
*/
void G_InitWorldSession( void ) {
}

/*
==================
G_WriteSessionData

==================
*/
void G_WriteSessionData( void ) {
	int		i;

	gi.cvar_set( "session", nullptr) ;

	for ( i = 0 ; i < level.maxclients ; i++ ) {
		if ( level.clients[i].pers.connected == CON_CONNECTED ) {
			G_WriteClientSessionData( &level.clients[i] );
		}
	}
}
