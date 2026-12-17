/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// What a player may bind a key to.

#pragma once

// Which games offer a binding. Most are in both; the Force powers Academy added
// are not in Outcast, and Outcast's two quick-save spellings are not in Academy.
#define UI_BIND_ACADEMY		1
#define UI_BIND_OUTCAST		2
#define UI_BIND_BOTH		( UI_BIND_ACADEMY | UI_BIND_OUTCAST )

typedef struct {
	const char	*command;	// exactly what goes in the config file
	const char	*label;		// what a person reads instead; the English fallback
	const char	*group;		// the heading it sits under
	int			games;		// UI_BIND_*

	// The keys this command starts with on a profile that has none. Two of
	// them, because two is what the screen shows and what a person uses - a
	// key and a mouse button for the same thing. NULL for neither.
	const char	*key1;
	const char	*key2;
} uiBind_t;

// The list, filtered to the game that is running. The count and the order are
// therefore not constants: ask.
int					UI_BindCount( void );
const uiBind_t		*UI_BindAt( int index );

// The label, translated, by a key derived from the COMMAND rather than written
// beside it - the same argument as for settings. A key column is a second thing
// to keep in step with the first, and the command is already unique.
//
//     "+moveup"          DF3_BIND_MOVEUP
//     "weapon 3"         DF3_BIND_WEAPON_3
//     "save quik*"       DF3_BIND_SAVE_QUIK
const char			*UI_BindLabel( const uiBind_t *bind );

// The keys bound to a command, as names, or an empty string. Two of them,
// because that is how many the old interface showed and how many a person
// actually uses - a mouse button and a key for the same thing.
void				UI_BindKeys( const uiBind_t *bind, char *out, int size );

// Bind a key to a command, replacing whatever the command had. Returns false
// when the key is one that cannot be given away.
qboolean			UI_BindSet( const uiBind_t *bind, int key );

// Take every key away from a command.
void				UI_BindClear( const uiBind_t *bind );

// Put the table's own keys on, for a profile that has none of its own. Called
// where "exec default.cfg" used to be, and the user's config - which begins
// with unbindall and then lists everything - still runs after it and still
// wins, so a person who has ever changed a binding is untouched by this.
void				UI_BindApplyDefaults( void );

// The groups, in the order the table names them, without repeats.
int					UI_BindGroupCount( void );
const char			*UI_BindGroupAt( int index );
int					UI_BindGroupOf( const uiBind_t *bind );
