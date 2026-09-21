/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "client.h"
#include "cl_loadout.h"
#include "vmachine.h"

qboolean CL_LoadoutGet( loadout_t *out )
{
	if ( !out ) {
		return qfalse;
	}

	memset( out, 0, sizeof( *out ) );

	// NO GAME, NO ANSWER, and this is the case the old interface got wrong. Its
	// Force screen keeps a spare array for "there is no player yet" and edits
	// that instead, which means the screen has two sources of truth and shows
	// whichever one it happened to write last. Here there is one, and when it
	// is not there the caller is told.
	if ( !cls.cgameStarted ) {
		return qfalse;
	}

	VM_Call( CG_GET_LOADOUT, (intptr_t)out );

	if ( out->version != LOADOUT_VERSION ) {
		Com_Printf( S_COLOR_YELLOW "loadout: this game module answers version "
			"%i and this engine asks for %i\n", out->version, LOADOUT_VERSION );
		return qfalse;
	}

	return qtrue;
}

void CL_LoadoutSet( const loadout_t *in )
{
	if ( !in || !cls.cgameStarted ) {
		return;
	}

	VM_Call( CG_SET_LOADOUT, (intptr_t)in );
}

/*
=================
CL_Loadout_f

What the player knows and carries, as text, and one way to change it.

A CONSOLE COMMAND RATHER THAN A SCREEN, for now, and not because a screen is
too much work: a contract that can only be exercised through a screen cannot be
checked until the screen exists, and the screen is the harder half of the two.
This is the same reason the character list got a "characters" command before it
got a list to sit in.

    loadout                       what the player has
    loadout force <power> <level> set one power and hand the lot back
=================
*/
static void CL_Loadout_f( void )
{
	loadout_t loadout;

	if ( !CL_LoadoutGet( &loadout ) ) {
		Com_Printf( "loadout: no game is running\n" );
		return;
	}

	if ( Cmd_Argc() == 4 && !Q_stricmp( Cmd_Argv( 1 ), "force" ) ) {
		const int power = atoi( Cmd_Argv( 2 ) );
		const int level = atoi( Cmd_Argv( 3 ) );

		if ( power < 0 || power >= NUM_FORCE_POWERS ) {
			Com_Printf( "loadout: there are %i powers, numbered from nought\n",
				NUM_FORCE_POWERS );
			return;
		}

		loadout.powerLevel[power] = level;

		// KNOWN AND LEVEL ARE TWO THINGS, and a screen that set one without the
		// other would produce a player who has a power at level three and does
		// not know it - which is what the bit means and what every reader of it
		// checks first. Level nought is not knowing it.
		if ( level > 0 ) {
			loadout.powersKnown |= ( 1 << power );
		} else {
			loadout.powersKnown &= ~( 1 << power );
		}

		CL_LoadoutSet( &loadout );

		// Read back rather than reported from what was sent. The whole point of
		// a push is that the game gets to have the last word on it, and a
		// screen that printed its own intention would say the same thing
		// whether or not anything arrived.
		if ( !CL_LoadoutGet( &loadout ) ) {
			Com_Printf( "loadout: the game stopped answering\n" );
			return;
		}

		Com_Printf( "loadout: power %i is level %i, known %s\n", power,
			loadout.powerLevel[power],
			( loadout.powersKnown & ( 1 << power ) ) ? "yes" : "no" );
		return;
	}

	Com_Printf( "loadout: weapons %08x, holding %i, force %08x of %i\n",
		loadout.weapons, loadout.weapon, loadout.powersKnown, loadout.powerMax );

	for ( int i = 0; i < NUM_FORCE_POWERS; i++ ) {
		if ( loadout.powerLevel[i] || ( loadout.powersKnown & ( 1 << i ) ) ) {
			Com_Printf( "loadout: power %i level %i\n", i, loadout.powerLevel[i] );
		}
	}
}

void CL_InitLoadout( void )
{
	Cmd_AddCommand( "loadout", CL_Loadout_f );
}
