/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// The settings a screen can offer, as data.

typedef struct {
	const char	*cvar;
	const char	*label;			// what a person reads instead of the cvar name

	// Space separated and cycled in order. NULL means the setting is not a
	// cycle and some other control drives it - the debug view is a range of
	// twenty-three and gets steppers.
	const char	*values;

	// One name per value, in the same order and space separated. A setting with
	// no names shows its raw value, which is right for a debug control and
	// wrong for anything a player is meant to understand.
	const char	*valueLabels;

	// Which heading the setting sits under on a screen that has headings. The
	// inspector ignores it: a panel of twelve rows read at a glance is worse
	// with headings in it, not better.
	const char	*group;

	qboolean	latched;		// needs vid_restart before it means anything
} uiOption_t;

// WHICH LIST. Two screens, two audiences, and until now one table between them.
typedef enum {
	UI_SET_SETTINGS = 0,	// the settings screen
	UI_SET_DEBUG,			// the console's side panel
	UI_SET_COUNT
} uiOptionSet_t;

int					UI_OptionCount( uiOptionSet_t set );
const uiOption_t	*UI_OptionAt( uiOptionSet_t set, int index );

// CAN THIS ROW DO ANYTHING RIGHT NOW, and it is DERIVED rather than declared -
// the same reasoning as UI_OptionControl below.
qboolean			UI_OptionLocked( const uiOption_t *opt );

// WHAT KIND OF CONTROL A SETTING WANTS, and it is DERIVED rather than declared.
typedef enum {
	UI_CONTROL_RANGE,
	UI_CONTROL_TOGGLE,
	UI_CONTROL_STEPPER,
	UI_CONTROL_LIST
} uiControl_t;

uiControl_t			UI_OptionControl( const uiOption_t *opt );

// How many values a setting has, and which one it is on. -1 for a value that is
// not in the list at all, which happens the moment somebody types one into the
// console - and which a control has to survive rather than treat as zero.
int					UI_OptionValueCount( const uiOption_t *opt );
int					UI_OptionValueIndex( const uiOption_t *opt );
qboolean			UI_OptionValueAt( const uiOption_t *opt, int index, char *out, int size );
qboolean			UI_OptionValueMatches( const char *a, const char *b );

// One step along the list, CLAMPED, in the direction given. Returns whether
// anything moved, so a control can say it is at the end rather than looking
// broken.
qboolean			UI_OptionStep( const uiOption_t *opt, int direction );
qboolean			UI_OptionSetIndex( const uiOption_t *opt, int index );

// Pending latched changes made through the settings menu (needs vid_restart).
qboolean			UI_OptionNeedsRestart( void );
void				UI_OptionClearRestart( void );
void				UI_OptionsResetDynamic( void );

// THE SAME THREE THINGS, TRANSLATED.
const char			*UI_OptionLabel( const uiOption_t *opt );
const char			*UI_GroupLabel( const char *group );

// The name of a setting's current value, or the value itself when the setting
// has no names for its values.
const char			*UI_OptionValueLabel( const uiOption_t *opt );
const char			*UI_OptionValueLabelAt( const uiOption_t *opt, int index );

// UI-05: Compute effective horizontal FOV given base 4:3 FOV and viewport size.
float				UI_CalcEffectiveFov( float baseFov, int vidW, int vidH, qboolean aspectAdjust );

// The next value in the list, wrapping, applied and announced.
void				UI_OptionCycle( const uiOption_t *opt );

// The groups, in the order the table names them, without repeats.
//
// A panel of a dozen rows was read at a glance and did not need them. A panel
// that is going to carry every setting this engine has does: the groups are
// already in the table, one per row, and a tab strip is that column read the
// other way up.
int					UI_GroupCount( uiOptionSet_t set );
const char			*UI_GroupAt( uiOptionSet_t set, int index );
int					UI_GroupOf( uiOptionSet_t set, const uiOption_t *opt );
