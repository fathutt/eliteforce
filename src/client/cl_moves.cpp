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
#include "cl_moves.h"
#include "engine/api/anim_names.h"

/*
=================
THE ANIMATION READER.

An animation NAME means nothing to the renderer: what it wants is a frame range
and a speed, and those are in the character's own animation.cfg. The old
interface read it for itself rather than asking the client game, because it
could be on screen with no game module loaded at all - a menu is reachable from
the front end - and that is still true of every screen here.

Kept per skeleton and not per model. Every humanoid in the game shares
models/players/_humanoid, so the file is read once and answers for all of them;
a cinematic skeleton is a second entry and there are never many.

The reader is the old one, moved. Two things changed on the way and both are
about saying something rather than doing something: a file too long was a fatal
error with a message about a buffer, and an animation number past the end of the
table was a fatal error that could not happen - both now say what they are and
carry on with what they have, because a menu is not the place to end a session
over a mod's animation.cfg.
=================
*/
#define CL_MAX_ANIMATIONS	2048
#define CL_MAX_ANIM_FILES	4

typedef struct {
	char			filename[MAX_QPATH];
	clAnimation_t	animations[CL_MAX_ANIMATIONS];
} clAnimFileSet_t;

static clAnimFileSet_t	cl_animFileSets[CL_MAX_ANIM_FILES];
static int				cl_animFileSetCount;

static qboolean CL_ParseAnimationFile( const char *filename,
	clAnimation_t *animations )
{
	char	text[80000];
	int		i;

	const int len = re.GetAnimationCFG( filename, text, sizeof( text ) );

	if ( len <= 0 ) {
		return qfalse;
	}

	if ( len >= (int)sizeof( text ) - 1 ) {
		Com_Printf( S_COLOR_YELLOW "moves: %s is %i bytes and the reader holds "
			"%i, so the end of it is not being read\n", filename, len,
			(int)sizeof( text ) - 1 );
	}

	for ( i = 0; i < CL_MAX_ANIMATIONS; i++ ) {
		animations[i].firstFrame = 0;
		animations[i].numFrames = 0;
		animations[i].loopFrames = -1;
		animations[i].frameLerp = 100;
	}

	const char *p = text;

	COM_BeginParseSession();

	while ( 1 ) {
		const char *token = COM_Parse( &p );

		if ( !token || !token[0] ) {
			break;
		}

		const int animNum = GetIDForString( Anim_Table(), token );

		if ( animNum == -1 || animNum >= CL_MAX_ANIMATIONS ) {
			// A name this build does not know, or one past the end of the
			// table. Neither is worth ending a session over - it is somebody
			// else's animation.cfg - so the line is skipped and the rest of the
			// file is still read.
			if ( animNum >= CL_MAX_ANIMATIONS ) {
				Com_Printf( S_COLOR_YELLOW "moves: %s is animation %i and the "
					"table holds %i\n", token, animNum, CL_MAX_ANIMATIONS );
			}

			while ( token[0] ) {
				token = COM_ParseExt( &p, qfalse );
			}
			continue;
		}

		token = COM_Parse( &p );
		if ( !token ) {
			break;
		}
		animations[animNum].firstFrame = atoi( token );

		token = COM_Parse( &p );
		if ( !token ) {
			break;
		}
		animations[animNum].numFrames = atoi( token );

		token = COM_Parse( &p );
		if ( !token ) {
			break;
		}
		animations[animNum].loopFrames = atoi( token );

		token = COM_Parse( &p );
		if ( !token ) {
			break;
		}

		float fps = Q_atof( token );

		if ( fps == 0.0f ) {
			fps = 1.0f;	// no divide by zero
		}

		animations[animNum].frameLerp = ( fps < 0.0f )
			? (int)floor( 1000.0f / fps )
			: (int)ceil( 1000.0f / fps );
	}

	COM_EndParseSession();

	return qtrue;
}

