/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

This file is part of the OpenJK / DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AI-05: DF3 script queries (GetTag, GetFloat/GetVector/GetString, anim queries, save hook).

#include "sim/df3_script_internal.h"
#include "sim/anims.h"
#include "sim/b_local.h"
#include "sim/objectives.h"
#include "cgame/cg_local.h"
#include "sim/g_vehicles.h"
#include "sim/game_defs.h"
#include "sim/g_game_hooks.h"
#include "script/game_script.h"

extern char *G_GetLocationForEnt( gentity_t *ent );
extern int TAG_GetOrigin2( const char *owner, const char *name, vec3_t origin );
extern cvar_t *g_timescale;

char *DF3_GetAnimLower( gentity_t *ent )
{
	if ( ent->client == nullptr )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_GetAnimLower: attempted to read animation state off non-client!\n" );
		return nullptr;
	}

	int anim = ent->client->ps.legsAnim;

	return (char *) GetStringForID( DF3_ANIM_TABLE, anim );
}

char *DF3_GetAnimUpper( gentity_t *ent )
{
	if ( ent->client == nullptr )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_GetAnimUpper: attempted to read animation state off non-client!\n" );
		return nullptr;
	}

	int anim = ent->client->ps.torsoAnim;

	return (char *) GetStringForID( DF3_ANIM_TABLE, anim );
}

char *DF3_GetAnimBoth( gentity_t *ent )
{
 	char	*lowerName, *upperName;

	lowerName = DF3_GetAnimLower( ent );
	upperName = DF3_GetAnimUpper( ent );

	if ( VALIDSTRING( lowerName ) == false )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_GetAnimBoth: NULL legs animation string found!\n" );
		return nullptr;
	}

	if ( VALIDSTRING( upperName ) == false )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_GetAnimBoth: NULL torso animation string found!\n" );
		return nullptr;
	}

	if ( Q_stricmp( lowerName, upperName ) )
	{
#ifdef _DEBUG	// sigh, cut down on tester reports that aren't important
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_GetAnimBoth: legs and torso animations did not match : returning legs\n" );
#endif
	}

	return lowerName;
}

int		CDf3GameInterface::GetTag( int entID, const char *name, int lookup, vec3_t info )
{
	gentity_t	*ent = &g_entities[ entID ];

	VALIDATEB( ent );

	switch ( lookup )
	{
	case TYPE_ORIGIN:
		//return TAG_GetOrigin( ent->targetname, name, info );
		return TAG_GetOrigin( ent->ownername, name, info );
		break;

	case TYPE_ANGLES:
		//return TAG_GetAngles( ent->targetname, name, info );
		return TAG_GetAngles( ent->ownername, name, info );
		break;
	}

	return false;
}


using GetFloatHandlerFn  = int (*)( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float *value );
using GetVectorHandlerFn = int (*)( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, vec3_t value );
using GetStringHandlerFn = int (*)( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char **value );

struct GetFloatDispatchEntry  { setType_t id; GetFloatHandlerFn  fn; };
struct GetVectorDispatchEntry { setType_t id; GetVectorHandlerFn fn; };
struct GetStringDispatchEntry { setType_t id; GetStringHandlerFn fn; };

static int DF3_HandleGetFloat_PARM1( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if (ent->parms == nullptr)
		{
			self->DebugPrint( IGameInterface::WL_ERROR, "GET_PARM: %s %s did not have any parms set!\n", ent->classname, ent->targetname );
			return false;	// would prefer qfalse, but I'm fitting in with what's here <sigh>
		}
		*value = Q_atof( ent->parms->parm[toGet - SET_PARM1] );
		return true;

	return true;
}

static int DF3_HandleGetFloat_COUNT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->count;
		return true;

	return true;
}

static int DF3_HandleGetFloat_HEALTH( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->health;
		return true;

	return true;
}

static int DF3_HandleGetFloat_SKILL( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = g_spskill->integer;
		return true;

	return true;
}

static int DF3_HandleGetFloat_XVELOCITY( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_XVELOCITY, %s not a client\n", ent->targetname );
			return false;
		}
		*value = ent->client->ps.velocity[0];
		return true;

	return true;
}

static int DF3_HandleGetFloat_ZVELOCITY( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_ZVELOCITY, %s not a client\n", ent->targetname );
			return false;
		}
		*value = ent->client->ps.velocity[2];
		return true;

	return true;
}

static int DF3_HandleGetFloat_Z_OFFSET( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->currentOrigin[2] - ent->s.origin[2];
		return true;

	return true;
}

static int DF3_HandleGetFloat_DPITCH( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_DPITCH, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->desiredPitch;
		return true;

	return true;
}

static int DF3_HandleGetFloat_DYAW( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_DYAW, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->desiredPitch;
		return true;

	return true;
}

static int DF3_HandleGetFloat_WIDTH( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_WIDTH, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->mins[0];
		return true;
	return true;
}

