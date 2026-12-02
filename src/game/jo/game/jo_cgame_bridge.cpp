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
#include "game/bg_local.h"
#include "game/b_local.h"
#include "game/anims.h"
#include "game/wp_saber.h"

extern stringID_table_t animTableOutcast[];
extern void WP_SaberDamageTrace( gentity_t *ent );
extern void WP_ForcePowerDrain( gentity_t *self, forcePowers_t forcePower, int overrideAmt );
extern cvar_t *g_saberNewControlScheme;
extern pmove_t *pm;
extern pml_t pml;

// Defined in ja/game/bg_pmove.cpp (ARC-03f).
qboolean PM_InReboundHold( int anim )
{
	(void)anim;
	return qfalse;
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

// Defined in ja/game/g_combat.cpp (ARC-03d Wave 2).
qboolean G_GetRootSurfNameWithVariant( gentity_t *ent, const char *rootSurfName, char *returnSurfName, int returnSize )
{
	(void)ent;
	if ( returnSurfName && returnSize > 0 )
	{
		Q_strncpyz( returnSurfName, rootSurfName ? rootSurfName : "", returnSize );
	}
	return qfalse;
}

// Defined in ja/game/wp_saber.cpp & bg_pmove.cpp (ARC-03d/f); needed by shared AI_Jedi.cpp.
void WP_DeactivateSaber( gentity_t *self, qboolean clearLength )
{
	if ( !self || !self->client )
	{
		return;
	}
	if ( self->client->ps.SaberActive() )
	{
		self->client->ps.SaberDeactivate();
		if ( clearLength )
		{
			self->client->ps.SetSaberLength( 0 );
		}
		int soundOff = self->client->ps.saber[0].soundOff;
		if ( !soundOff )
		{
			soundOff = G_SoundIndex( "sound/weapons/saber/saberoff.wav" );
		}
		G_SoundIndexOnEnt( self, CHAN_WEAPON, soundOff );
	}
}

void ForceAbsorb( gentity_t *self ) { (void)self; }
void ForceProtect( gentity_t *self ) { (void)self; }
void ForceRage( gentity_t *self ) { (void)self; }
qboolean ForceDrain2( gentity_t *self ) { (void)self; return qfalse; }

qboolean G_CanKickEntity( gentity_t *self, gentity_t *target )
{
	(void)self;
	(void)target;
	return qfalse;
}

saberMoveName_t G_PickAutoKick( gentity_t *self, gentity_t *enemy, qboolean storeMove )
{
	(void)self;
	(void)enemy;
	(void)storeMove;
	return LS_NONE;
}

saberMoveName_t G_PickAutoMultiKick( gentity_t *self, qboolean allowSingles, qboolean storeMove )
{
	(void)self;
	(void)allowSingles;
	(void)storeMove;
	return LS_NONE;
}

qboolean PM_DodgeHoldAnim( int anim ) { (void)anim; return qfalse; }

// Temporary ARC-03f bridge for bg_pangles.cpp / bg_panimate.cpp until
// jo/game/{bg_pmove,wp_saber}.cpp unify.
qboolean PM_InReboundJump( int anim )
{
	switch ( anim )
	{
	case BOTH_FORCEWALLREBOUND_FORWARD:
	case BOTH_FORCEWALLREBOUND_LEFT:
	case BOTH_FORCEWALLREBOUND_BACK:
	case BOTH_FORCEWALLREBOUND_RIGHT:
		return qtrue;
	default:
		return qfalse;
	}
}

qboolean PM_InGetUpNoRoll( playerState_t *ps )
{
	if ( !ps )
	{
		return qfalse;
	}
	switch ( ps->legsAnim )
	{
	case BOTH_GETUP1:
	case BOTH_GETUP2:
	case BOTH_GETUP3:
	case BOTH_GETUP4:
	case BOTH_GETUP5:
	case BOTH_GETUP_CROUCH_F1:
	case BOTH_GETUP_CROUCH_B1:
	case BOTH_FORCE_GETUP_F1:
	case BOTH_FORCE_GETUP_F2:
	case BOTH_FORCE_GETUP_B1:
	case BOTH_FORCE_GETUP_B2:
	case BOTH_FORCE_GETUP_B3:
	case BOTH_FORCE_GETUP_B4:
	case BOTH_FORCE_GETUP_B5:
	case BOTH_FORCE_GETUP_B6:
		return ps->legsAnimTimer ? qtrue : qfalse;
	default:
		return qfalse;
	}
}

qboolean PM_InKnockDownNoGetup( playerState_t *ps )
{
	if ( !ps )
	{
		return qfalse;
	}
	switch ( ps->legsAnim )
	{
	case BOTH_KNOCKDOWN1:
	case BOTH_KNOCKDOWN2:
	case BOTH_KNOCKDOWN3:
	case BOTH_KNOCKDOWN4:
	case BOTH_KNOCKDOWN5:
	case BOTH_RELEASED:
		return qtrue;
	case BOTH_LK_DL_ST_T_SB_1_L:
		return ( ps->legsAnimTimer < 550 ) ? qtrue : qfalse;
	case BOTH_PLAYER_PA_3_FLY:
		return ( ps->legsAnimTimer < 300 ) ? qtrue : qfalse;
	default:
		return qfalse;
	}
}

qboolean PM_SaberStanceAnim( int anim )
{
	switch ( anim )
	{
	case BOTH_STAND1:
	case BOTH_STAND2:
	case BOTH_SABERFAST_STANCE:
	case BOTH_SABERSLOW_STANCE:
	case BOTH_SABERSTAFF_STANCE:
	case BOTH_SABERDUAL_STANCE:
		return qtrue;
	default:
		return qfalse;
	}
}

qboolean PM_SaberDrawPutawayAnim( int anim )
{
	switch ( anim )
	{
	case BOTH_STAND1TO2:
	case BOTH_STAND2TO1:
	case BOTH_S1_S7:
	case BOTH_S7_S1:
	case BOTH_S1_S6:
	case BOTH_S6_S1:
		return qtrue;
	default:
		return qfalse;
	}
}

void PM_SetJumped( float height, qboolean force )
{
	pm->ps->velocity[2] = height;
	pml.groundPlane = qfalse;
	pml.walking = qfalse;
	pm->ps->groundEntityNum = ENTITYNUM_NONE;
	pm->ps->pm_flags |= PMF_JUMP_HELD;
	pm->ps->pm_flags |= PMF_JUMPING;
	pm->cmd.upmove = 0;

	if ( force )
	{
		pm->ps->jumpZStart = pm->ps->origin[2];
		pm->ps->pm_flags |= PMF_SLOW_MO_FALL;
		pm->ps->forcePowersActive |= (1<<FP_LEVITATION);
		G_SoundOnEnt( pm->gent, CHAN_BODY, "sound/weapons/force/jump.wav" );
	}
	else
	{
		PM_AddEvent( EV_JUMP );
	}
}

qboolean G_InCinematicSaberAnim( gentity_t *self )
{
	(void)self;
	return qfalse;
}

qboolean WP_ForceThrowable( gentity_t *ent, gentity_t *forwardEnt, gentity_t *self, qboolean pull, float cone, float radius, vec3_t forward )
{
	(void)ent;
	(void)forwardEnt;
	(void)self;
	(void)pull;
	(void)cone;
	(void)radius;
	(void)forward;
	return qfalse;
}

qboolean G_TryingKataAttack( gentity_t *self, usercmd_t *cmd )
{
	(void)self;
	if ( g_saberNewControlScheme && g_saberNewControlScheme->integer )
	{
		return (cmd->buttons & BUTTON_FORCE_FOCUS) ? qtrue : qfalse;
	}
	return ((cmd->buttons & BUTTON_ALT_ATTACK) && (cmd->buttons & BUTTON_ATTACK)) ? qtrue : qfalse;
}

qboolean G_TryingPullAttack( gentity_t *self, usercmd_t *cmd, qboolean amPulling )
{
	const qboolean newScheme = (g_saberNewControlScheme && g_saberNewControlScheme->integer) ? qtrue : qfalse;
	if ( newScheme ? !(cmd->buttons & BUTTON_FORCE_FOCUS) : !(cmd->buttons & BUTTON_ATTACK) )
	{
		return qfalse;
	}
	if ( self && self->client && self->client->ps.forcePowerLevel[FP_PULL] >= FORCE_LEVEL_3 )
	{
		if ( amPulling
			|| (self->client->ps.forcePowersActive & (1<<FP_PULL))
			|| self->client->ps.forcePowerDebounce[FP_PULL] > level.time )
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean G_TryingCartwheel( gentity_t *self, usercmd_t *cmd )
{
	if ( g_saberNewControlScheme && g_saberNewControlScheme->integer )
	{
		return (cmd->buttons & BUTTON_FORCE_FOCUS) ? qtrue : qfalse;
	}
	if ( (cmd->buttons & BUTTON_ATTACK) && cmd->rightmove && self && self->client )
	{
		if ( cmd->upmove > 0 && self->client->ps.groundEntityNum != ENTITYNUM_NONE )
		{
			return qtrue;
		}
		if ( self->client->ps.groundEntityNum == ENTITYNUM_NONE
			&& level.time - self->client->ps.lastOnGround <= 50
			&& (self->client->ps.pm_flags & PMF_JUMPING) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean G_TryingSpecial( gentity_t *self, usercmd_t *cmd )
{
	(void)self;
	if ( g_saberNewControlScheme && g_saberNewControlScheme->integer )
	{
		return (cmd->buttons & BUTTON_FORCE_FOCUS) ? qtrue : qfalse;
	}
	return qfalse;
}

qboolean G_TryingJumpForwardAttack( gentity_t *self, usercmd_t *cmd )
{
	if ( g_saberNewControlScheme && g_saberNewControlScheme->integer )
	{
		return (cmd->buttons & BUTTON_FORCE_FOCUS) ? qtrue : qfalse;
	}
	if ( (cmd->buttons & BUTTON_ATTACK) && cmd->forwardmove > 0 && self && self->client )
	{
		if ( cmd->upmove > 0 && self->client->ps.groundEntityNum != ENTITYNUM_NONE )
		{
			return qtrue;
		}
		if ( self->client->ps.groundEntityNum == ENTITYNUM_NONE
			&& level.time - self->client->ps.lastOnGround <= 50
			&& (self->client->ps.pm_flags & PMF_JUMPING) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean G_TryingLungeAttack( gentity_t *self, usercmd_t *cmd )
{
	if ( g_saberNewControlScheme && g_saberNewControlScheme->integer )
	{
		return (cmd->buttons & BUTTON_FORCE_FOCUS) ? qtrue : qfalse;
	}
	if ( (cmd->buttons & BUTTON_ATTACK) )
	{
		if ( cmd->upmove < 0 )
		{
			return qtrue;
		}
		if ( self && self->client && (self->client->ps.pm_flags & PMF_DUCKED) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean G_EnoughPowerForSpecialMove( int forcePower, int cost, qboolean kataMove )
{
	if ( (g_saberNewControlScheme && g_saberNewControlScheme->integer) || kataMove )
	{
		if ( forcePower >= cost )
		{
			return qtrue;
		}
		cg.forceHUDTotalFlashTime = level.time + 1000;
		return qfalse;
	}
	return qtrue;
}

void G_DrainPowerForSpecialMove( gentity_t *self, forcePowers_t fp, int cost, qboolean kataMove )
{
	if ( !self || !self->client || self->s.number >= MAX_CLIENTS )
	{
		return;
	}
	if ( (g_saberNewControlScheme && g_saberNewControlScheme->integer) || kataMove )
	{
		WP_ForcePowerDrain( self, fp, cost );
	}
}

qboolean PM_InRollIgnoreTimer( playerState_t *ps )
{
	if ( !ps )
	{
		return qfalse;
	}
	switch ( ps->legsAnim )
	{
	case BOTH_ROLL_F:
	case BOTH_ROLL_B:
	case BOTH_ROLL_R:
	case BOTH_ROLL_L:
		return qtrue;
	default:
		return qfalse;
	}
}

// ============================================================================
// Outcast animsounds.cfg loader (TODO(MIG-*/AMG-03): retire once JO anim
// sound events migrate to the unified DF3 data format).
// ============================================================================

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
