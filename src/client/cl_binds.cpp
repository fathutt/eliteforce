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
#include "keycodes.h"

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
	{ "+forward",                    "forward",               "Movement",    UI_BIND_BOTH,      "w",             "UPARROW" },
	{ "+back",                       "back",                  "Movement",    UI_BIND_BOTH,      "s",             "DOWNARROW" },
	{ "+moveleft",                   "step left",             "Movement",    UI_BIND_BOTH,      "a",             nullptr },
	{ "+moveright",                  "step right",            "Movement",    UI_BIND_BOTH,      "d",             nullptr },
	{ "+left",                       "turn left",             "Movement",    UI_BIND_BOTH,      "LEFTARROW",     nullptr },
	{ "+right",                      "turn right",            "Movement",    UI_BIND_BOTH,      "RIGHTARROW",    nullptr },
	{ "+moveup",                     "jump",                  "Movement",    UI_BIND_BOTH,      "SPACE",         nullptr },
	{ "+movedown",                   "crouch",                "Movement",    UI_BIND_BOTH,      "c",             nullptr },
	{ "+speed",                      "walk",                  "Movement",    UI_BIND_BOTH,      "SHIFT",         nullptr },
	{ "+strafe",                     "strafe",                "Movement",    UI_BIND_BOTH,      "v",             nullptr },
	{ "+mlook",                      "mouse look",            "Movement",    UI_BIND_BOTH,      "/",             nullptr },
	{ "+lookup",                     "look up",               "Movement",    UI_BIND_BOTH,      "PGUP",          nullptr },
	{ "+lookdown",                   "look down",             "Movement",    UI_BIND_BOTH,      "PGDN",          nullptr },
	{ "centerview",                  "centre view",           "Movement",    UI_BIND_BOTH,      "END",           nullptr },
	{ "+attack",                     "attack",                "Attack",      UI_BIND_BOTH,      "MOUSE1",        nullptr },
	{ "+altattack",                  "alternate attack",      "Attack",      UI_BIND_BOTH,      "MOUSE2",        "ALT" },
	{ "saberAttackCycle",            "saber style",           "Attack",      UI_BIND_BOTH,      "l",             nullptr },
	{ "+use",                        "use",                   "Attack",      UI_BIND_BOTH,      "e",             "CTRL" },
	{ "zoom",                        "zoom",                  "Attack",      UI_BIND_BOTH,      "g",             "MOUSE3" },
	{ "+useforce",                   "use the Force",         "Force",       UI_BIND_BOTH,      "f",             nullptr },
	{ "forcenext",                   "next power",            "Force",       UI_BIND_BOTH,      "x",             nullptr },
	{ "forceprev",                   "previous power",        "Force",       UI_BIND_BOTH,      "z",             nullptr },
	{ "force_heal",                  "heal",                  "Force",       UI_BIND_BOTH,      "F5",            nullptr },
	{ "force_speed",                 "speed",                 "Force",       UI_BIND_BOTH,      "F3",            nullptr },
	{ "force_pull",                  "pull",                  "Force",       UI_BIND_BOTH,      "F2",            nullptr },
	{ "force_throw",                 "push",                  "Force",       UI_BIND_BOTH,      "F1",            nullptr },
	{ "force_distract",              "mind trick",            "Force",       UI_BIND_BOTH,      "F4",            nullptr },
	{ "+force_grip",                 "grip",                  "Force",       UI_BIND_BOTH,      "F6",            nullptr },
	{ "+force_lightning",            "lightning",             "Force",       UI_BIND_BOTH,      "F7",            nullptr },
	{ "+force_drain",                "drain",                 "Force",       UI_BIND_ACADEMY,   "F8",            nullptr },
	{ "force_absorb",                "absorb",                "Force",       UI_BIND_ACADEMY,   nullptr,            nullptr },
	{ "force_protect",               "protect",               "Force",       UI_BIND_ACADEMY,   nullptr,            nullptr },
	{ "force_rage",                  "rage",                  "Force",       UI_BIND_ACADEMY,   nullptr,            nullptr },
	{ "force_sight",                 "sight",                 "Force",       UI_BIND_ACADEMY,   nullptr,            nullptr },
	{ "weapnext",                    "next weapon",           "Weapons",     UI_BIND_BOTH,      "r",             "MWHEELDOWN" },
	{ "weapprev",                    "previous weapon",       "Weapons",     UI_BIND_BOTH,      "q",             "MWHEELUP" },
	{ "weapon 0",                    "weapon 0",              "Weapons",     UI_BIND_BOTH,      "-",             nullptr },
	{ "weapon 1",                    "weapon 1",              "Weapons",     UI_BIND_BOTH,      "1",             nullptr },
	{ "weapon 2",                    "weapon 2",              "Weapons",     UI_BIND_BOTH,      "2",             nullptr },
	{ "weapon 3",                    "weapon 3",              "Weapons",     UI_BIND_BOTH,      "3",             nullptr },
	{ "weapon 4",                    "weapon 4",              "Weapons",     UI_BIND_BOTH,      "4",             nullptr },
	{ "weapon 5",                    "weapon 5",              "Weapons",     UI_BIND_BOTH,      "5",             nullptr },
	{ "weapon 6",                    "weapon 6",              "Weapons",     UI_BIND_BOTH,      "6",             nullptr },
	{ "weapon 7",                    "weapon 7",              "Weapons",     UI_BIND_BOTH,      "7",             nullptr },
	{ "weapon 8",                    "weapon 8",              "Weapons",     UI_BIND_BOTH,      "8",             nullptr },
	{ "weapon 9",                    "weapon 9",              "Weapons",     UI_BIND_BOTH,      "9",             nullptr },
	{ "weapon 10",                   "weapon 10",             "Weapons",     UI_BIND_BOTH,      "0",             nullptr },
	{ "weapon 11",                   "weapon 11",             "Weapons",     UI_BIND_BOTH,      nullptr,            nullptr },
	{ "weapon 12",                   "weapon 12",             "Weapons",     UI_BIND_BOTH,      nullptr,            nullptr },
	{ "weapon 13",                   "weapon 13",             "Weapons",     UI_BIND_BOTH,      nullptr,            nullptr },
	{ "invnext",                     "next item",             "Inventory",   UI_BIND_BOTH,      "]",             nullptr },
	{ "invprev",                     "previous item",         "Inventory",   UI_BIND_BOTH,      "[",             nullptr },
	{ "invuse",                      "use item",              "Inventory",   UI_BIND_BOTH,      "ENTER",         nullptr },
	{ "use_bacta",                   "bacta canister",        "Inventory",   UI_BIND_BOTH,      "b",             nullptr },
	{ "use_electrobinoculars",       "binoculars",            "Inventory",   UI_BIND_BOTH,      nullptr,            nullptr },
	{ "use_lightamp_goggles",        "night vision",          "Inventory",   UI_BIND_BOTH,      "KP_LEFTARROW",  nullptr },
	{ "use_seeker",                  "seeker drone",          "Inventory",   UI_BIND_BOTH,      "KP_PGDN",       nullptr },
	{ "use_sentry",                  "sentry gun",            "Inventory",   UI_BIND_BOTH,      "KP_5",          nullptr },
	{ "datapad",                     "datapad",               "Game",        UI_BIND_BOTH,      "TAB",           "m" },
	{ "cg_thirdperson !",            "third person",          "Game",        UI_BIND_BOTH,      "p",             nullptr },
	{ "exitview",                    "exit view",             "Game",        UI_BIND_BOTH,      nullptr,            nullptr },
	{ "taunt",                       "taunt",                 "Game",        UI_BIND_BOTH,      nullptr,            nullptr },
	{ "save quick",                  "quick save",            "Game",        UI_BIND_ACADEMY,   "F12",           nullptr },
	{ "load quick",                  "quick load",            "Game",        UI_BIND_ACADEMY,   "F9",            nullptr },
	{ "save quik*",                  "quick save",            "Game",        UI_BIND_OUTCAST,   "F12",           nullptr },
	{ "load quik",                   "quick load",            "Game",        UI_BIND_OUTCAST,   "F9",            nullptr },
	{ "uimenu ingamesavemenu",       "save game",             "Game",        UI_BIND_BOTH,      "F11",           nullptr },
	{ "uimenu ingameloadmenu",       "load game",             "Game",        UI_BIND_BOTH,      "F10",           nullptr },
};