static int DF3_HandleGetFloat_TIMESCALE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = g_timescale->value;
		return true;
	return true;
}

static int DF3_HandleGetFloat_CAMERA_GROUP_Z_OFS( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		return false;
		return true;

	return true;
}

static int DF3_HandleGetFloat_VISRANGE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_VISRANGE, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->stats.visrange;
		return true;

	return true;
}

static int DF3_HandleGetFloat_EARSHOT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_EARSHOT, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->stats.earshot;
		return true;

	return true;
}

static int DF3_HandleGetFloat_GRAVITY( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( (ent->svFlags&SVF_CUSTOM_GRAVITY) && ent->client )
		{
			*value = ent->client->ps.gravity;
		}
		else
		{
			*value = g_gravity->value;
		}
		return true;

	return true;
}

static int DF3_HandleGetFloat_FACEEYESCLOSED( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_FACE___ not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetFloat_WAIT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->wait;
		return true;
	return true;
}

static int DF3_HandleGetFloat_FOLLOWDIST( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_FOLLOWDIST, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->followDist;
		return true;
	//# #sep ints
	return true;
}

static int DF3_HandleGetFloat_ANIM_HOLDTIME_LOWER( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_ANIM_HOLDTIME_LOWER, %s not a client\n", ent->targetname );
			return false;
		}
		*value = (float)DF3_UsToMs( ent->client->ps.legsAnimTimer );
		return true;
	return true;
}

static int DF3_HandleGetFloat_ANIM_HOLDTIME_UPPER( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_ANIM_HOLDTIME_UPPER, %s not a client\n", ent->targetname );
			return false;
		}
		*value = (float)DF3_UsToMs( ent->client->ps.torsoAnimTimer );
		return true;
	return true;
}

static int DF3_HandleGetFloat_ANIM_HOLDTIME_BOTH( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_ANIM_HOLDTIME_BOTH not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetFloat_ARMOR( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_ARMOR, %s not a client\n", ent->targetname );
			return false;
		}
		*value = ent->client->ps.stats[STAT_ARMOR];
		return true;
	return true;
}

static int DF3_HandleGetFloat_WALKSPEED( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_WALKSPEED, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->stats.walkSpeed;
		return true;
	return true;
}

static int DF3_HandleGetFloat_RUNSPEED( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_RUNSPEED, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->stats.runSpeed;
		return true;
	return true;
}

static int DF3_HandleGetFloat_YAWSPEED( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_YAWSPEED, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->stats.yawSpeed;
		return true;
	return true;
}

static int DF3_HandleGetFloat_AGGRESSION( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_AGGRESSION, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->stats.aggression;
		return true;
	return true;
}

static int DF3_HandleGetFloat_AIM( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_AIM, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->stats.aim;
		return true;
	return true;
}

static int DF3_HandleGetFloat_SHOOTDIST( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_SHOOTDIST, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->stats.shootDistance;
		return true;
	return true;
}

static int DF3_HandleGetFloat_DELAYSCRIPTTIME( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (float)DF3_UsToMs( ent->delayScriptTime - level.time );
		return true;
	return true;
}

static int DF3_HandleGetFloat_FORWARDMOVE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_FORWARDMOVE, %s not a client\n", ent->targetname );
			return false;
		}
		*value = ent->client->forced_forwardmove;
		return true;
	return true;
}

static int DF3_HandleGetFloat_STARTFRAME( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->startFrame;
		return true;
	return true;
}

static int DF3_HandleGetFloat_ENDFRAME( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->endFrame;
		return true;
	return true;
}

static int DF3_HandleGetFloat_ANIMFRAME( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->s.frame;
		return true;

	return true;
}

static int DF3_HandleGetFloat_SHOT_SPACING( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_SHOT_SPACING, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (float)DF3_UsToMs( ent->NPC->burstSpacing );
		return true;
	return true;
}

static int DF3_HandleGetFloat_IGNOREPAIN( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_IGNOREPAIN, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = ent->NPC->ignorePain;
		return true;
	return true;
}

static int DF3_HandleGetFloat_IGNOREENEMIES( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->svFlags&SVF_IGNORE_ENEMIES);
		return true;
	return true;
}

static int DF3_HandleGetFloat_IGNOREALERTS( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_IGNOREALERTS, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_IGNORE_ALERTS);
		return true;

	return true;
}

static int DF3_HandleGetFloat_DONTSHOOT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->flags&FL_DONT_SHOOT);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NOTARGET( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->flags&FL_NOTARGET);
		return true;
	return true;
}

static int DF3_HandleGetFloat_DONTFIRE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_DONTFIRE, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_DONT_FIRE);
		return true;

	return true;
}

static int DF3_HandleGetFloat_LOCKED_ENEMY( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->svFlags&SVF_LOCKEDENEMY);
		return true;
	return true;
}

static int DF3_HandleGetFloat_CROUCHED( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_CROUCHED, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_CROUCHED);
		return true;
	return true;
}

