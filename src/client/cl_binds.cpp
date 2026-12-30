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
#include "core/game_desc.h"
#include "core/keycodes.h"

// The key table lives in cl_keys.cpp and its header has no include guard, so it
// is declared rather than included: including it twice in one translation unit
// redefines every type in it.
int		Key_StringToKeynum( char *str );
void		Key_SetBinding( int keynum, const char *binding );
const char	*Key_GetBinding( int keynum );
#include "../core/stringed_ingame.h"

// The list. Order is the order a screen shows them in, and the groups are
// contiguous rather than sorted at display time - a table that reads top to
// bottom the way the screen does is a table whose mistakes are visible in it.
// Defaults follow DF-Shared-Default-Controls.md (UI-91).
static const uiBind_t ui_binds[] = {
	{ "+forward",                    "forward",               "Movement",    "w",             nullptr },
	{ "+back",                       "back",                  "Movement",    "s",             nullptr },
	{ "+moveleft",                   "step left",             "Movement",    "a",             nullptr },
	{ "+moveright",                  "step right",            "Movement",    "d",             nullptr },
	{ "+left",                       "turn left",             "Movement",    nullptr,         nullptr },
	{ "+right",                      "turn right",            "Movement",    nullptr,         nullptr },
	{ "+moveup",                     "jump",                  "Movement",    "SPACE",         nullptr },
	{ "+movedown",                   "crouch",                "Movement",    "CTRL",          nullptr },
	{ "+speed",                      "sprint",                "Movement",    "SHIFT",         nullptr },
	{ "+strafe",                     "strafe",                "Movement",    nullptr,         nullptr },
	{ "+mlook",                      "mouse look",            "Movement",    nullptr,         nullptr },
	{ "+lookup",                     "look up",               "Movement",    nullptr,         nullptr },
	{ "+lookdown",                   "look down",             "Movement",    nullptr,         nullptr },
	{ "centerview",                  "centre view",           "Movement",    nullptr,         nullptr },
	{ "+attack",                     "primary fire",          "Combat",      "MOUSE1",        nullptr },
	{ "+altattack",                  "alternate fire",        "Combat",      "MOUSE2",        nullptr },
	{ "+use",                        "use / interact",        "Combat",      "f",             "e" },
	{ "reload",                      "reload weapon",         "Combat",      "r",             nullptr },
	{ "bash",                        "Melee / Bash",          "Combat",      "c",             "MOUSE4" },
	{ "holster",                     "holster weapon",        "Combat",      "h",             nullptr },
	{ "zoom",                        "zoom",                  "Combat",      "g",             "MOUSE3" },
	{ "+weaponwheel",                "weapon wheel",          "Weapons",     "q",             nullptr },
	{ "weapnext",                    "next weapon",           "Weapons",     "MWHEELDOWN",    "]" },
	{ "weapprev",                    "previous weapon",       "Weapons",     "MWHEELUP",      "[" },
	{ "weapon 1",                    "phaser",                "Weapons",     "1",             nullptr },
	{ "weapon 2",                    "tricorder",             "Weapons",     "2",             nullptr },
	{ "weapon 3",                    "compression rifle",     "Weapons",     "3",             nullptr },
	{ "weapon 4",                    "i-mod",                 "Weapons",     "4",             nullptr },
	{ "weapon 5",                    "assault rifle",         "Weapons",     "5",             nullptr },
	{ "weapon 6",                    "sniper rifle",          "Weapons",     "6",             nullptr },
	{ "weapon 7",                    "tetryon gatling",       "Weapons",     "7",             nullptr },
	{ "weapon 8",                    "photon burst",          "Weapons",     "8",             nullptr },
	{ "weapon 9",                    "radiation gun",         "Weapons",     "9",             nullptr },
	{ "weapon 0",                    "heavy weapon",          "Weapons",     "0",             nullptr },
	{ "tricorder",                   "equip tricorder",       "Equipment",   "x",             nullptr },
	{ "nightvision",                 "night vision / scan",   "Equipment",   "n",             nullptr },
	{ "skipcinematic",               "skip cinematic",        "Game",        "ENTER",         nullptr },
	{ "datapad",                     "mission objectives",    "Game",        "TAB",           "m" },
	{ "cg_thirdperson !",            "third person",          "Game",        "p",             nullptr },
	{ "save quick",                  "quick save",            "Game",        "F5",            nullptr },
	{ "load quick",                  "quick load",            "Game",        "F9",            nullptr },
	{ "uimenu ingamesavemenu",       "save game",             "Game",        "F11",           nullptr },
	{ "uimenu ingameloadmenu",       "load game",             "Game",        "F10",           nullptr },
	{ "maglock",                     "toggle mag-boots",      "Tactical",    "b",             nullptr },
	{ "phaser_mode",                 "cycle phaser mode",     "Tactical",    "t",             nullptr },
	{ "remodulate",                  "remodulate frequency",  "Tactical",    "z",             nullptr },
	{ "squad_context",               "squad context order",   "Tactical",    "v",             nullptr },
	{ "squad_formup",                "squad form up",         "Tactical",    "F1",            nullptr },
	{ "squad_search",                "squad search",          "Tactical",    "F2",            nullptr },
	{ "squad_secure",                "squad secure",          "Tactical",    "F3",            nullptr },
	{ "squad_recall",                "squad recall",          "Tactical",    "F4",            nullptr },
};


static qboolean UI_BindInGame( const uiBind_t *bind )
{
	(void)bind;
	return qtrue;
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

	return nullptr;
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


// UI_BindSet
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
	const char	*last = nullptr;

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
	const char	*last = nullptr;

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

	return nullptr;
}


int UI_BindGroupOf( const uiBind_t *bind )
{
	int			n = -1;
	const char	*last = nullptr;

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


// UI_BindApplyDefaults
void UI_BindApplyDefaults( void )
{
	for ( size_t i = 0; i < ARRAY_LEN( ui_binds ); i++ ) {
		const uiBind_t *bind = &ui_binds[i];

		if ( !UI_BindInGame( bind ) ) {
			continue;
		}

		const char *wanted[2] = { bind->key1, bind->key2 };

		for ( int which = 0; which < 2; which++ ) {
			if ( !wanted[which] || !wanted[which][0] ) {
				continue;
			}

			const int key = Key_StringToKeynum( (char *)wanted[which] );

			if ( key < 0 || key >= MAX_KEYS ) {
				// A name this build has no key for. Worth a line rather than a
				// silent skip: it means the table and the key names have drifted.
				Com_Printf( S_COLOR_YELLOW "bind defaults: no key named \"%s\" (for %s)\n",
					wanted[which], bind->command );
				continue;
			}

			Key_SetBinding( key, bind->command );
		}
	}
}
