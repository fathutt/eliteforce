/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Temporary bridge from shared src/game/common/cgame/ into the not-yet-unified
// src/game/jo/game/ files (ARC-03a). Each stub/adapter disappears as ARC-03b..f
// unify the corresponding game/*.cpp modules.

#include "cgame/cg_local.h"
#include "game/g_local.h"
#include "game/b_local.h"
#include "game/anims.h"
#include "game/wp_saber.h"

extern stringID_table_t animTableOutcast[];
extern void NPC_Precache( gentity_t *spawner );
extern void WP_SaberDamageTrace( gentity_t *ent );

// Defined in ja/game/g_main.cpp; null in JO until g_main.cpp is unified (ARC-03b).
cvar_t *debug_subdivision = NULL;
cvar_t *g_npcdebug = NULL;

// Defined in ja/game/g_spawn.cpp; stub until g_spawn.cpp is unified (ARC-03b).
qboolean G_SpawnField( unsigned int uiField, char **ppKey, char **ppValue )
{
	(void)uiField;
	(void)ppKey;
	(void)ppValue;
	return qfalse;
}

// Defined in ja/game/bg_pmove.cpp (ARC-03f).
qboolean PM_InReboundHold( int anim )
{
	(void)anim;
	return qfalse;
}

// Defined in ja/game/NPC_stats.cpp (ARC-03c); Outcast spells it NPC_Precache.
void CG_NPC_Precache( gentity_t *spawner )
{
	NPC_Precache( spawner );
}

// Defined in ja/game/wp_saber.cpp (ARC-03f).
void WP_SaberSwingSound( gentity_t *ent, int saberNum, swingType_t swingType )
{
	(void)ent;
	(void)saberNum;
	(void)swingType;
}

void WP_SabersDamageTrace( gentity_t *ent, qboolean noEffects )
{
	(void)noEffects;
	WP_SaberDamageTrace( ent );
}

// Defined in ja/game/bg_pmove.cpp / bg_panimate.cpp (ARC-03d/f).
qboolean PM_SuperBreakWinAnim( int anim )
{
	(void)anim;
	return qfalse;
}

qboolean PM_KickingAnim( int anim )
{
	(void)anim;
	return qfalse;
}

// Defined in ja/game/g_utils.cpp / NPC_spawn.cpp / g_misc.cpp (ARC-03b/c).
qboolean G_ClassHasBadBones( int NPC_class )
{
	(void)NPC_class;
	return qfalse;
}

void G_BoneOrientationsForClass( int NPC_class, const char *boneName, Eorientations *oUp, Eorientations *oRt, Eorientations *oFwd )
{
	(void)NPC_class;
	(void)boneName;
	if ( oUp ) { *oUp = POSITIVE_X; }
	if ( oRt ) { *oRt = POSITIVE_Y; }
	if ( oFwd ) { *oFwd = POSITIVE_Z; }
}

qboolean G_GetRootSurfNameWithVariant( gentity_t *ent, const char *rootSurfName, char *returnSurfName, int returnSize )
{
	(void)ent;
	if ( returnSurfName && returnSize > 0 )
	{
		Q_strncpyz( returnSurfName, rootSurfName ? rootSurfName : "", returnSize );
	}
	return qfalse;
}

qboolean G_RagDoll( gentity_t *ent, vec3_t forcedAngles )
{
	(void)ent;
	(void)forcedAngles;
	return qfalse;
}

// ============================================================================
// Temporary Outcast animsounds.cfg loader (called by jo/game/NPC_stats.cpp
// until NPC_stats.cpp is unified in ARC-03c).
// ============================================================================

void CG_RegisterNPCEffects( team_t team )
{
	(void)team;
}