static int DF3_HandleGetFloat_WALKING( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_WALKING, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_WALKING);
		return true;
	return true;
}

static int DF3_HandleGetFloat_RUNNING( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_RUNNING, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_RUNNING);
		return true;
	return true;
}

static int DF3_HandleGetFloat_CHASE_ENEMIES( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_CHASE_ENEMIES, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_CHASE_ENEMIES);
		return true;
	return true;
}

static int DF3_HandleGetFloat_LOOK_FOR_ENEMIES( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_LOOK_FOR_ENEMIES, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_LOOK_FOR_ENEMIES);
		return true;
	return true;
}

static int DF3_HandleGetFloat_FACE_MOVE_DIR( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_FACE_MOVE_DIR, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_FACE_MOVE_DIR);
		return true;
	return true;
}

static int DF3_HandleGetFloat_FORCED_MARCH( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_FORCED_MARCH, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SET_FORCED_MARCH);
		return true;
	return true;
}

static int DF3_HandleGetFloat_UNDYING( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->flags&FL_UNDYING);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NOAVOID( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_NOAVOID, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->aiFlags&NPCAI_NO_COLL_AVOID);
		return true;

	return true;
}

static int DF3_HandleGetFloat_SOLID( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->contents;
		return true;
	return true;
}

static int DF3_HandleGetFloat_PLAYER_USABLE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->svFlags&SVF_PLAYER_USABLE);
		return true;
	return true;
}

static int DF3_HandleGetFloat_LOOP_ANIM( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->loopAnim;
		return true;
	return true;
}

static int DF3_HandleGetFloat_SABERACTIVE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_SABERACTIVE, %s not a client\n", ent->targetname );
			return false;
		}
		*value = (ent->client->ps.SaberActive());
		return true;
	return true;
}

static int DF3_HandleGetFloat_INVISIBLE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->s.eFlags&EF_NODRAW);
		return true;
	return true;
}

static int DF3_HandleGetFloat_VAMPIRE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( !ent->client )
		{
			return false;
		}
		else
		{
			*value = (ent->client->ps.powerups[PW_DISINT_2]>level.time);
		}
		return true;
	return true;
}

static int DF3_HandleGetFloat_FORCE_INVINCIBLE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( !ent->client )
		{
			return false;
		}
		else
		{
			*value = (ent->client->ps.powerups[PW_INVINCIBLE]>level.time);
		}
		return true;
	return true;
}

static int DF3_HandleGetFloat_VIDEO_FADE_IN( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_VIDEO_FADE_IN not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetFloat_VIDEO_FADE_OUT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_VIDEO_FADE_OUT not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetFloat_PLAYER_LOCKED( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = player_locked;
		return true;
	return true;
}

static int DF3_HandleGetFloat_LOCK_PLAYER_WEAPONS( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->flags&FL_LOCK_PLAYER_WEAPONS);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NO_IMPACT_DAMAGE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->flags&FL_NO_IMPACT_DMG);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NO_KNOCKBACK( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->flags&FL_NO_KNOCKBACK);
		return true;
	return true;
}

static int DF3_HandleGetFloat_ALT_FIRE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_ALT_FIRE, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_ALT_FIRE);
		return true;
	return true;
}

static int DF3_HandleGetFloat_INVINCIBLE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->flags&FL_GODMODE);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NO_COMBAT_TALK( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_NO_COMBAT_TALK, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_NO_COMBAT_TALK);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NO_ALERT_TALK( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_NO_ALERT_TALK, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_NO_ALERT_TALK);
		return true;
	return true;
}

static int DF3_HandleGetFloat_USE_CP_NEAREST( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_USE_CP_NEAREST, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_USE_CP_NEAREST);
		return true;
	return true;
}

static int DF3_HandleGetFloat_DISMEMBERABLE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_DISMEMBERABLE, %s not a client\n", ent->targetname );
			return false;
		}
		*value = !(ent->client->noDismember);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NO_FORCE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_NO_FORCE, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_NO_FORCE);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NO_ACROBATICS( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_NO_ACROBATICS, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_NO_ACROBATICS);
		return true;
	return true;
}

static int DF3_HandleGetFloat_USE_SUBTITLES( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_USE_SUBTITLES, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_USE_SUBTITLES);
		return true;
	return true;
}

static int DF3_HandleGetFloat_NO_FALLTODEATH( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_NO_FALLTODEATH, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_NO_FALLTODEATH);
		return true;
	return true;
}

static int DF3_HandleGetFloat_MORELIGHT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->NPC == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetFloat: SET_MORELIGHT, %s not an NPC\n", ent->targetname );
			return false;
		}
		*value = (ent->NPC->scriptFlags&SCF_MORELIGHT);
		return true;
	return true;
}

static int DF3_HandleGetFloat_DISABLE_SHADER_ANIM( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->s.eFlags & EF_DISABLE_SHADER_ANIM);
		return true;
	return true;
}

