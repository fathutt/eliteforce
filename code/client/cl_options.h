/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// The settings a screen can offer, as data.
//
// This started inside the inspector panel, as a table of a dozen cvars the
// panel could cycle. It is here because a second screen wants the same list and
// a list that exists twice is a list that disagrees with itself the first time
// a setting is added - and because the shape it had already grown was the shape
// the settings screen needed anyway.
//
// What is code and what is asset is the same split as before. WHICH cvars a
// build offers, what values each takes and what those values are called is
// code: it changes when the renderer changes. How a row LOOKS is style, and
// style is what a document is for. So this describes and the document decorates.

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

int					UI_OptionCount( void );
const uiOption_t	*UI_OptionAt( int index );

// WHAT KIND OF CONTROL A SETTING WANTS, and it is DERIVED rather than declared.
//
// A column saying "this one is a toggle" would be a second thing to keep in
// step with the values beside it, and it would be wrong the first time somebody
// added a third value to a setting that had two. The values already say it:
//
//     no values          a range, and the control is a pair of steppers
//     exactly 0 and 1    a toggle
//     up to five         a stepper: an arrow, the value, an arrow
//     more than five     a list that opens
//
// WRAPPING IS THE PART THAT MATTERS. A toggle flips, because with two values
// there is no extent to hide. Everything else CLAMPS at the ends, and that is
// the fix for a complaint that reads as a sorting bug: a control that wraps
// gives no way to tell how many values there are or which way is forward, so
// "patch detail runs backwards" was never about the order.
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

// One step along the list, CLAMPED, in the direction given. Returns whether
// anything moved, so a control can say it is at the end rather than looking
// broken.
qboolean			UI_OptionStep( const uiOption_t *opt, int direction );

// THE SAME THREE THINGS, TRANSLATED.
//
// The literals in the table are English and stay there, because they are the
// fallback: a screen whose string files are missing has to read in English
// rather than go blank. "Not translated" and "broken" looking the same is the
// defect this whole area keeps producing.
//
// The key is DERIVED from the cvar name rather than written next to the label,
// and that is the point of doing it this way. A key column is a second thing to
// keep in step with the first, and check_cvars already guarantees the cvar name
// is unique and means one thing - so the name a translator writes against is
// the name the setting has:
//
//     JKX_OPT_R_SHADOWMAP        the label
//     JKX_OPT_R_SHADOWMAP_1      the name of its second value
//     JKX_GROUP_LIGHTING         the heading and the tab
const char			*UI_OptionLabel( const uiOption_t *opt );
const char			*UI_GroupLabel( const char *group );

// The name of a setting's current value, or the value itself when the setting
// has no names for its values.
const char			*UI_OptionValueLabel( const uiOption_t *opt );

// The next value in the list, wrapping, applied and announced.
void				UI_OptionCycle( const uiOption_t *opt );

// The groups, in the order the table names them, without repeats.
//
// A panel of a dozen rows was read at a glance and did not need them. A panel
// that is going to carry every setting this engine has does: the groups are
// already in the table, one per row, and a tab strip is that column read the
// other way up.
int					UI_GroupCount( void );
const char			*UI_GroupAt( int index );
int					UI_GroupOf( const uiOption_t *opt );