static void ParseAnimationSndBlock( const char *asb_filename, animevent_t *animEvents, animation_t *animations, unsigned char &lastAnimEvent, const char **text_p )
{
	const char	*token;
	char		soundString[MAX_QPATH];
	int			lowestVal, highestVal;
	int			animNum, num, n;

	// get past starting bracket
	while(1)
	{
		token = COM_Parse( text_p );
		if ( !Q_stricmp( token, "{" ) )
		{
			break;
		}
	}

	// read information for each frame
	while ( 1 )
	{
		if ( lastAnimEvent == 255 )
		{
			CG_Error( "ParseAnimationSndBlock: more than 255 anim events in %s", asb_filename );
		}
		token = COM_Parse( text_p );
		if ( !token || !token[0] )
		{
			break;
		}
		if ( !Q_stricmp( token, "}" ) )
		{
			break;
		}

		animNum = GetIDForString( animTableOutcast, token );
		if ( animNum == -1 )
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: Unknown token %s in animSound file %s\n", token, asb_filename );
			continue;
		}

		if ( animations[animNum].numFrames == 0 )
		{
			COM_Parse( text_p );
			COM_Parse( text_p );
			COM_Parse( text_p );
			COM_Parse( text_p );
			COM_Parse( text_p );
			continue;
		}

		animevent_t	&ev = animEvents[lastAnimEvent];

		ev.eventType = AEV_SOUND;
		ev.modelOnly = 0;
		ev.glaIndex = (unsigned short)-1; // Outcast animsounds.cfg has no per-GLA filter
		ev.stringData = NULL;
		ev.keyFrame = animations[animNum].firstFrame;

		token = COM_Parse( text_p );
		if ( !token )
		{
			break;
		}
		ev.keyFrame += atoi( token );

		token = COM_Parse( text_p );
		if ( !token )
		{
			break;
		}
		Q_strncpyz( soundString, token, sizeof(soundString) );

		token = COM_Parse( text_p );
		if ( !token )
		{
			break;
		}
		lowestVal = atoi( token );

		token = COM_Parse( text_p );
		if ( !token )
		{
			break;
		}
		highestVal = atoi( token );

		if ( lowestVal && highestVal )
		{
			for ( n = lowestVal, num = AED_SOUNDINDEX_START; n <= highestVal && num <= AED_SOUNDINDEX_END; n++, num++ )
			{
				ev.eventData[num] = G_SoundIndex( va( soundString, n ) );
			}
			ev.eventData[AED_SOUND_NUMRANDOMSNDS] = num - 1;
		}
		else
		{
			ev.eventData[AED_SOUNDINDEX_START] = G_SoundIndex( soundString );
#ifndef FINAL_BUILD
			if ( !ev.eventData[AED_SOUNDINDEX_START] )
			{
				Com_Printf( S_COLOR_RED "ParseAnimationSndBlock: sound %s does not exist (animsound.cfg %s)!\n", soundString, asb_filename );
			}
#endif
			ev.eventData[AED_SOUND_NUMRANDOMSNDS] = 0;
		}

		token = COM_Parse( text_p );
		if ( !token )
		{
			break;
		}

		ev.eventData[AED_SOUND_PROBABILITY] = atoi( token );
		lastAnimEvent++;
	}
}

static qboolean cg_animSoundsRead[MAX_ANIM_FILES];

void CG_ClearAnimSndCache( void )
{
	memset( cg_animSoundsRead, 0, sizeof( cg_animSoundsRead ) );
}

void CG_ParseAnimationSndFile( const char *as_filename, int animFileIndex )
{
	const char	*text_p;
	int			len;
	const char	*token;
	char		text[20000];
	char		sfilename[MAX_QPATH];
	fileHandle_t	f;
	int			i, j;

	if ( animFileIndex < 0 || animFileIndex >= MAX_ANIM_FILES )
	{
		CG_Error( "CG_ParseAnimationSndFile: %s asks for animation set %d, and MAX_ANIM_FILES is %d",
			as_filename, animFileIndex, MAX_ANIM_FILES );
	}
	animFileSet_t	&set = level.knownAnimFileSets[animFileIndex];
	animation_t		*animations = set.animations;

	if ( cg_animSoundsRead[animFileIndex] )
	{
		return;
	}

	cg_animSoundsRead[animFileIndex] = qtrue;

	Com_sprintf( sfilename, sizeof( sfilename ), "models/players/%s/animsounds.cfg", as_filename );

	for ( i = 0; i < 2 * MAX_ANIM_EVENTS; i++ )
	{
		animevent_t *ev = ( i < MAX_ANIM_EVENTS ) ? &set.torsoAnimEvents[i] : &set.legsAnimEvents[i - MAX_ANIM_EVENTS];

		ev->eventType = AEV_NONE;
		ev->keyFrame = (unsigned short)-1;
		ev->stringData = NULL;
		ev->modelOnly = 0;
		ev->glaIndex = (unsigned short)-1;
		for ( j = 0; j < AED_ARRAY_SIZE; j++ )
		{
			ev->eventData[j] = -1;
		}
	}
	set.torsoAnimEventCount = 0;
	set.legsAnimEventCount = 0;

	len = cgi_FS_FOpenFile( sfilename, &f, FS_READ );
	if ( len <= 0 )
	{
		return;
	}
	if ( len >= (int)sizeof( text ) - 1 )
	{
		cgi_FS_FCloseFile( f );
		CG_Printf( "File %s too long\n", sfilename );
		return;
	}

	cgi_FS_Read( text, len, f );
	text[len] = 0;
	cgi_FS_FCloseFile( f );

	text_p = text;

	COM_BeginParseSession();
	while ( 1 )
	{
		token = COM_Parse( &text_p );
		if ( !token || !token[0] )
		{
			break;
		}

		if ( !Q_stricmp( token, "UPPERSOUNDS" ) )
		{
			ParseAnimationSndBlock( as_filename, set.torsoAnimEvents, animations, set.torsoAnimEventCount, &text_p );
		}
		else if ( !Q_stricmp( token, "LOWERSOUNDS" ) )
		{
			ParseAnimationSndBlock( as_filename, set.legsAnimEvents, animations, set.legsAnimEventCount, &text_p );
		}
	}
	COM_EndParseSession();
}