// The set for a skeleton, read once. Minus one when the file is not there.
static int CL_AnimFileSet( const char *glaName )
{
	char	stripped[MAX_QPATH];
	char	filename[MAX_QPATH];
	int		i;

	if ( !glaName || !glaName[0] ) {
		return -1;
	}

	Q_strncpyz( stripped, glaName, sizeof( stripped ) );

	char *slash = strrchr( stripped, '/' );

	if ( slash ) {
		*slash = '\0';
	}

	for ( i = 0; i < cl_animFileSetCount; i++ ) {
		if ( !Q_stricmp( cl_animFileSets[i].filename, stripped ) ) {
			return i;
		}
	}

	if ( cl_animFileSetCount == CL_MAX_ANIM_FILES ) {
		// Full. Said once and answered with a miss, because a menu that ends
		// the session because a fifth skeleton was previewed is worse than a
		// preview that stands still.
		static qboolean said = qfalse;

		if ( !said ) {
			said = qtrue;
			Com_Printf( S_COLOR_YELLOW "moves: %i animation sets is all there "
				"is room for, and %s is one more\n", CL_MAX_ANIM_FILES,
				stripped );
		}
		return -1;
	}

	Com_sprintf( filename, sizeof( filename ), "%s/animation.cfg", stripped );

	if ( !CL_ParseAnimationFile( filename,
			cl_animFileSets[cl_animFileSetCount].animations ) ) {
		return -1;
	}

	Q_strncpyz( cl_animFileSets[cl_animFileSetCount].filename, stripped,
		sizeof( cl_animFileSets[0].filename ) );

	return cl_animFileSetCount++;
}

qboolean CL_AnimForName( const char *glaName, const char *animName,
	clAnimation_t *out )
{
	if ( !out || !animName || !animName[0] ) {
		return qfalse;
	}

	const int set = CL_AnimFileSet( glaName );

	if ( set < 0 ) {
		return qfalse;
	}

	const int animNum = GetIDForString( Anim_Table(), animName );

	if ( animNum < 0 || animNum >= CL_MAX_ANIMATIONS ) {
		return qfalse;
	}

	const clAnimation_t *anim = &cl_animFileSets[set].animations[animNum];

	// A NAME THE TABLE KNOWS AND THE FILE DOES NOT is the case that matters
	// here: every entry starts at nought frames, so this is the difference
	// between "the skeleton has this move" and "the enum has this name".
	if ( anim->numFrames <= 0 ) {
		return qfalse;
	}

	*out = *anim;

	return qtrue;
}

/*
=================
THE MOVES, as they were.

Hard-coded in ui_main.cpp with a comment from 2003 saying it should be
externalised one day. It still is not, and moving it without changing it is the
whole point of this file: the arrangement of the screen is a decision to make
later, and a table that changed on the way would make the two changes
indistinguishable.

What was dropped: the sound column. Each entry named one of three sounds to play
with the animation - a jump, a roll, a sabre - and the screen played it through
the interface's own asset table, which is one of the things being removed. The
moves screen with no sound is a screen missing a flourish; the moves screen
holding the old interface open is what this is here to end. UI-52 (numbered UI-68
  here until 24.09).

AND THEN PUT BACK (UI-52, 24.09), without the table it used to go through. The
column is the old one - which of three sounds each move was shown with, entry for
entry - and the sounds are the ones the retail ui/ingame.menu named for it:
datapadmoveJumpSound, datapadmoveRollSound and datapadmoveSaberSound1..6, the
last picked at random each time as the old screen did. The paths live here now,
beside the table they belong to, and the screen asks for one by move.
=================
*/
typedef enum {
	CL_MOVESOUND_NONE,
	CL_MOVESOUND_JUMP,
	CL_MOVESOUND_ROLL,
	CL_MOVESOUND_SABER
} clMoveSound_t;

typedef struct {
	const char		*title;
	const char		*desc;
	const char		*anim;
	clMoveSound_t	sound;
} clMove_t;

// The stance each group is shown in before a move is picked.
static const char *cl_moveGroupAnim[] = {
	"BOTH_RUN1",
	"BOTH_SABERFAST_STANCE",
	"BOTH_STAND2",
	"BOTH_SABERSLOW_STANCE",
	"BOTH_SABERDUAL_STANCE",
	"BOTH_SABERSTAFF_STANCE",
};

static const char *cl_moveGroupTitle[] = {
	"@MENUS_ACROBATICS",
	"@MENUS_SINGLE_FAST",
	"@MENUS_SINGLE_MEDIUM",
	"@MENUS_SINGLE_STRONG",
	"@MENUS_DUAL_SABERS",
	"@MENUS_SABER_STAFF",
};

#define CL_MAX_MOVES	16

