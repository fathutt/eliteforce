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
#include "cl_binds.h"
#include "keycodes.h"

// The key table lives in cl_keys.cpp and its header has no include guard, so it
// is declared rather than included: including it twice in one translation unit
// redefines every type in it.
void		Key_SetBinding( int keynum, const char *binding );
const char	*Key_GetBinding( int keynum );
#include "../qcommon/stringed_ingame.h"

// The list. Order is the order a screen shows them in, and the groups are
// contiguous rather than sorted at display time - a table that reads top to
// bottom the way the screen does is a table whose mistakes are visible in it.
//
// EVERY COMMAND HERE IS ONE THE OLD INTERFACE ALREADY BOUND. The two lists it
// carried were the shipped vocabulary and this is those lists with a label and
// a heading against each entry, not a new set - a screen that offered a binding
// the game does not have would look identical to one that worked. That
// interface is gone; the vocabulary it carried is the game's, so it stayed.
//
// Including the parts that read like mistakes. Outcast binds "load quik" and
// "save quik*"; Academy binds "load quick" and "save quick". The typo and the
// asterisk are what its menus have written since 2002, so they are what a
// config carried since then contains, and correcting them here would silently
// unbind two keys on every existing install.
static const uiBind_t ui_binds[] = {
	{ "+forward",                  "forward",               "Movement",    UI_BIND_BOTH },
	{ "+back",                     "back",                  "Movement",    UI_BIND_BOTH },
	{ "+moveleft",                 "step left",             "Movement",    UI_BIND_BOTH },
	{ "+moveright",                "step right",            "Movement",    UI_BIND_BOTH },
	{ "+left",                     "turn left",             "Movement",    UI_BIND_BOTH },
	{ "+right",                    "turn right",            "Movement",    UI_BIND_BOTH },
	{ "+moveup",                   "jump",                  "Movement",    UI_BIND_BOTH },
	{ "+movedown",                 "crouch",                "Movement",    UI_BIND_BOTH },
	{ "+speed",                    "walk",                  "Movement",    UI_BIND_BOTH },
	{ "+strafe",                   "strafe",                "Movement",    UI_BIND_BOTH },
	{ "+mlook",                    "mouse look",            "Movement",    UI_BIND_BOTH },
	{ "+lookup",                   "look up",               "Movement",    UI_BIND_BOTH },
	{ "+lookdown",                 "look down",             "Movement",    UI_BIND_BOTH },
	{ "centerview",                "centre view",           "Movement",    UI_BIND_BOTH },
	{ "+attack",                   "attack",                "Attack",      UI_BIND_BOTH },
	{ "+altattack",                "alternate attack",      "Attack",      UI_BIND_BOTH },
	{ "saberAttackCycle",          "saber style",           "Attack",      UI_BIND_BOTH },
	{ "+use",                      "use",                   "Attack",      UI_BIND_BOTH },
	{ "zoom",                      "zoom",                  "Attack",      UI_BIND_BOTH },
	{ "+useforce",                 "use the Force",         "Force",       UI_BIND_BOTH },
	{ "forcenext",                 "next power",            "Force",       UI_BIND_BOTH },
	{ "forceprev",                 "previous power",        "Force",       UI_BIND_BOTH },
	{ "force_heal",                "heal",                  "Force",       UI_BIND_BOTH },
	{ "force_speed",               "speed",                 "Force",       UI_BIND_BOTH },
	{ "force_pull",                "pull",                  "Force",       UI_BIND_BOTH },
	{ "force_throw",               "push",                  "Force",       UI_BIND_BOTH },
	{ "force_distract",            "mind trick",            "Force",       UI_BIND_BOTH },
	{ "+force_grip",               "grip",                  "Force",       UI_BIND_BOTH },
	{ "+force_lightning",          "lightning",             "Force",       UI_BIND_BOTH },
	{ "+force_drain",              "drain",                 "Force",       UI_BIND_ACADEMY },
	{ "force_absorb",              "absorb",                "Force",       UI_BIND_ACADEMY },
	{ "force_protect",             "protect",               "Force",       UI_BIND_ACADEMY },
	{ "force_rage",                "rage",                  "Force",       UI_BIND_ACADEMY },
	{ "force_sight",               "sight",                 "Force",       UI_BIND_ACADEMY },
	{ "weapnext",                  "next weapon",           "Weapons",     UI_BIND_BOTH },
	{ "weapprev",                  "previous weapon",       "Weapons",     UI_BIND_BOTH },
	{ "weapon 0",                  "weapon 0",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 1",                  "weapon 1",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 2",                  "weapon 2",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 3",                  "weapon 3",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 4",                  "weapon 4",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 5",                  "weapon 5",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 6",                  "weapon 6",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 7",                  "weapon 7",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 8",                  "weapon 8",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 9",                  "weapon 9",              "Weapons",     UI_BIND_BOTH },
	{ "weapon 10",                 "weapon 10",             "Weapons",     UI_BIND_BOTH },
	{ "weapon 11",                 "weapon 11",             "Weapons",     UI_BIND_BOTH },
	{ "weapon 12",                 "weapon 12",             "Weapons",     UI_BIND_BOTH },
	{ "weapon 13",                 "weapon 13",             "Weapons",     UI_BIND_BOTH },
	{ "invnext",                   "next item",             "Inventory",   UI_BIND_BOTH },
	{ "invprev",                   "previous item",         "Inventory",   UI_BIND_BOTH },
	{ "invuse",                    "use item",              "Inventory",   UI_BIND_BOTH },
	{ "use_bacta",                 "bacta canister",        "Inventory",   UI_BIND_BOTH },
	{ "use_electrobinoculars",     "binoculars",            "Inventory",   UI_BIND_BOTH },
	{ "use_lightamp_goggles",      "night vision",          "Inventory",   UI_BIND_BOTH },
	{ "use_seeker",                "seeker drone",          "Inventory",   UI_BIND_BOTH },
	{ "use_sentry",                "sentry gun",            "Inventory",   UI_BIND_BOTH },
	{ "datapad",                   "datapad",               "Game",        UI_BIND_BOTH },
	{ "cg_thirdperson !",          "third person",          "Game",        UI_BIND_BOTH },
	{ "exitview",                  "exit view",             "Game",        UI_BIND_BOTH },
	{ "taunt",                     "taunt",                 "Game",        UI_BIND_BOTH },
	{ "save quick",                "quick save",            "Game",        UI_BIND_ACADEMY },
	{ "load quick",                "quick load",            "Game",        UI_BIND_ACADEMY },
	{ "save quik*",                "quick save",            "Game",        UI_BIND_OUTCAST },
	{ "load quik",                 "quick load",            "Game",        UI_BIND_OUTCAST },
	{ "uimenu ingamesavemenu",     "save game",             "Game",        UI_BIND_BOTH },
	{ "uimenu ingameloadmenu",     "load game",             "Game",        UI_BIND_BOTH },
};


static qboolean UI_BindInGame( const uiBind_t *bind )
{
	const int game = Com_IsOutcast() ? UI_BIND_OUTCAST : UI_BIND_ACADEMY;

	return ( bind->games & game ) ? qtrue : qfalse;
}


int UI_BindCount( void )
{
	int n = 0;

	for ( size_t i = 0; i < ARRAY_LEN( ui_binds ); i++ ) {
		if ( UI_BindInGame( &ui_binds[i] ) ) {
			n++;
		}
	}

	return n;
}


const uiBind_t *UI_BindAt( int index )
{
	int n = 0;

	for ( size_t i = 0; i < ARRAY_LEN( ui_binds ); i++ ) {
		if ( !UI_BindInGame( &ui_binds[i] ) ) {
			continue;
		}

		if ( n == index ) {
			return &ui_binds[i];
		}

		n++;
	}

	return NULL;
}


/*
=================
UI_BindKeyName

The key a command's label is looked up by, from the command itself.

Everything that is not a letter or a digit becomes an underscore and the whole
thing is upper case, so "weapon 3" is DF3_BIND_WEAPON_3 and "save quik*" is
DF3_BIND_SAVE_QUIK. The asterisk vanishing is deliberate: the two games spell
the same action differently and a translator should not have to know that.
=================
*/
static const char *UI_BindKeyName( const uiBind_t *bind )
{
	static char	key[128];
	int			out = 0;

	Q_strncpyz( key, "DF3_BIND_", sizeof( key ) );
	out = (int)strlen( key );

	for ( const char *in = bind->command; *in && out < (int)sizeof( key ) - 1; in++ ) {
		if ( ( *in >= 'a' && *in <= 'z' ) || ( *in >= 'A' && *in <= 'Z' ) ||
				( *in >= '0' && *in <= '9' ) ) {
			key[out++] = toupper( *in );
		} else if ( out > 0 && key[out - 1] != '_' ) {
			key[out++] = '_';
		}
	}

	// A trailing underscore is what "save quik*" would leave, and it would make
	// the key differ from the same action's key in the other game by one
	// character nobody can see.
	while ( out > 0 && key[out - 1] == '_' ) {
		out--;
	}

	key[out] = '\0';

	return key;
}


const char *UI_BindLabel( const uiBind_t *bind )
{
	const char *key;

	if ( !bind ) {
		return "";
	}

	key = UI_BindKeyName( bind );

	return SE_HasString( key ) ? SE_GetString( key ) : bind->label;
}


/*
=================
UI_BindKeys

Which keys a command answers to, as names, in one string.

TWO AT MOST, and that is the old interface's number rather than a limit of
anything: a person binds a key and a mouse button to the same action and stops.
A command with more than two keys shows the first two, which is what the screen
that replaced it did.
=================
*/
void UI_BindKeys( const uiBind_t *bind, char *out, int size )
{
	int found = 0;

	if ( !out || size < 1 ) {
		return;
	}

	out[0] = '\0';

	if ( !bind ) {
		return;
	}

	for ( int key = 0; key < MAX_KEYS && found < 2; key++ ) {
		const char *binding = Key_GetBinding( key );

		if ( !binding || !binding[0] || Q_stricmp( binding, bind->command ) != 0 ) {
			continue;
		}

		if ( found ) {
			Q_strcat( out, size, ", " );
		}

		Q_strcat( out, size, Key_KeynumToString( key ) );
		found++;
	}
}


/*
=================
UI_BindSet

Give a key to a command, and take it from whatever had it.

A KEY DOES ONE THING. Binding without unbinding is how a config ends up with the
same key firing two commands, which is not a state anybody chose and not one the
screen can show: the row that lost the key still lists it.

Escape is refused, and it is the only one. It is how a person leaves the screen
they are standing on, and a screen that can eat its own way out is a screen
somebody has to edit a config file to escape from.
=================
*/
qboolean UI_BindSet( const uiBind_t *bind, int key )
{
	if ( !bind || key <= 0 || key >= MAX_KEYS ) {
		return qfalse;
	}

	if ( key == A_ESCAPE ) {
		return qfalse;
	}

	// Whatever this key used to do, it stops doing.
	Key_SetBinding( key, bind->command );

	Com_Printf( "bind: %s -> %s\n", Key_KeynumToString( key ), bind->command );

	return qtrue;
}


void UI_BindClear( const uiBind_t *bind )
{
	if ( !bind ) {
		return;
	}

	for ( int key = 0; key < MAX_KEYS; key++ ) {
		const char *binding = Key_GetBinding( key );

		if ( binding && binding[0] && Q_stricmp( binding, bind->command ) == 0 ) {
			Key_SetBinding( key, "" );
		}
	}

	Com_Printf( "bind: %s -> nothing\n", bind->command );
}


int UI_BindGroupCount( void )
{
	int			n = 0;
	const char	*last = NULL;

	for ( int i = 0; i < UI_BindCount(); i++ ) {
		const uiBind_t *bind = UI_BindAt( i );

		if ( !last || strcmp( last, bind->group ) != 0 ) {
			last = bind->group;
			n++;
		}
	}

	return n;
}


const char *UI_BindGroupAt( int index )
{
	int			n = 0;
	const char	*last = NULL;

	for ( int i = 0; i < UI_BindCount(); i++ ) {
		const uiBind_t *bind = UI_BindAt( i );

		if ( !last || strcmp( last, bind->group ) != 0 ) {
			last = bind->group;

			if ( n == index ) {
				return last;
			}

			n++;
		}
	}

	return NULL;
}


int UI_BindGroupOf( const uiBind_t *bind )
{
	int			n = -1;
	const char	*last = NULL;

	if ( !bind ) {
		return -1;
	}

	for ( int i = 0; i < UI_BindCount(); i++ ) {
		const uiBind_t *at = UI_BindAt( i );

		if ( !last || strcmp( last, at->group ) != 0 ) {
			last = at->group;
			n++;
		}

		if ( at == bind ) {
			return n;
		}
	}

	return -1;
}