static int DF3_HandleGetFloat_SHADER_ANIM( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (ent->s.eFlags & EF_SHADER_ANIM);
		return true;

	return true;
}

static int DF3_HandleGetFloat_OBJECTIVE_LIGHTSIDE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, float * value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
	{
		if ( !Game_GetObjectiveLightside( value ) )
			return false;
		return true;
	}

	// kef 4/16/03 -- just trying to put together some scripted meta-AI for swoop riders
	return true;
}


static const GetFloatDispatchEntry kGetFloatEntries[] =
{
	{ SET_PARM1, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM2, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM3, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM4, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM5, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM6, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM7, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM8, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM9, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM10, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM11, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM12, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM13, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM14, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM15, DF3_HandleGetFloat_PARM1 },
	{ SET_PARM16, DF3_HandleGetFloat_PARM1 },
	{ SET_COUNT, DF3_HandleGetFloat_COUNT },
	{ SET_HEALTH, DF3_HandleGetFloat_HEALTH },
	{ SET_SKILL, DF3_HandleGetFloat_SKILL },
	{ SET_XVELOCITY, DF3_HandleGetFloat_XVELOCITY },
	{ SET_ZVELOCITY, DF3_HandleGetFloat_ZVELOCITY },
	{ SET_Z_OFFSET, DF3_HandleGetFloat_Z_OFFSET },
	{ SET_DPITCH, DF3_HandleGetFloat_DPITCH },
	{ SET_DYAW, DF3_HandleGetFloat_DYAW },
	{ SET_WIDTH, DF3_HandleGetFloat_WIDTH },
	{ SET_TIMESCALE, DF3_HandleGetFloat_TIMESCALE },
	{ SET_CAMERA_GROUP_Z_OFS, DF3_HandleGetFloat_CAMERA_GROUP_Z_OFS },
	{ SET_VISRANGE, DF3_HandleGetFloat_VISRANGE },
	{ SET_EARSHOT, DF3_HandleGetFloat_EARSHOT },
	{ SET_GRAVITY, DF3_HandleGetFloat_GRAVITY },
	{ SET_FACEEYESCLOSED, DF3_HandleGetFloat_FACEEYESCLOSED },
	{ SET_FACEEYESOPENED, DF3_HandleGetFloat_FACEEYESCLOSED },
	{ SET_FACENORMAL, DF3_HandleGetFloat_FACEEYESCLOSED },
	{ SET_WAIT, DF3_HandleGetFloat_WAIT },
	{ SET_FOLLOWDIST, DF3_HandleGetFloat_FOLLOWDIST },
	{ SET_ANIM_HOLDTIME_LOWER, DF3_HandleGetFloat_ANIM_HOLDTIME_LOWER },
	{ SET_ANIM_HOLDTIME_UPPER, DF3_HandleGetFloat_ANIM_HOLDTIME_UPPER },
	{ SET_ANIM_HOLDTIME_BOTH, DF3_HandleGetFloat_ANIM_HOLDTIME_BOTH },
	{ SET_ARMOR, DF3_HandleGetFloat_ARMOR },
	{ SET_WALKSPEED, DF3_HandleGetFloat_WALKSPEED },
	{ SET_RUNSPEED, DF3_HandleGetFloat_RUNSPEED },
	{ SET_YAWSPEED, DF3_HandleGetFloat_YAWSPEED },
	{ SET_AGGRESSION, DF3_HandleGetFloat_AGGRESSION },
	{ SET_AIM, DF3_HandleGetFloat_AIM },
	{ SET_SHOOTDIST, DF3_HandleGetFloat_SHOOTDIST },
	{ SET_DELAYSCRIPTTIME, DF3_HandleGetFloat_DELAYSCRIPTTIME },
	{ SET_FORWARDMOVE, DF3_HandleGetFloat_FORWARDMOVE },
	{ SET_STARTFRAME, DF3_HandleGetFloat_STARTFRAME },
	{ SET_ENDFRAME, DF3_HandleGetFloat_ENDFRAME },
	{ SET_ANIMFRAME, DF3_HandleGetFloat_ANIMFRAME },
	{ SET_SHOT_SPACING, DF3_HandleGetFloat_SHOT_SPACING },
	{ SET_IGNOREPAIN, DF3_HandleGetFloat_IGNOREPAIN },
	{ SET_IGNOREENEMIES, DF3_HandleGetFloat_IGNOREENEMIES },
	{ SET_IGNOREALERTS, DF3_HandleGetFloat_IGNOREALERTS },
	{ SET_DONTSHOOT, DF3_HandleGetFloat_DONTSHOOT },
	{ SET_NOTARGET, DF3_HandleGetFloat_NOTARGET },
	{ SET_DONTFIRE, DF3_HandleGetFloat_DONTFIRE },
	{ SET_LOCKED_ENEMY, DF3_HandleGetFloat_LOCKED_ENEMY },
	{ SET_CROUCHED, DF3_HandleGetFloat_CROUCHED },
	{ SET_WALKING, DF3_HandleGetFloat_WALKING },
	{ SET_RUNNING, DF3_HandleGetFloat_RUNNING },
	{ SET_CHASE_ENEMIES, DF3_HandleGetFloat_CHASE_ENEMIES },
	{ SET_LOOK_FOR_ENEMIES, DF3_HandleGetFloat_LOOK_FOR_ENEMIES },
	{ SET_FACE_MOVE_DIR, DF3_HandleGetFloat_FACE_MOVE_DIR },
	{ SET_FORCED_MARCH, DF3_HandleGetFloat_FORCED_MARCH },
	{ SET_UNDYING, DF3_HandleGetFloat_UNDYING },
	{ SET_NOAVOID, DF3_HandleGetFloat_NOAVOID },
	{ SET_SOLID, DF3_HandleGetFloat_SOLID },
	{ SET_PLAYER_USABLE, DF3_HandleGetFloat_PLAYER_USABLE },
	{ SET_LOOP_ANIM, DF3_HandleGetFloat_LOOP_ANIM },
	{ SET_SABERACTIVE, DF3_HandleGetFloat_SABERACTIVE },
	{ SET_INVISIBLE, DF3_HandleGetFloat_INVISIBLE },
	{ SET_VAMPIRE, DF3_HandleGetFloat_VAMPIRE },
	{ SET_FORCE_INVINCIBLE, DF3_HandleGetFloat_FORCE_INVINCIBLE },
	{ SET_VIDEO_FADE_IN, DF3_HandleGetFloat_VIDEO_FADE_IN },
	{ SET_VIDEO_FADE_OUT, DF3_HandleGetFloat_VIDEO_FADE_OUT },
	{ SET_PLAYER_LOCKED, DF3_HandleGetFloat_PLAYER_LOCKED },
	{ SET_LOCK_PLAYER_WEAPONS, DF3_HandleGetFloat_LOCK_PLAYER_WEAPONS },
	{ SET_NO_IMPACT_DAMAGE, DF3_HandleGetFloat_NO_IMPACT_DAMAGE },
	{ SET_NO_KNOCKBACK, DF3_HandleGetFloat_NO_KNOCKBACK },
	{ SET_ALT_FIRE, DF3_HandleGetFloat_ALT_FIRE },
	{ SET_INVINCIBLE, DF3_HandleGetFloat_INVINCIBLE },
	{ SET_NO_COMBAT_TALK, DF3_HandleGetFloat_NO_COMBAT_TALK },
	{ SET_NO_ALERT_TALK, DF3_HandleGetFloat_NO_ALERT_TALK },
	{ SET_USE_CP_NEAREST, DF3_HandleGetFloat_USE_CP_NEAREST },
	{ SET_DISMEMBERABLE, DF3_HandleGetFloat_DISMEMBERABLE },
	{ SET_NO_FORCE, DF3_HandleGetFloat_NO_FORCE },
	{ SET_NO_ACROBATICS, DF3_HandleGetFloat_NO_ACROBATICS },
	{ SET_USE_SUBTITLES, DF3_HandleGetFloat_USE_SUBTITLES },
	{ SET_NO_FALLTODEATH, DF3_HandleGetFloat_NO_FALLTODEATH },
	{ SET_MORELIGHT, DF3_HandleGetFloat_MORELIGHT },
	{ SET_DISABLE_SHADER_ANIM, DF3_HandleGetFloat_DISABLE_SHADER_ANIM },
	{ SET_SHADER_ANIM, DF3_HandleGetFloat_SHADER_ANIM },
	{ SET_OBJECTIVE_LIGHTSIDE, DF3_HandleGetFloat_OBJECTIVE_LIGHTSIDE },
};