static const clMove_t cl_moves[][CL_MAX_MOVES] =
{
{
// Acrobatics
{ "@MENUS_FORCE_JUMP1",				"@MENUS_FORCE_JUMP1_DESC",			"BOTH_FORCEJUMP1",	CL_MOVESOUND_JUMP },
{ "@MENUS_FORCE_FLIP",				"@MENUS_FORCE_FLIP_DESC",			"BOTH_FLIP_F",	CL_MOVESOUND_JUMP },
{ "@MENUS_ROLL",						"@MENUS_ROLL_DESC",					"BOTH_ROLL_F",	CL_MOVESOUND_ROLL },
{ "@MENUS_BACKFLIP_OFF_WALL",			"@MENUS_BACKFLIP_OFF_WALL_DESC",	"BOTH_WALL_FLIP_BACK1",	CL_MOVESOUND_JUMP },
{ "@MENUS_SIDEFLIP_OFF_WALL",			"@MENUS_SIDEFLIP_OFF_WALL_DESC",	"BOTH_WALL_FLIP_RIGHT",	CL_MOVESOUND_JUMP },
{ "@MENUS_WALL_RUN",					"@MENUS_WALL_RUN_DESC",				"BOTH_WALL_RUN_RIGHT",	CL_MOVESOUND_JUMP },
{ "@MENUS_LONG_JUMP",					"@MENUS_LONG_JUMP_DESC",			"BOTH_FORCELONGLEAP_START",	CL_MOVESOUND_JUMP },
{ "@MENUS_WALL_GRAB_JUMP",			"@MENUS_WALL_GRAB_JUMP_DESC",		"BOTH_FORCEWALLREBOUND_FORWARD",	CL_MOVESOUND_JUMP },
{ "@MENUS_RUN_UP_WALL_BACKFLIP",		"@MENUS_RUN_UP_WALL_BACKFLIP_DESC",	"BOTH_FORCEWALLRUNFLIP_START",	CL_MOVESOUND_JUMP },
{ "@MENUS_JUMPUP_FROM_KNOCKDOWN",		"@MENUS_JUMPUP_FROM_KNOCKDOWN_DESC","BOTH_KNOCKDOWN3",	CL_MOVESOUND_NONE },
{ "@MENUS_JUMPKICK_FROM_KNOCKDOWN",	"@MENUS_JUMPKICK_FROM_KNOCKDOWN_DESC","BOTH_KNOCKDOWN2",	CL_MOVESOUND_NONE },
{ "@MENUS_ROLL_FROM_KNOCKDOWN",		"@MENUS_ROLL_FROM_KNOCKDOWN_DESC",	"BOTH_KNOCKDOWN1",	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
},

{
//Single Saber, Fast Style
{ "@MENUS_STAB_BACK",					"@MENUS_STAB_BACK_DESC",			"BOTH_A2_STABBACK1",	CL_MOVESOUND_SABER },
{ "@MENUS_LUNGE_ATTACK",				"@MENUS_LUNGE_ATTACK_DESC",			"BOTH_LUNGE2_B__T_",	CL_MOVESOUND_SABER },
{ "@MENUS_FORCE_PULL_IMPALE",			"@MENUS_FORCE_PULL_IMPALE_DESC",	"BOTH_PULL_IMPALE_STAB",	CL_MOVESOUND_SABER },
{ "@MENUS_FAST_ATTACK_KATA",			"@MENUS_FAST_ATTACK_KATA_DESC",		"BOTH_A1_SPECIAL",	CL_MOVESOUND_SABER },
{ "@MENUS_ATTACK_ENEMYONGROUND",		"@MENUS_ATTACK_ENEMYONGROUND_DESC", "BOTH_STABDOWN",	CL_MOVESOUND_JUMP },
{ "@MENUS_CARTWHEEL",					"@MENUS_CARTWHEEL_DESC",			"BOTH_ARIAL_RIGHT",	CL_MOVESOUND_JUMP },
{ "@MENUS_BOTH_ROLL_STAB",			"@MENUS_BOTH_ROLL_STAB2_DESC",		"BOTH_ROLL_STAB",	CL_MOVESOUND_SABER },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
},

{
//Single Saber, Medium Style
{ "@MENUS_SLASH_BACK",				"@MENUS_SLASH_BACK_DESC",			"BOTH_ATTACK_BACK",	CL_MOVESOUND_SABER },
{ "@MENUS_FLIP_ATTACK",				"@MENUS_FLIP_ATTACK_DESC",			"BOTH_JUMPFLIPSLASHDOWN1",	CL_MOVESOUND_JUMP },
{ "@MENUS_FORCE_PULL_SLASH",			"@MENUS_FORCE_PULL_SLASH_DESC",		"BOTH_PULL_IMPALE_SWING",	CL_MOVESOUND_SABER },
{ "@MENUS_MEDIUM_ATTACK_KATA",		"@MENUS_MEDIUM_ATTACK_KATA_DESC",	"BOTH_A2_SPECIAL",	CL_MOVESOUND_SABER },
{ "@MENUS_ATTACK_ENEMYONGROUND",		"@MENUS_ATTACK_ENEMYONGROUND_DESC", "BOTH_STABDOWN",	CL_MOVESOUND_JUMP },
{ "@MENUS_CARTWHEEL",					"@MENUS_CARTWHEEL_DESC",			"BOTH_ARIAL_RIGHT",	CL_MOVESOUND_JUMP },
{ "@MENUS_BOTH_ROLL_STAB",			"@MENUS_BOTH_ROLL_STAB2_DESC",		"BOTH_ROLL_STAB",	CL_MOVESOUND_SABER },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
},

{
//Single Saber, Strong Style
{ "@MENUS_SLASH_BACK",				"@MENUS_SLASH_BACK_DESC",			"BOTH_ATTACK_BACK",	CL_MOVESOUND_SABER },
{ "@MENUS_JUMP_ATTACK",				"@MENUS_JUMP_ATTACK_DESC",			"BOTH_FORCELEAP2_T__B_",	CL_MOVESOUND_JUMP },
{ "@MENUS_FORCE_PULL_SLASH",			"@MENUS_FORCE_PULL_SLASH_DESC",		"BOTH_PULL_IMPALE_SWING",	CL_MOVESOUND_SABER },
{ "@MENUS_STRONG_ATTACK_KATA",		"@MENUS_STRONG_ATTACK_KATA_DESC",	"BOTH_A3_SPECIAL",	CL_MOVESOUND_SABER },
{ "@MENUS_ATTACK_ENEMYONGROUND",		"@MENUS_ATTACK_ENEMYONGROUND_DESC", "BOTH_STABDOWN",	CL_MOVESOUND_JUMP },
{ "@MENUS_CARTWHEEL",					"@MENUS_CARTWHEEL_DESC",			"BOTH_ARIAL_RIGHT",	CL_MOVESOUND_JUMP },
{ "@MENUS_BOTH_ROLL_STAB",			"@MENUS_BOTH_ROLL_STAB2_DESC",		"BOTH_ROLL_STAB",	CL_MOVESOUND_SABER },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
},

{
//Dual Sabers
{ "@MENUS_SLASH_BACK",				"@MENUS_SLASH_BACK_DESC",			"BOTH_ATTACK_BACK",	CL_MOVESOUND_SABER },
{ "@MENUS_FLIP_FORWARD_ATTACK",		"@MENUS_FLIP_FORWARD_ATTACK_DESC",	"BOTH_JUMPATTACK6",	CL_MOVESOUND_JUMP },
{ "@MENUS_DUAL_SABERS_TWIRL",			"@MENUS_DUAL_SABERS_TWIRL_DESC",	"BOTH_SPINATTACK6",	CL_MOVESOUND_SABER },
{ "@MENUS_ATTACK_ENEMYONGROUND",		"@MENUS_ATTACK_ENEMYONGROUND_DESC", "BOTH_STABDOWN_DUAL",	CL_MOVESOUND_JUMP },
{ "@MENUS_DUAL_SABER_BARRIER",		"@MENUS_DUAL_SABER_BARRIER_DESC",	"BOTH_A6_SABERPROTECT",	CL_MOVESOUND_SABER },
{ "@MENUS_DUAL_STAB_FRONT_BACK",		"@MENUS_DUAL_STAB_FRONT_BACK_DESC", "BOTH_A6_FB",	CL_MOVESOUND_SABER },
{ "@MENUS_DUAL_STAB_LEFT_RIGHT",		"@MENUS_DUAL_STAB_LEFT_RIGHT_DESC", "BOTH_A6_LR",	CL_MOVESOUND_SABER },
{ "@MENUS_CARTWHEEL",					"@MENUS_CARTWHEEL_DESC",			"BOTH_ARIAL_RIGHT",	CL_MOVESOUND_JUMP },
{ "@MENUS_BOTH_ROLL_STAB",			"@MENUS_BOTH_ROLL_STAB_DESC",		"BOTH_ROLL_STAB",	CL_MOVESOUND_SABER },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
},

{
// Saber Staff
{ "@MENUS_STAB_BACK",					"@MENUS_STAB_BACK_DESC",			"BOTH_A2_STABBACK1",	CL_MOVESOUND_SABER },
{ "@MENUS_BACK_FLIP_ATTACK",			"@MENUS_BACK_FLIP_ATTACK_DESC",		"BOTH_JUMPATTACK7",	CL_MOVESOUND_JUMP },
{ "@MENUS_SABER_STAFF_TWIRL",			"@MENUS_SABER_STAFF_TWIRL_DESC",	"BOTH_SPINATTACK7",	CL_MOVESOUND_SABER },
{ "@MENUS_ATTACK_ENEMYONGROUND",		"@MENUS_ATTACK_ENEMYONGROUND_DESC", "BOTH_STABDOWN_STAFF",	CL_MOVESOUND_JUMP },
{ "@MENUS_SPINNING_KATA",				"@MENUS_SPINNING_KATA_DESC",		"BOTH_A7_SOULCAL",	CL_MOVESOUND_SABER },
{ "@MENUS_KICK1",						"@MENUS_KICK1_DESC",				"BOTH_A7_KICK_F",	CL_MOVESOUND_JUMP },
{ "@MENUS_JUMP_KICK",					"@MENUS_JUMP_KICK_DESC",			"BOTH_A7_KICK_F_AIR",	CL_MOVESOUND_JUMP },
{ "@MENUS_SPLIT_KICK",				"@MENUS_SPLIT_KICK_DESC",			"BOTH_A7_KICK_RL",	CL_MOVESOUND_JUMP },
{ "@MENUS_SPIN_KICK",					"@MENUS_SPIN_KICK_DESC",			"BOTH_A7_KICK_S",	CL_MOVESOUND_JUMP },
{ "@MENUS_FLIP_KICK",					"@MENUS_FLIP_KICK_DESC",			"BOTH_A7_KICK_BF",	CL_MOVESOUND_JUMP },
{ "@MENUS_BUTTERFLY_ATTACK",			"@MENUS_BUTTERFLY_ATTACK_DESC",		"BOTH_BUTTERFLY_FR1",	CL_MOVESOUND_SABER },
{ "@MENUS_BOTH_ROLL_STAB",			"@MENUS_BOTH_ROLL_STAB2_DESC",		"BOTH_ROLL_STAB",	CL_MOVESOUND_SABER },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
{ nullptr, nullptr, nullptr,	CL_MOVESOUND_NONE },
}
};

int CL_MoveGroupCount( void )
{
	return (int)ARRAY_LEN( cl_moveGroupTitle );
}

const char *CL_MoveGroupTitle( int group )
{
	if ( group < 0 || group >= CL_MoveGroupCount() ) {
		return "";
	}

	return cl_moveGroupTitle[group];
}

const char *CL_MoveGroupAnim( int group )
{
	if ( group < 0 || group >= CL_MoveGroupCount() ) {
		return "";
	}

	return cl_moveGroupAnim[group];
}

// How many moves a group really has.
//
// Counted rather than stored, because the table is padded to sixteen with empty
// rows and a stored count would be a second thing to keep in step with it - the
// exact mistake the settings table's derived control type was written to avoid.
int CL_MoveCount( int group )
{
	if ( group < 0 || group >= CL_MoveGroupCount() ) {
		return 0;
	}

	int count = 0;

	while ( count < CL_MAX_MOVES && cl_moves[group][count].title ) {
		count++;
	}

	return count;
}

const char *CL_MoveTitle( int group, int move )
{
	if ( group < 0 || group >= CL_MoveGroupCount() ||
			move < 0 || move >= CL_MoveCount( group ) ) {
		return "";
	}

	return cl_moves[group][move].title;
}

const char *CL_MoveDesc( int group, int move )
{
	if ( group < 0 || group >= CL_MoveGroupCount() ||
			move < 0 || move >= CL_MoveCount( group ) ) {
		return "";
	}

	return cl_moves[group][move].desc;
}

const char *CL_MoveAnim( int group, int move )
{
	if ( group < 0 || group >= CL_MoveGroupCount() ||
			move < 0 || move >= CL_MoveCount( group ) ) {
		return "";
	}

	return cl_moves[group][move].anim;
}

const char *CL_MoveSound( int group, int move )
{
	static const char *saber[] = {
		"sound/weapons/saber/saberhup1", "sound/weapons/saber/saberhup2",
		"sound/weapons/saber/saberhup3", "sound/weapons/saber/saberhup4",
		"sound/weapons/saber/saberhup5", "sound/weapons/saber/saberhup6",
	};

	if ( group < 0 || group >= CL_MoveGroupCount() ||
			move < 0 || move >= CL_MoveCount( group ) ) {
		return "";
	}

	switch ( cl_moves[group][move].sound ) {
	case CL_MOVESOUND_JUMP:		return "sound/weapons/force/jump";
	case CL_MOVESOUND_ROLL:		return "sound/player/roll1";
	case CL_MOVESOUND_SABER:	return saber[ Q_irand( 0, ARRAY_LEN( saber ) - 1 ) ];
	default:					return "";
	}
}