static qboolean UI_BindInGame( const uiBind_t *bind )
{
	const df3GameDesc_t *desc = DF3_GameDesc();
	const int game = ( desc && desc->loaded && desc->legacyBinds ) ? UI_BIND_OUTCAST : UI_BIND_ACADEMY;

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


/*
=================
UI_BindApplyDefaults

The table's own keys, for a profile that has none.

WHY THIS EXISTS AT ALL, and it replaces a file rather than adding to one. The
defaults used to live in default.cfg, a text file inside a retail pak, exec'd
before the user's config. Two things were wrong with that and only one of them
was obvious.

The obvious one: AST-27 made default.cfg optional so that a folder with our own
data and no twenty-year-old installation would start - and it does start, with
not one key bound to anything. A game nobody can walk in is not a game that
starts.

The other one: the layout is a DECISION OF THIS PROJECT, and it was living in
data we do not ship and cannot change. Settings never worked that way - every
cvar's default is its third column where the cvar is declared, and the user's
config is a sparse overlay of what he has touched. Bindings were the exception
for no reason except that Quake did it that way in 1996, when shipping the
layout as text let a modder change it without a compiler.

Owner's decision of 14 September: no looking back at mods and no config
versioning. The file goes, the table stays here.

WHAT STILL WINS OVER THIS. The user's config, which Com_ExecuteCfg runs next and
which begins with unbindall before listing everything it knows - so a person who
has ever changed a binding gets his own layout entire, and this function's work
is thrown away before he sees it. That is the intended order and it is why a
changed default does not reach an existing profile.
=================
*/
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