static GetFloatHandlerFn DF3_LookupGetFloatHandler( int toGet )
{
	static GetFloatHandlerFn table[SET_];
	static bool initialized = false;
	if ( !initialized )
	{
		for ( const GetFloatDispatchEntry &e : kGetFloatEntries )
		{
			if ( e.id >= 0 && e.id < SET_ )
			{
				table[e.id] = e.fn;
			}
		}
		initialized = true;
	}
	return ( toGet >= 0 && toGet < SET_ ) ? table[toGet] : nullptr;
}

int CDf3GameInterface::GetFloat( int entID, const char *name, float *value )
{
	gentity_t *ent = &g_entities[entID];
	if ( !ent )
	{
		return false;
	}
	if ( strlen( name ) > 5 && !Q_stricmpn( name, "cvar_", 5 ) )
	{
		*value = static_cast<float>( gi.Cvar_VariableIntegerValue( name + 5 ) );
		return true;
	}
	const int toGet = GetIDForString( setTable, name );
	if ( GetFloatHandlerFn fn = DF3_LookupGetFloatHandler( toGet ) )
	{
		return fn( this, entID, ent, toGet, value );
	}
	if ( VariableDeclared( name ) != VTYPE_FLOAT )
	{
		return false;
	}
	return GetFloatVariable( name, value );
}

static int DF3_HandleGetVector_PARM1( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, vec3_t value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		VectorClear( value );
		sscanf( ent->parms->parm[toGet - SET_PARM1], "%f %f %f", &value[0], &value[1], &value[2] );
		return true;

	return true;
}

static int DF3_HandleGetVector_ORIGIN( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, vec3_t value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		VectorCopy(ent->currentOrigin, value);
		return true;

	return true;
}

static int DF3_HandleGetVector_ANGLES( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, vec3_t value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		VectorCopy(ent->currentAngles, value);
		return true;

	return true;
}


static const GetVectorDispatchEntry kGetVectorEntries[] =
{
	{ SET_PARM1, DF3_HandleGetVector_PARM1 },
	{ SET_PARM2, DF3_HandleGetVector_PARM1 },
	{ SET_PARM3, DF3_HandleGetVector_PARM1 },
	{ SET_PARM4, DF3_HandleGetVector_PARM1 },
	{ SET_PARM5, DF3_HandleGetVector_PARM1 },
	{ SET_PARM6, DF3_HandleGetVector_PARM1 },
	{ SET_PARM7, DF3_HandleGetVector_PARM1 },
	{ SET_PARM8, DF3_HandleGetVector_PARM1 },
	{ SET_PARM9, DF3_HandleGetVector_PARM1 },
	{ SET_PARM10, DF3_HandleGetVector_PARM1 },
	{ SET_PARM11, DF3_HandleGetVector_PARM1 },
	{ SET_PARM12, DF3_HandleGetVector_PARM1 },
	{ SET_PARM13, DF3_HandleGetVector_PARM1 },
	{ SET_PARM14, DF3_HandleGetVector_PARM1 },
	{ SET_PARM15, DF3_HandleGetVector_PARM1 },
	{ SET_PARM16, DF3_HandleGetVector_PARM1 },
	{ SET_ORIGIN, DF3_HandleGetVector_ORIGIN },
	{ SET_ANGLES, DF3_HandleGetVector_ANGLES },
};

static GetVectorHandlerFn DF3_LookupGetVectorHandler( int toGet )
{
	static GetVectorHandlerFn table[SET_];
	static bool initialized = false;
	if ( !initialized )
	{
		for ( const GetVectorDispatchEntry &e : kGetVectorEntries )
		{
			if ( e.id >= 0 && e.id < SET_ )
			{
				table[e.id] = e.fn;
			}
		}
		initialized = true;
	}
	return ( toGet >= 0 && toGet < SET_ ) ? table[toGet] : nullptr;
}

int CDf3GameInterface::GetVector( int entID, const char *name, vec3_t value )
{
	gentity_t *ent = &g_entities[entID];
	if ( !ent )
	{
		return false;
	}
	const int toGet = GetIDForString( setTable, name );
	if ( GetVectorHandlerFn fn = DF3_LookupGetVectorHandler( toGet ) )
	{
		return fn( this, entID, ent, toGet, value );
	}
	if ( VariableDeclared( name ) != VTYPE_VECTOR )
	{
		return false;
	}
	return GetVectorVariable( name, value );
}

static int DF3_HandleGetString_ANIM_BOTH( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (char *) DF3_GetAnimBoth( ent );

		if ( VALIDSTRING( *value ) == false )
			return false;

		return true;

	return true;
}

static int DF3_HandleGetString_PARM1( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->parms )
		{
			*value = (char *) ent->parms->parm[toGet - SET_PARM1];
		}
		else
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetString: invalid ent %s has no parms!\n", ent->targetname );
			return false;
		}
		return true;

	return true;
}

static int DF3_HandleGetString_LOCATION( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = G_GetLocationForEnt( ent );
		if ( !value || !value[0] )
		{
			return false;
		}
		return true;

	//# #sep Scripts and other file paths
	return true;
}

static int DF3_HandleGetString_SPAWNSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_SPAWN];
		return true;
	return true;
}

static int DF3_HandleGetString_USESCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_USE];
		return true;
	return true;
}

static int DF3_HandleGetString_AWAKESCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_AWAKE];
		return true;
	return true;
}

static int DF3_HandleGetString_ANGERSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_ANGER];
		return true;
	return true;
}

static int DF3_HandleGetString_ATTACKSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_ATTACK];
		return true;
	return true;
}

static int DF3_HandleGetString_VICTORYSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_VICTORY];
		return true;
	return true;
}

static int DF3_HandleGetString_LOSTENEMYSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_LOSTENEMY];
		return true;
	return true;
}

static int DF3_HandleGetString_PAINSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_PAIN];
		return true;
	return true;
}

static int DF3_HandleGetString_FLEESCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_FLEE];
		return true;
	return true;
}

static int DF3_HandleGetString_DEATHSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_DEATH];
		return true;
	return true;
}

static int DF3_HandleGetString_DELAYEDSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_DELAYED];
		return true;
	return true;
}

static int DF3_HandleGetString_BLOCKEDSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_BLOCKED];
		return true;
	return true;
}

static int DF3_HandleGetString_FFIRESCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_FFIRE];
		return true;
	return true;
}

static int DF3_HandleGetString_FFDEATHSCRIPT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->behaviorSet[BSET_FFDEATH];
		return true;

	//# #sep Standard strings
	return true;
}

static int DF3_HandleGetString_ENEMY( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->enemy != nullptr )
		{
			*value = ent->enemy->targetname;
		}
		else return false;
		return true;
	return true;
}

static int DF3_HandleGetString_LEADER( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_LEADER, %s not a client\n", ent->targetname );
			return false;
		}
		else if ( ent->client->leader )
		{
			*value = ent->client->leader->targetname;
		}
		else return false;
		return true;
	return true;
}

static int DF3_HandleGetString_TARGETNAME( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->targetname;
		return true;
	return true;
}

static int DF3_HandleGetString_PAINTARGET( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->paintarget;
		return true;
	return true;
}

static int DF3_HandleGetString_CAMERA_GROUP( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = ent->cameraGroup;
		return true;
	return true;
}

static int DF3_HandleGetString_LOOK_TARGET( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_LOOK_TARGET, %s not a client\n", ent->targetname );
			return false;
		}
		else
		{
			gentity_t *lookTarg = &g_entities[ent->client->renderInfo.lookTarget];
			if ( lookTarg != nullptr )
			{
				*value = lookTarg->targetname;
			}
			else return false;
		}
		return true;
	return true;
}

static int DF3_HandleGetString_WEAPON( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_WEAPON, %s not a client\n", ent->targetname );
			return false;
		}
		else
		{
			*value = (char *)GetStringForID( WPTable, ent->client->ps.weapon );
		}
		return true;

	return true;
}

static int DF3_HandleGetString_ITEM( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent->client == nullptr )
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_ITEM, %s not a client\n", ent->targetname );
			return false;
		}
		else
		{
		//	*value = (char *)GetStringForID( WPTable, ent->client->ps.weapon );
		}
		return true;
	return true;
}

static int DF3_HandleGetString_MUSIC_STATE( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		*value = (char *)GetStringForID( DMSTable, level.dmState );
		return true;
	//The below cannot be gotten
	return true;
}

static int DF3_HandleGetString_NAVGOAL( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_NAVGOAL not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetString_VIEWTARGET( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_VIEWTARGET not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetString_WATCHTARGET( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		if ( ent && ent->NPC && ent->NPC->watchTarget )
		{
			*value = ent->NPC->watchTarget->targetname;
		}
		else
		{
			self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_WATCHTARGET no watchTarget!\n" );
			return false;
		}
		return true;
	return true;
}

static int DF3_HandleGetString_VIEWENTITY( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_VIEWENTITY not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetString_CENTERTEXTCOLOR( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_CENTERTEXTCOLOR not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetString_COPY_ORIGIN( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_COPY_ORIGIN not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetString_VIDEO_PLAY( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_VIDEO_PLAY not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetString_LOCKYAW( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_LOCKYAW not implemented\n" );
		return false;
		return true;
	return true;
}

static int DF3_HandleGetString_CENTERTEXT( CDf3GameInterface *self, int entID, gentity_t *ent, int toGet, char ** value )
{
	(void)self; (void)entID; (void)ent; (void)toGet; (void)value;
		self->DebugPrint( IGameInterface::WL_WARNING, "GetString: SET_CENTERTEXT not implemented\n" );
		return false;
		return true;

	return true;
}


static const GetStringDispatchEntry kGetStringEntries[] =
{
	{ SET_ANIM_BOTH, DF3_HandleGetString_ANIM_BOTH },
	{ SET_PARM1, DF3_HandleGetString_PARM1 },
	{ SET_PARM2, DF3_HandleGetString_PARM1 },
	{ SET_PARM3, DF3_HandleGetString_PARM1 },
	{ SET_PARM4, DF3_HandleGetString_PARM1 },
	{ SET_PARM5, DF3_HandleGetString_PARM1 },
	{ SET_PARM6, DF3_HandleGetString_PARM1 },
	{ SET_PARM7, DF3_HandleGetString_PARM1 },
	{ SET_PARM8, DF3_HandleGetString_PARM1 },
	{ SET_PARM9, DF3_HandleGetString_PARM1 },
	{ SET_PARM10, DF3_HandleGetString_PARM1 },
	{ SET_PARM11, DF3_HandleGetString_PARM1 },
	{ SET_PARM12, DF3_HandleGetString_PARM1 },
	{ SET_PARM13, DF3_HandleGetString_PARM1 },
	{ SET_PARM14, DF3_HandleGetString_PARM1 },
	{ SET_PARM15, DF3_HandleGetString_PARM1 },
	{ SET_PARM16, DF3_HandleGetString_PARM1 },
	{ SET_LOCATION, DF3_HandleGetString_LOCATION },
	{ SET_SPAWNSCRIPT, DF3_HandleGetString_SPAWNSCRIPT },
	{ SET_USESCRIPT, DF3_HandleGetString_USESCRIPT },
	{ SET_AWAKESCRIPT, DF3_HandleGetString_AWAKESCRIPT },
	{ SET_ANGERSCRIPT, DF3_HandleGetString_ANGERSCRIPT },
	{ SET_ATTACKSCRIPT, DF3_HandleGetString_ATTACKSCRIPT },
	{ SET_VICTORYSCRIPT, DF3_HandleGetString_VICTORYSCRIPT },
	{ SET_LOSTENEMYSCRIPT, DF3_HandleGetString_LOSTENEMYSCRIPT },
	{ SET_PAINSCRIPT, DF3_HandleGetString_PAINSCRIPT },
	{ SET_FLEESCRIPT, DF3_HandleGetString_FLEESCRIPT },
	{ SET_DEATHSCRIPT, DF3_HandleGetString_DEATHSCRIPT },
	{ SET_DELAYEDSCRIPT, DF3_HandleGetString_DELAYEDSCRIPT },
	{ SET_BLOCKEDSCRIPT, DF3_HandleGetString_BLOCKEDSCRIPT },
	{ SET_FFIRESCRIPT, DF3_HandleGetString_FFIRESCRIPT },
	{ SET_FFDEATHSCRIPT, DF3_HandleGetString_FFDEATHSCRIPT },
	{ SET_ENEMY, DF3_HandleGetString_ENEMY },
	{ SET_LEADER, DF3_HandleGetString_LEADER },
	{ SET_TARGETNAME, DF3_HandleGetString_TARGETNAME },
	{ SET_PAINTARGET, DF3_HandleGetString_PAINTARGET },
	{ SET_CAMERA_GROUP, DF3_HandleGetString_CAMERA_GROUP },
	{ SET_LOOK_TARGET, DF3_HandleGetString_LOOK_TARGET },
	{ SET_WEAPON, DF3_HandleGetString_WEAPON },
	{ SET_ITEM, DF3_HandleGetString_ITEM },
	{ SET_MUSIC_STATE, DF3_HandleGetString_MUSIC_STATE },
	{ SET_NAVGOAL, DF3_HandleGetString_NAVGOAL },
	{ SET_VIEWTARGET, DF3_HandleGetString_VIEWTARGET },
	{ SET_WATCHTARGET, DF3_HandleGetString_WATCHTARGET },
	{ SET_VIEWENTITY, DF3_HandleGetString_VIEWENTITY },
	{ SET_CENTERTEXTCOLOR, DF3_HandleGetString_CENTERTEXTCOLOR },
	{ SET_COPY_ORIGIN, DF3_HandleGetString_COPY_ORIGIN },
	{ SET_VIDEO_PLAY, DF3_HandleGetString_VIDEO_PLAY },
	{ SET_LOCKYAW, DF3_HandleGetString_LOCKYAW },
	{ SET_CENTERTEXT, DF3_HandleGetString_CENTERTEXT },
};

static GetStringHandlerFn DF3_LookupGetStringHandler( int toGet )
{
	static GetStringHandlerFn table[SET_];
	static bool initialized = false;
	if ( !initialized )
	{
		for ( const GetStringDispatchEntry &e : kGetStringEntries )
		{
			if ( e.id >= 0 && e.id < SET_ )
			{
				table[e.id] = e.fn;
			}
		}
		initialized = true;
	}
	return ( toGet >= 0 && toGet < SET_ ) ? table[toGet] : nullptr;
}

int CDf3GameInterface::GetString( int entID, const char *name, char **value )
{
	gentity_t *ent = &g_entities[entID];
	if ( !ent )
	{
		return false;
	}
	if ( strlen( name ) > 5 && !Q_stricmpn( name, "cvar_", 5 ) )
	{
		*value = CopyCvarValue( name + 5 );
		return true;
	}
	const int toGet = GetIDForString( setTable, name );
	if ( GetStringHandlerFn fn = DF3_LookupGetStringHandler( toGet ) )
	{
		return fn( this, entID, ent, toGet, value );
	}
	if ( VariableDeclared( name ) != VTYPE_STRING )
	{
		return false;
	}
	return GetStringVariable( name, const_cast<const char **>( value ) );
}



//Save / Load functions
df3::ISavedGame* CDf3GameInterface::get_saved_game_file()
{
	return ::gi.saved_game;
}

int		CDf3GameInterface::IsFrozen( int entID )
{
	return (g_entities[entID].svFlags & SVF_ICARUS_FREEZE) != 0;
}

//////////////////////////////////////////////////////////////////////////
/*				END Quake 3 Interface Declarations END					*/
//////////////////////////////////////////////////////////////////////////
