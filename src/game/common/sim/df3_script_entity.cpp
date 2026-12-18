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

// AI-05: DF3 script entity/state/mover interface and table-driven Set() dispatch.

#include "core/cinematic_skip.h"
#include "sim/df3_script_internal.h"
#include "sim/g_physics_props.h"
#include "sim/g_functions.h"
#include "sim/g_rpg.h"
#include "sim/anims.h"
#include "sim/b_local.h"
#include "sim/events.h"
#include "cgame/cg_camera.h"
#include "sim/objectives.h"
#include "sim/g_roff.h"
#include "cgame/cg_local.h"
#include "sim/wp_saber.h"
#include "sim/g_vehicles.h"
#include "sim/game_defs.h"
#include "sim/g_game_hooks.h"
#include "script/game_script.h"
#include "core/game_desc.h"

extern void InitMover( gentity_t *ent );
extern void MatchTeam( gentity_t *teamLeader, int moverState, int64_t time );
extern void ChangeWeapon( gentity_t *ent, int newWeapon );
extern char *G_GetLocationForEnt( gentity_t *ent );
extern void NPC_BSSearchStart( int homeWp, bState_t bState );
extern void InitMoverTrData( gentity_t *ent );
extern cvar_t *g_timescale;
extern cvar_t *g_fastVoiceClock;
extern void G_SetEnemy( gentity_t *self, gentity_t *enemy );
static void DF3_SetWeapon (int entID, const char *wp_name);
static void DF3_SetItem (int entID, const char *item_name);
extern void CG_ChangeWeapon( int num );
extern int	TAG_GetOrigin2( const char *owner, const char *name, vec3_t origin );
extern void G_PlayDoorLoopSound( gentity_t *ent );
extern void G_PlayDoorSound( gentity_t *ent, int type );
extern void NPC_SetLookTarget( gentity_t *self, int entNum, int64_t clearTime );
extern void NPC_ClearLookTarget( gentity_t *self );
extern void WP_SetSaber( gentity_t *ent, int saberNum, const char *saberName );
extern qboolean PM_HasAnimation( gentity_t *ent, int animation );
extern void G_GetBoltPosition( gentity_t *self, int boltIndex, vec3_t pos, int modelIndex = 0 );
extern qboolean G_DoDismemberment( gentity_t *self, vec3_t point, int mod, int damage, int hitLoc, qboolean force = qfalse );

extern int	BMS_START;
extern int	BMS_MID;
extern int	BMS_END;
extern cvar_t	*g_skippingcin;

extern qboolean	stop_icarus;
extern void G_PlayerGuiltDeath( void );
extern qboolean SpotWouldTelefrag2( gentity_t *mover, vec3_t dest );
extern void misc_model_breakable_gravity_init( gentity_t *ent, qboolean dropToFloor );
extern void PM_SetLegsAnimTimer( gentity_t *ent, int64_t *legsAnimTimer, int64_t time );
extern void PM_SetTorsoAnimTimer( gentity_t *ent, int64_t *torsoAnimTimer, int64_t time );
extern qboolean G_ClearViewEntity( gentity_t *ent );
extern void G_SetViewEntity( gentity_t *self, gentity_t *viewEntity );
extern qboolean G_InventorySelectable( int index, gentity_t *other );
static void DF3_SetDYaw( int entID, float yaw );


#define stringIDExpand(str, strEnum)	{ str, strEnum }, ENUM2STRING(strEnum)

stringID_table_t BSTable[] =
{
	ENUM2STRING(BS_DEFAULT),//# default behavior for that NPC
	ENUM2STRING(BS_ADVANCE_FIGHT),//# Advance to captureGoal and shoot enemies if you can
	ENUM2STRING(BS_SLEEP),//# Play awake script when startled by sound
	ENUM2STRING(BS_FOLLOW_LEADER),//# Follow your leader and shoot any enemies you come across
	ENUM2STRING(BS_JUMP),//# Face navgoal and jump to it.
	ENUM2STRING(BS_SEARCH),//# Using current waypoint as a base), search the immediate branches of waypoints for enemies
	ENUM2STRING(BS_WANDER),//# Wander down random waypoint paths
	ENUM2STRING(BS_NOCLIP),//# Moves through walls), etc.
	ENUM2STRING(BS_REMOVE),//# Waits for player to leave PVS then removes itself
	ENUM2STRING(BS_CINEMATIC),//# Does nothing but face it's angles and move to a goal if it has one
	ENUM2STRING(BS_FLEE),//# Run toward the nav goal, avoiding danger
	//the rest are internal only
	{ "",				-1 }
};



stringID_table_t BSETTable[] =
{
	ENUM2STRING(BSET_SPAWN),//# script to use when first spawned
	ENUM2STRING(BSET_USE),//# script to use when used
	ENUM2STRING(BSET_AWAKE),//# script to use when awoken/startled
	ENUM2STRING(BSET_ANGER),//# script to use when aquire an enemy
	ENUM2STRING(BSET_ATTACK),//# script to run when you attack
	ENUM2STRING(BSET_VICTORY),//# script to run when you kill someone
	ENUM2STRING(BSET_LOSTENEMY),//# script to run when you can't find your enemy
	ENUM2STRING(BSET_PAIN),//# script to use when take pain
	ENUM2STRING(BSET_FLEE),//# script to use when take pain below 50% of health
	ENUM2STRING(BSET_DEATH),//# script to use when killed
	ENUM2STRING(BSET_DELAYED),//# script to run when self->delayScriptTime is reached
	ENUM2STRING(BSET_BLOCKED),//# script to run when blocked by a friendly NPC or player
	ENUM2STRING(BSET_BUMPED),//# script to run when bumped into a friendly NPC or player (can set bumpRadius)
	ENUM2STRING(BSET_STUCK),//# script to run when blocked by a wall
	ENUM2STRING(BSET_FFIRE),//# script to run when player shoots their own teammates
	ENUM2STRING(BSET_FFDEATH),//# script to run when player kills a teammate
	stringIDExpand("", BSET_INVALID),
	{ "",				-1 }
};

stringID_table_t WPTable[] =
{
	{ "NULL", WP_NONE },
	ENUM2STRING(WP_NONE),
	// Player weapons
	ENUM2STRING(WP_SABER),				 // NOTE: lots of code assumes this is the first weapon (... which is crap) so be careful -Ste.
	ENUM2STRING(WP_BLASTER_PISTOL),
	ENUM2STRING(WP_BLASTER),
	ENUM2STRING(WP_DISRUPTOR),
	ENUM2STRING(WP_BOWCASTER),
	ENUM2STRING(WP_REPEATER),
	ENUM2STRING(WP_DEMP2),
	ENUM2STRING(WP_FLECHETTE),
	ENUM2STRING(WP_ROCKET_LAUNCHER),
	ENUM2STRING(WP_THERMAL),
	ENUM2STRING(WP_TRIP_MINE),
	ENUM2STRING(WP_DET_PACK),
	ENUM2STRING(WP_CONCUSSION),
	ENUM2STRING(WP_MELEE),			// Any ol' melee attack
	//NOTE: player can only have up to 16 weapons), anything after that is enemy only
	ENUM2STRING(WP_STUN_BATON),
	// NPC enemy weapons
	ENUM2STRING(WP_BRYAR_PISTOL),
	ENUM2STRING(WP_EMPLACED_GUN),
	ENUM2STRING(WP_BOT_LASER),		// Probe droid	- Laser blast
	ENUM2STRING(WP_TURRET),			// turret guns
	ENUM2STRING(WP_ATST_MAIN),
	ENUM2STRING(WP_ATST_SIDE),
	ENUM2STRING(WP_TIE_FIGHTER),
	ENUM2STRING(WP_RAPID_FIRE_CONC),
	ENUM2STRING(WP_JAWA),
	ENUM2STRING(WP_TUSKEN_RIFLE),
	ENUM2STRING(WP_TUSKEN_STAFF),
	ENUM2STRING(WP_SCEPTER),
	ENUM2STRING(WP_NOGHRI_STICK),
	{ "", 0 }
};

static stringID_table_t INVTable[] =
{
	ENUM2STRING(INV_ELECTROBINOCULARS),
	ENUM2STRING(INV_BACTA_CANISTER),
	ENUM2STRING(INV_SEEKER),
	ENUM2STRING(INV_LIGHTAMP_GOGGLES),
	ENUM2STRING(INV_SENTRY),
	{ "", 0 }
};


stringID_table_t DMSTable[] =
{
	{ "NULL",-1 },
	ENUM2STRING(DM_AUTO),	//# let the game determine the dynamic music as normal
	ENUM2STRING(DM_SILENCE),	//# stop the music
	ENUM2STRING(DM_EXPLORE),	//# force the exploration music to play
	ENUM2STRING(DM_ACTION),	//# force the action music to play
	ENUM2STRING(DM_BOSS),	//# force the boss battle music to play (if there is any)
	ENUM2STRING(DM_DEATH),	//# force the "player dead" music to play
	ENUM2STRING(DM_TENSION),
	ENUM2STRING(DM_SETPIECE),
	{ "", -1 }
};

stringID_table_t teamTable[] =
{
	ENUM2STRING(TEAM_FREE),
	ENUM2STRING(TEAM_PLAYER),
	ENUM2STRING(TEAM_ENEMY),
	ENUM2STRING(TEAM_NEUTRAL),
	{ "", TEAM_FREE },
};


stringID_table_t setTable[] =
{
	ENUM2STRING(SET_SPAWNSCRIPT),//0
	ENUM2STRING(SET_USESCRIPT),
	ENUM2STRING(SET_AWAKESCRIPT),
	ENUM2STRING(SET_ANGERSCRIPT),
	ENUM2STRING(SET_ATTACKSCRIPT),
	ENUM2STRING(SET_VICTORYSCRIPT),
	ENUM2STRING(SET_PAINSCRIPT),
	ENUM2STRING(SET_FLEESCRIPT),
	ENUM2STRING(SET_DEATHSCRIPT),
	ENUM2STRING(SET_DELAYEDSCRIPT),
	ENUM2STRING(SET_BLOCKEDSCRIPT),
	ENUM2STRING(SET_FFIRESCRIPT),
	ENUM2STRING(SET_FFDEATHSCRIPT),
	ENUM2STRING(SET_MINDTRICKSCRIPT),
	ENUM2STRING(SET_NO_MINDTRICK),
	ENUM2STRING(SET_ORIGIN),
	ENUM2STRING(SET_ANGLES),
	ENUM2STRING(SET_XVELOCITY),
	ENUM2STRING(SET_ZVELOCITY),
	ENUM2STRING(SET_Z_OFFSET),
	ENUM2STRING(SET_ENEMY),
	ENUM2STRING(SET_LEADER),
	ENUM2STRING(SET_NAVGOAL),
	ENUM2STRING(SET_ANIM_UPPER),
	ENUM2STRING(SET_ANIM_LOWER),
	ENUM2STRING(SET_ANIM_BOTH),
	ENUM2STRING(SET_ANIM_HOLDTIME_LOWER),
	ENUM2STRING(SET_ANIM_HOLDTIME_UPPER),
	ENUM2STRING(SET_ANIM_HOLDTIME_BOTH),
	ENUM2STRING(SET_PLAYER_TEAM),
	ENUM2STRING(SET_ENEMY_TEAM),
	ENUM2STRING(SET_BEHAVIOR_STATE),
	ENUM2STRING(SET_HEALTH),
	ENUM2STRING(SET_ARMOR),
	ENUM2STRING(SET_DEFAULT_BSTATE),
	ENUM2STRING(SET_DPITCH),
	ENUM2STRING(SET_DYAW),
	ENUM2STRING(SET_COPY_ORIGIN),
	ENUM2STRING(SET_VIEWTARGET),
	ENUM2STRING(SET_WEAPON),
	ENUM2STRING(SET_ITEM),
	ENUM2STRING(SET_WALKSPEED),
	ENUM2STRING(SET_RUNSPEED),
	ENUM2STRING(SET_YAWSPEED),
	ENUM2STRING(SET_AGGRESSION),
	ENUM2STRING(SET_AIM),
	ENUM2STRING(SET_GRAVITY),
	ENUM2STRING(SET_IGNOREPAIN),
	ENUM2STRING(SET_IGNOREENEMIES),
	ENUM2STRING(SET_IGNOREALERTS),
	ENUM2STRING(SET_DONTSHOOT),
	ENUM2STRING(SET_DONTFIRE),
	ENUM2STRING(SET_LOCKED_ENEMY),
	ENUM2STRING(SET_NOTARGET),
	ENUM2STRING(SET_CROUCHED),
	ENUM2STRING(SET_WALKING),
	ENUM2STRING(SET_RUNNING),
	ENUM2STRING(SET_CHASE_ENEMIES),
	ENUM2STRING(SET_LOOK_FOR_ENEMIES),
	ENUM2STRING(SET_FACE_MOVE_DIR),
	ENUM2STRING(SET_ALT_FIRE),
	ENUM2STRING(SET_DONT_FLEE),
	ENUM2STRING(SET_FORCED_MARCH),
	ENUM2STRING(SET_NO_COMBAT_TALK),
	ENUM2STRING(SET_NO_ALERT_TALK),
	ENUM2STRING(SET_UNDYING),
	ENUM2STRING(SET_DISABLE_SHADER_ANIM),
	ENUM2STRING(SET_SHADER_ANIM),
	ENUM2STRING(SET_INVINCIBLE),
	ENUM2STRING(SET_NOAVOID),
	ENUM2STRING(SET_SHOOTDIST),
	ENUM2STRING(SET_TARGETNAME),
	ENUM2STRING(SET_LOCATION),
	ENUM2STRING(SET_PAINTARGET),
	ENUM2STRING(SET_TIMESCALE),
	ENUM2STRING(SET_VISRANGE),
	ENUM2STRING(SET_EARSHOT),
	ENUM2STRING(SET_DELAYSCRIPTTIME),
	ENUM2STRING(SET_FORWARDMOVE),
	ENUM2STRING(SET_LOCKYAW),
	ENUM2STRING(SET_SOLID),
	ENUM2STRING(SET_CAMERA_GROUP),
	ENUM2STRING(SET_CAMERA_GROUP_Z_OFS),
	ENUM2STRING(SET_LOOK_TARGET),
	ENUM2STRING(SET_ADDRHANDBOLT_MODEL),
	ENUM2STRING(SET_REMOVERHANDBOLT_MODEL),
	ENUM2STRING(SET_ADDLHANDBOLT_MODEL),
	ENUM2STRING(SET_REMOVELHANDBOLT_MODEL),
	ENUM2STRING(SET_FACENORMAL),
	ENUM2STRING(SET_FACEEYESCLOSED),
	ENUM2STRING(SET_FACEEYESOPENED),
	ENUM2STRING(SET_CENTERTEXT),
	ENUM2STRING(SET_CENTERTEXTCOLOR),
	ENUM2STRING(SET_PLAYER_USABLE),
	ENUM2STRING(SET_STARTFRAME),
	ENUM2STRING(SET_ENDFRAME),
	ENUM2STRING(SET_ANIMFRAME),
	ENUM2STRING(SET_LOOP_ANIM),
	ENUM2STRING(SET_NO_KNOCKBACK),
	ENUM2STRING(SET_INVISIBLE),
	ENUM2STRING(SET_VAMPIRE),
	ENUM2STRING(SET_FORCE_INVINCIBLE),
	ENUM2STRING(SET_PLAYER_LOCKED),
	ENUM2STRING(SET_LOCK_PLAYER_WEAPONS),
	ENUM2STRING(SET_NO_IMPACT_DAMAGE),
	ENUM2STRING(SET_PARM1),
	ENUM2STRING(SET_PARM2),
	ENUM2STRING(SET_PARM3),
	ENUM2STRING(SET_PARM4),
	ENUM2STRING(SET_PARM5),
	ENUM2STRING(SET_PARM6),
	ENUM2STRING(SET_PARM7),
	ENUM2STRING(SET_PARM8),
	ENUM2STRING(SET_PARM9),
	ENUM2STRING(SET_PARM10),
	ENUM2STRING(SET_PARM11),
	ENUM2STRING(SET_PARM12),
	ENUM2STRING(SET_PARM13),
	ENUM2STRING(SET_PARM14),
	ENUM2STRING(SET_PARM15),
	ENUM2STRING(SET_PARM16),
	ENUM2STRING(SET_WAIT),
	ENUM2STRING(SET_COUNT),
	ENUM2STRING(SET_SHOT_SPACING),
	ENUM2STRING(SET_VIDEO_PLAY),
	ENUM2STRING(SET_VIDEO_FADE_IN),
	ENUM2STRING(SET_VIDEO_FADE_OUT),
	ENUM2STRING(SET_OBJECTIVE_SHOW),
	ENUM2STRING(SET_OBJECTIVE_HIDE),
	ENUM2STRING(SET_OBJECTIVE_SUCCEEDED),
	ENUM2STRING(SET_OBJECTIVE_SUCCEEDED_NO_UPDATE),
	ENUM2STRING(SET_OBJECTIVE_FAILED),
	ENUM2STRING(SET_MISSIONFAILED),
	ENUM2STRING(SET_FOLLOWDIST),
	ENUM2STRING(SET_SCALE),
	ENUM2STRING(SET_OBJECTIVE_LIGHTSIDE),
	ENUM2STRING(SET_WIDTH),
	ENUM2STRING(SET_CLOSINGCREDITS),
	ENUM2STRING(SET_SKILL),
	ENUM2STRING(SET_FORCE_HEAL_LEVEL),
	ENUM2STRING(SET_FORCE_JUMP_LEVEL),
	ENUM2STRING(SET_FORCE_SPEED_LEVEL),
	ENUM2STRING(SET_FORCE_PUSH_LEVEL),
	ENUM2STRING(SET_FORCE_PULL_LEVEL),
	ENUM2STRING(SET_FORCE_MINDTRICK_LEVEL),
	ENUM2STRING(SET_FORCE_GRIP_LEVEL),
	ENUM2STRING(SET_FORCE_LIGHTNING_LEVEL),
	ENUM2STRING(SET_SABER_THROW),
	ENUM2STRING(SET_SABER_DEFENSE),
	ENUM2STRING(SET_SABER_OFFENSE),
	ENUM2STRING(SET_FORCE_RAGE_LEVEL),
	ENUM2STRING(SET_FORCE_PROTECT_LEVEL),
	ENUM2STRING(SET_FORCE_ABSORB_LEVEL),
	ENUM2STRING(SET_FORCE_DRAIN_LEVEL),
	ENUM2STRING(SET_FORCE_SIGHT_LEVEL),
	ENUM2STRING(SET_DISMEMBER_LIMB),

	ENUM2STRING(SET_VIEWENTITY),
	ENUM2STRING(SET_WATCHTARGET),
	ENUM2STRING(SET_SABERACTIVE),

	ENUM2STRING(SET_SABER1BLADEON),
	ENUM2STRING(SET_SABER1BLADEOFF),
	ENUM2STRING(SET_SABER2BLADEON),
	ENUM2STRING(SET_SABER2BLADEOFF),

	ENUM2STRING(SET_DMG_BY_HEAVY_WEAP_ONLY),
	ENUM2STRING(SET_SHIELDED),
	ENUM2STRING(SET_NO_GROUPS),
	ENUM2STRING(SET_FIRE_WEAPON),
	ENUM2STRING(SET_SAFE_REMOVE),
	ENUM2STRING(SET_INACTIVE),
	ENUM2STRING(SET_FUNC_USABLE_VISIBLE),
	ENUM2STRING(SET_END_SCREENDISSOLVE),
	ENUM2STRING(SET_LOOPSOUND),
	ENUM2STRING(SET_SABER1),
	ENUM2STRING(SET_SABER2),
	ENUM2STRING(SET_SECURITY_KEY),
	ENUM2STRING(SET_DAMAGEENTITY),
	ENUM2STRING(SET_USE_CP_NEAREST),
	ENUM2STRING(SET_MORELIGHT),
	ENUM2STRING(SET_CINEMATIC_SKIPSCRIPT),
	ENUM2STRING(SET_RAILCENTERTRACKLOCKED),
	ENUM2STRING(SET_RAILCENTERTRACKUNLOCKED),
	ENUM2STRING(SET_NO_FORCE),
	ENUM2STRING(SET_NO_FALLTODEATH),
	ENUM2STRING(SET_DISMEMBERABLE),
	ENUM2STRING(SET_NO_ACROBATICS),
	ENUM2STRING(SET_MUSIC_STATE),
	ENUM2STRING(SET_USE_SUBTITLES),
	ENUM2STRING(SET_CLEAN_DAMAGING_ENTS),
	ENUM2STRING(SET_HUD),
	//JKA
	ENUM2STRING(SET_NO_PVS_CULL),
	ENUM2STRING(SET_CLOAK),
	ENUM2STRING(SET_RENDER_CULL_RADIUS),
	ENUM2STRING(SET_FORCE_HEAL),
	ENUM2STRING(SET_FORCE_PUSH),
	ENUM2STRING(SET_FORCE_PUSH_FAKE),
	ENUM2STRING(SET_FORCE_PULL),
	ENUM2STRING(SET_FORCE_GRIP),
	ENUM2STRING(SET_FORCE_LIGHTNING),
	ENUM2STRING(SET_FORCE_PROTECT),
	ENUM2STRING(SET_WINTER_GEAR),
	ENUM2STRING(SET_NO_ANGLES),
	ENUM2STRING(SET_SABER_ORIGIN),
	ENUM2STRING(SET_SKIN),
	ENUM2STRING(SET_HOLOGRAM),
	ENUM2STRING(SET_SPAWN_NPC),

	{ "",	SET_ }
};


vec4_t textcolor_caption;
vec4_t textcolor_center;
vec4_t textcolor_scroll;
qboolean player_locked = qfalse;
#define LEAN_NONE	0
#define LEAN_RIGHT	1
#define LEAN_LEFT	2
extern camera_t	client_camera;

void DF3_TaskIDSet( gentity_t *ent, taskID_t taskType, int taskID )
{
	if ( taskType < TID_CHAN_VOICE || taskType >= NUM_TIDS )
	{
		return;
	}

	//Might be stomping an old task, so complete and clear previous task if there was one
	G_TaskIDComplete( ent, taskType );

	ent->taskID[taskType] = taskID;
}

static void SetTextColor ( vec4_t textcolor,const char *color)
{

	if (Q_stricmp(color,"BLACK") == 0)
	{
		VectorCopy4( colorTable[CT_BLACK], textcolor );
	}
	else if (Q_stricmp(color,"RED") == 0)
	{
		VectorCopy4( colorTable[CT_RED], textcolor );
	}
	else if (Q_stricmp(color,"GREEN") == 0)
	{
		VectorCopy4( colorTable[CT_GREEN], textcolor );
	}
	else if (Q_stricmp(color,"YELLOW") == 0)
	{
		VectorCopy4( colorTable[CT_YELLOW], textcolor );
	}
	else if (Q_stricmp(color,"BLUE") == 0)
	{
		VectorCopy4( colorTable[CT_BLUE], textcolor );
	}
	else if (Q_stricmp(color,"CYAN") == 0)
	{
		VectorCopy4( colorTable[CT_CYAN], textcolor );
	}
	else if (Q_stricmp(color,"MAGENTA") == 0)
	{
		VectorCopy4( colorTable[CT_MAGENTA], textcolor );
	}
	else if (Q_stricmp(color,"WHITE") == 0)
	{
		VectorCopy4( colorTable[CT_WHITE], textcolor );
	}
	else
	{
		VectorCopy4( colorTable[CT_WHITE], textcolor );
	}

	return;
}

void G_TaskIDClear( int *taskID )
{
	*taskID = -1;
}

qboolean G_TaskIDPending( gentity_t *ent, taskID_t taskType )
{
	if ( ent->m_iIcarusID == df3::script::kInvalidVmId )
	{
		return qfalse;
	}

	if ( taskType < TID_CHAN_VOICE || taskType >= NUM_TIDS )
	{
		return qfalse;
	}

	if ( ent->taskID[taskType] >= 0 )//-1 is none
	{
		return qtrue;
	}

	return qfalse;
}

void G_TaskIDComplete( gentity_t *ent, taskID_t taskType )
{
	if ( taskType < TID_CHAN_VOICE || taskType >= NUM_TIDS )
	{
		return;
	}

	if ( ent->m_iIcarusID != df3::script::kInvalidVmId && G_TaskIDPending( ent, taskType ) )
	{//Complete it
		if ( df3::script::Vm *vm = df3::script::GetVm( false ) )
			vm->CompleteTask( ent->m_iIcarusID, ent->taskID[taskType] );

		//See if any other tasks have the name number and clear them so we don't complete more than once
		int	clearTask = ent->taskID[taskType];
		for ( int tid = 0; tid < NUM_TIDS; tid++ )
		{
			if ( ent->taskID[tid] == clearTask )
			{
				G_TaskIDClear( &ent->taskID[tid] );
			}
		}

		//clear it - should be cleared in for loop above
		//G_TaskIDClear( &ent->taskID[taskType] );
	}
	//otherwise, wasn't waiting for a task to complete anyway
}

static void DF3_SetObjective(const char *ObjEnum, int status)
{
	int objectiveID;
	gclient_t	*client;
	objectives_t	*objective;
	int				*objectivesShown;

	client = &level.clients[0];

	objectiveID = GetIDForString( objectiveTable, ObjEnum );
	objective = &client->sess.mission_objectives[objectiveID];
	objectivesShown = &client->sess.missionObjectivesShown;


	switch (status)
	{
	case SET_OBJ_HIDE :
		objective->display = (qboolean)(OBJECTIVE_HIDE != 0);
		break;
	case SET_OBJ_SHOW :
		objective->display = (qboolean)(OBJECTIVE_SHOW != 0);
		objectivesShown++;
		missionInfo_Updated = qtrue;	// Activate flashing text
		break;
	case SET_OBJ_PENDING :
		objective->status = OBJECTIVE_STAT_PENDING;
		if (objective->display != OBJECTIVE_HIDE)
		{
			objectivesShown++;
			missionInfo_Updated = qtrue;	// Activate flashing text
		}
		break;
	case SET_OBJ_SUCCEEDED :
		{
			const qboolean newlySucceeded = ( objective->status != OBJECTIVE_STAT_SUCCEEDED ) ? qtrue : qfalse;
			objective->status = OBJECTIVE_STAT_SUCCEEDED;
			if ( newlySucceeded )
			{
				G_RpgOnObjectiveSucceeded();
			}
		}
		if (objective->display != OBJECTIVE_HIDE)
		{
			objectivesShown++;
			missionInfo_Updated = qtrue;	// Activate flashing text
		}
		break;
	case SET_OBJ_FAILED :
		objective->status = OBJECTIVE_STAT_FAILED;
		if (objective->display != OBJECTIVE_HIDE)
		{
			objectivesShown++;
			missionInfo_Updated = qtrue;	// Activate flashing text
		}
		break;
	}

	Game_OnSetObjective( objectiveID, (qboolean)(status == SET_OBJ_FAILED) );
}

static void	DF3_SetMissionFailed(const char *TextEnum)
{
	gentity_t	*ent = &g_entities[0];

	if ( ent->health > 0 )
	{
		G_PlayerGuiltDeath();
	}
	ent->health = 0;
	//FIXME: what about other NPCs?  Scripts?

	// statusTextIndex is looked at on the client side.
	statusTextIndex = GetIDForString( missionFailedTable, TextEnum );
	cg.missionStatusShow = qtrue;
	if ( ent->client )
	{//hold this screen up for at least 2 seconds
		ent->client->respawnTime = level.time + DF3_MsToUs( 2000 );
	}
}

static void DF3_SetCenterTextColor ( const char *color)
{
	SetTextColor(textcolor_center,color);
}

static void DF3_SetAngles( int entID, vec3_t angles )
{
	gentity_t	*ent = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAngles: bad ent %d\n", entID);
		return;
	}
	G_PhysicsProps_AssertNotOwned( ent, "DF3_SetAngles" );

	if (ent->client)
	{
		SetClientViewAngle( ent, angles );
		if ( ent->NPC )
		{
			DF3_SetDYaw( entID, angles[YAW] );
		}
	}
	else
	{
		VectorCopy( angles, ent->s.angles );
		VectorCopy( angles, ent->s.apos.trBase );
		VectorCopy( angles, ent->currentAngles );
	}
	gi.linkentity( ent );
}

static void DF3_SetOrigin( int entID, vec3_t origin )
{
	gentity_t	*ent = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetOrigin: bad ent %d\n", entID);
		return;
	}
	G_PhysicsProps_AssertNotOwned( ent, "DF3_SetOrigin" );

	gi.unlinkentity (ent);

	if(ent->client)
	{
		VectorCopy(origin, ent->client->ps.origin);
		VectorCopy(origin, ent->currentOrigin);
		ent->client->ps.origin[2] += 1;

		VectorClear (ent->client->ps.velocity);
		ent->client->ps.pm_time = DF3_MsToUs( 160 );		// hold time
		ent->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;

		ent->client->ps.eFlags ^= EF_TELEPORT_BIT;

//		G_KillBox (ent);
	}
	else
	{
		G_SetOrigin( ent, origin );
	}

	gi.linkentity( ent );
}

void MoveOwner( gentity_t *self )
{
	self->nextthink = level.time + FRAMETIME;
	self->e_ThinkFunc = thinkF_G_FreeEntity;

	if ( !self->owner || !self->owner->inuse )
	{
		return;
	}

	if ( SpotWouldTelefrag2( self->owner, self->currentOrigin ) )
	{
		self->e_ThinkFunc = thinkF_MoveOwner;
	}
	else
	{
		G_SetOrigin( self->owner, self->currentOrigin );
		gi.linkentity( self->owner );
		G_TaskIDComplete( self->owner, TID_MOVE_NAV );
	}
}

static void DF3_SetCopyOrigin( int entID, const char *name )
{
	gentity_t	*found = G_Find( nullptr, FOFS(targetname), (char *) name);

	if(found)
	{
		DF3_SetOrigin( entID, found->currentOrigin );
		SetClientViewAngle( &g_entities[entID], found->s.angles );
	}
	else
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetCopyOrigin: ent %s not found!\n", name);
	}
}

static void DF3_SetVelocity( int entID, int axis, float speed )
{
	gentity_t	*found = &g_entities[entID];
	//FIXME: Not supported
	if(!found)
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetVelocity invalid entID %d\n", entID);
		return;
	}

	if(!found->client)
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetVelocity: not a client %d\n", entID);
		return;
	}

	//FIXME: add or set?
	found->client->ps.velocity[axis] += speed;

	found->client->ps.pm_time = DF3_MsToUs( 500 );
	found->client->ps.pm_flags |= PMF_TIME_KNOCKBACK;
}

static void DF3_SetNoGroups( int entID, qboolean noGroups )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoGroups: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoGroups: ent %s is not an NPC!\n", ent->targetname );
		return;
	}

	ent->NPC->scriptFlags = noGroups ? (ent->NPC->scriptFlags|SCF_NO_GROUPS) : (ent->NPC->scriptFlags&~SCF_NO_GROUPS);
}

void moverCallback( gentity_t *ent )
{
	//complete the task
	G_TaskIDComplete( ent, TID_MOVE_NAV );

	// play sound
	ent->s.loopSound = 0;//stop looping sound
	G_PlayDoorSound( ent, BMS_END );//play end sound

	if ( ent->moverState == MOVER_1TO2 )
	{//reached open
		// reached pos2
		MatchTeam( ent, MOVER_POS2, level.time );
		//SetMoverState( ent, MOVER_POS2, level.time );
	}
	else if ( ent->moverState == MOVER_2TO1 )
	{//reached closed
		MatchTeam( ent, MOVER_POS1, level.time );
		//SetMoverState( ent, MOVER_POS1, level.time );
		//close the portal
		if ( ent->svFlags & SVF_MOVER_ADJ_AREA_PORTALS )
		{
			gi.AdjustAreaPortalState( ent, qfalse );
		}
	}

	if ( ent->e_BlockedFunc == blockedF_Blocked_Mover )
	{
		ent->e_BlockedFunc = blockedF_NULL;
	}

	if ( !Q_stricmp( "misc_model_breakable", ent->classname ) && ent->physicsBounce )
	{//a gravity-affected model
		misc_model_breakable_gravity_init( ent, qfalse );
	}
}

void anglerCallback( gentity_t *ent )
{
	//Complete the task
	G_TaskIDComplete( ent, TID_ANGLE_FACE );

	// play sound
	ent->s.loopSound = 0;//stop looping sound
	G_PlayDoorSound( ent, BMS_END );//play end sound

	//Set the currentAngles, clear all movement
	VectorMA( ent->s.apos.trBase, DF3_UsToSecF( ent->s.apos.trDuration ), ent->s.apos.trDelta, ent->currentAngles );
	VectorCopy( ent->currentAngles, ent->s.apos.trBase );
	VectorClear( ent->s.apos.trDelta );
	ent->s.apos.trDuration = DF3_MsToUs( 1 );
	ent->s.apos.trType = TR_STATIONARY;
	ent->s.apos.trTime = level.time;

	//Stop thinking
	ent->e_ReachedFunc = reachedF_NULL;
	if ( ent->e_ThinkFunc == thinkF_anglerCallback )
	{
		ent->e_ThinkFunc = thinkF_NULL;
	}

	//link
	gi.linkentity( ent );
}

void moveAndRotateCallback( gentity_t *ent )
{
	//stop turning
	anglerCallback( ent );
	//stop moving
	moverCallback( ent );
}

void Blocked_Mover( gentity_t *ent, gentity_t *other ) {
	// remove anything other than a client -- no longer the case

	// don't remove security keys or goodie keys
	if ( (other->s.eType == ET_ITEM) && (other->item->giTag >= INV_GOODIE_KEY && other->item->giTag <= INV_SECURITY_KEY) )
	{
		// should we be doing anything special if a key blocks it... move it somehow..?
	}
	// if your not a client, or your a dead client remove yourself...
	else if ( other->s.number && (!other->client || (other->client && other->health <= 0 && other->contents == CONTENTS_CORPSE && !other->message)) )
	{
		if ( !df3::script::GetVm()->IsRunning( other->m_iIcarusID ) )
		{
			// if an item or weapon can we do a little explosion..?
			G_FreeEntity( other );
			return;
		}
	}

	if ( ent->damage ) {
		G_Damage( other, ent, ent, nullptr, nullptr, ent->damage, 0, MOD_CRUSH );
	}
}

static void DF3_Lerp2Origin( int taskID, int entID, vec3_t origin, float duration )
{
	gentity_t	*ent = &g_entities[entID];

	if(!ent)
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_Lerp2Origin: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || ent->NPC || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_Lerp2Origin: ent %d is NOT a mover!\n", entID);
		return;
	}

	if ( ent->s.eType != ET_MOVER )
	{
		ent->s.eType = ET_MOVER;
	}

	moverState_t moverState = ent->moverState;

	if ( moverState == MOVER_POS1 || moverState == MOVER_2TO1 )
	{
		VectorCopy( ent->currentOrigin, ent->pos1 );
		VectorCopy( origin, ent->pos2 );

		if ( moverState == MOVER_POS1 )
		{//open the portal
			if ( ent->svFlags & SVF_MOVER_ADJ_AREA_PORTALS )
			{
				gi.AdjustAreaPortalState( ent, qtrue );
			}
		}

		moverState = MOVER_1TO2;
	}
	else if ( moverState == MOVER_POS2 || moverState == MOVER_1TO2 )
	{
		VectorCopy( ent->currentOrigin, ent->pos2 );
		VectorCopy( origin, ent->pos1 );

		moverState = MOVER_2TO1;
	}

	InitMoverTrData( ent );	//FIXME: This will probably break normal things that are being moved...

	ent->s.pos.trDuration = DF3_MsFToUs( duration );

	// start it going
	MatchTeam( ent, moverState, level.time );
	//SetMoverState( ent, moverState, level.time );

	ent->e_ReachedFunc  = reachedF_moverCallback;
	if ( ent->damage )
	{
		ent->e_BlockedFunc = blockedF_Blocked_Mover;
	}
	if ( taskID != -1 )
	{
		DF3_TaskIDSet( ent, TID_MOVE_NAV, taskID );
	}
	// starting sound
	G_PlayDoorLoopSound( ent );//start looping sound
	G_PlayDoorSound( ent, BMS_START );	//play start sound

	gi.linkentity( ent );
}

static void DF3_SetOriginOffset( int entID, int axis, float offset )
{
	gentity_t	*ent = &g_entities[entID];

	if(!ent)
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetOriginOffset: invalid entID %d\n", entID);
		return;
	}
	G_PhysicsProps_AssertNotOwned( ent, "DF3_SetOriginOffset" );

	if ( ent->client || ent->NPC || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetOriginOffset: ent %d is NOT a mover!\n", entID);
		return;
	}

	vec3_t origin;
	VectorCopy( ent->s.origin, origin );
	origin[axis] += offset;
	float duration = 0;
	if ( ent->speed )
	{
		duration = fabs(offset)/fabs(ent->speed)*1000.0f;
	}
	DF3_Lerp2Origin( -1, entID, origin, duration );
}

static qboolean DF3_SetNavGoal( int entID, const char *name )
{
	gentity_t	*ent  = &g_entities[ entID ];
	vec3_t		goalPos;

	if ( !ent->health )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNavGoal: tried to set a navgoal (\"%s\") on a corpse! \"%s\"\n", name, ent->script_targetname );
		return qfalse;
	}
	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNavGoal: tried to set a navgoal (\"%s\") on a non-NPC: \"%s\"\n", name, ent->script_targetname );
		return qfalse;
	}
	if ( !ent->NPC->tempGoal )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNavGoal: tried to set a navgoal (\"%s\") on a dead NPC: \"%s\"\n", name, ent->script_targetname );
		return qfalse;
	}
	if ( !ent->NPC->tempGoal->inuse )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNavGoal: NPC's (\"%s\") navgoal is freed: \"%s\"\n", name, ent->script_targetname );
		return qfalse;
	}
	if( Q_stricmp( "null", name) == 0
		|| Q_stricmp( "NULL", name) == 0 )
	{
		ent->NPC->goalEntity = nullptr;
		G_TaskIDComplete( ent, TID_MOVE_NAV );
		return qfalse;
	}
	else
	{
		//Get the position of the goal
		if ( TAG_GetOrigin2( nullptr, name, goalPos ) == false )
		{
			gentity_t	*targ = G_Find(nullptr, FOFS(targetname), (char*)name);
			if ( !targ )
			{
				Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNavGoal: can't find NAVGOAL \"%s\"\n", name );
				return qfalse;
			}
			else
			{
				ent->NPC->goalEntity = targ;
				ent->NPC->goalRadius = sqrt(ent->maxs[0]+ent->maxs[0]) + sqrt(targ->maxs[0]+targ->maxs[0]);
				ent->NPC->aiFlags &= ~NPCAI_TOUCHED_GOAL;
				return qtrue;
			}
		}
		else
		{
			int	goalRadius = TAG_GetRadius( nullptr, name );
			NPC_SetMoveGoal( ent, goalPos, goalRadius, qtrue );
			//We know we want to clear the lastWaypoint here
			ent->NPC->goalEntity->lastWaypoint = WAYPOINT_NONE;
			ent->NPC->aiFlags &= ~NPCAI_TOUCHED_GOAL;
	#ifdef _DEBUG
			//this is *only* for debugging navigation
			ent->NPC->tempGoal->target = G_NewString( name );
	#endif// _DEBUG
		return qtrue;
		}
	}
	return qfalse;
}

static void SetLowerAnim( int entID, int animID)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "SetLowerAnim: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "SetLowerAnim: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	NPC_SetAnim(ent,SETANIM_LEGS,animID,SETANIM_FLAG_RESTART|SETANIM_FLAG_HOLD|SETANIM_FLAG_OVERRIDE);
}

static void SetUpperAnim ( int entID, int animID)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "SetUpperAnim: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "SetLowerAnim: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	NPC_SetAnim(ent,SETANIM_TORSO,animID,SETANIM_FLAG_RESTART|SETANIM_FLAG_HOLD|SETANIM_FLAG_OVERRIDE);
}

static qboolean DF3_SetAnimUpper( int entID, const char *anim_name )
{
	int			animID = 0;

	animID = GetIDForString( DF3_ANIM_TABLE, anim_name );

	if( animID == -1 )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAnimUpper: unknown animation sequence '%s'\n", anim_name );
		return qfalse;
	}

	if ( !PM_HasAnimation( &g_entities[entID], animID ) )
	{
		return qfalse;
	}

	SetUpperAnim( entID, animID );
	return qtrue;
}

static qboolean DF3_SetAnimLower( int entID, const char *anim_name )
{
	int			animID = 0;

	//FIXME: Setting duck anim does not actually duck!

	animID = GetIDForString( DF3_ANIM_TABLE, anim_name );

	if( animID == -1 )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAnimLower: unknown animation sequence '%s'\n", anim_name );
		return qfalse;
	}

	if ( !PM_HasAnimation( &g_entities[entID], animID ) )
	{
		return qfalse;
	}

	SetLowerAnim( entID, animID );
	return qtrue;
}

static void DF3_SetAnimHoldTime( int entID, int int_data, qboolean lower )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAnimHoldTime: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetAnimHoldTime: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	if(lower)
	{
		PM_SetLegsAnimTimer( ent, &ent->client->ps.legsAnimTimer, DF3_MsToUs( int_data ) );
	}
	else
	{
		PM_SetTorsoAnimTimer( ent, &ent->client->ps.torsoAnimTimer, DF3_MsToUs( int_data ) );
	}
}

static void DF3_SetEnemy( int entID, const char *name )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetEnemy: invalid entID %d\n", entID);
		return;
	}

	if( !Q_stricmp("NONE", name) || !Q_stricmp("NULL", name))
	{
		if(ent->NPC)
		{
			G_ClearEnemy(ent);
		}
		else
		{
			ent->enemy = nullptr;
		}
	}
	else
	{
		gentity_t	*enemy = G_Find( nullptr, FOFS(targetname), (char *) name);

		if(enemy == nullptr)
		{
			Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetEnemy: no such enemy: '%s'\n", name );
			return;
		}
		/*else if(enemy->health <= 0)
		{
			//Df3Game()->DebugPrint( WL_ERROR, "DF3_SetEnemy: ERROR - desired enemy has health %d\n", enemy->health );
			return;
		}*/
		else
		{
			if(ent->NPC)
			{
				G_SetEnemy( ent, enemy );
				ent->cantHitEnemyCounter = 0;
			}
			else
			{
				G_SetEnemy(ent, enemy);
			}
		}
	}
}

static void DF3_SetLeader( int entID, const char *name )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetLeader: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetLeader: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	if( !Q_stricmp("NONE", name) || !Q_stricmp("NULL", name))
	{
		ent->client->leader = nullptr;
	}
	else
	{
		gentity_t	*leader = G_Find( nullptr, FOFS(targetname), (char *) name);

		if(leader == nullptr)
		{
			//Df3Game()->DebugPrint( WL_ERROR,"DF3_SetEnemy: unable to locate enemy: '%s'\n", name );
			return;
		}
		else if(leader->health <= 0)
		{
			//Df3Game()->DebugPrint( WL_ERROR,"DF3_SetEnemy: ERROR - desired enemy has health %d\n", enemy->health );
			return;
		}
		else
		{
			ent->client->leader = leader;
		}
	}
}

static void DF3_SetPlayerTeam( int entID, const char *teamName )
{
	gentity_t	*ent  = &g_entities[entID];
	team_t		newTeam;

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetPlayerTeam: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetPlayerTeam: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	newTeam = (team_t)GetIDForString( teamTable, teamName );
	ent->client->playerTeam = newTeam;
}

static void DF3_SetEnemyTeam( int entID, const char *teamName )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetEnemyTeam: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetEnemyTeam: ent %d is NOT a player or NPC!\n", entID);
		return;
	}

	ent->client->enemyTeam = (team_t)GetIDForString( teamTable, teamName );
}

static void DF3_SetHealth( int entID, int data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetHealth: invalid entID %d\n", entID);
		return;
	}

	// FIXME : should we really let you set health on a dead guy?
	// this close to gold I won't change it, but warn you about it
	if( ent->health <= 0 )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetHealth: trying to set health on a dead guy! %d\n", entID);
	}

	if ( data < 0 )
	{
		data = 0;
	}

	ent->health = data;

	// should adjust max if new health is higher than max
	if ( ent->health > ent->max_health )
	{
		ent->max_health = ent->health;
	}

	if(!ent->client)
	{
		return;
	}

	ent->client->ps.stats[STAT_HEALTH] = data;
	if ( ent->s.number == 0 )
	{//clamp health to max
		if ( ent->client->ps.stats[STAT_HEALTH] > ent->client->ps.stats[STAT_MAX_HEALTH] )
		{
			ent->health = ent->client->ps.stats[STAT_HEALTH] = ent->client->ps.stats[STAT_MAX_HEALTH];
		}
		if ( data == 0 )
		{//artificially "killing" the player", don't let him respawn right away
			ent->client->ps.pm_type = PM_DEAD;
			//delay respawn for 2 seconds
			ent->client->respawnTime = level.time + DF3_MsToUs( 2000 );
			//stop all scripts
			stop_icarus = qtrue;
			//make the team killable
			//G_MakeTeamVulnerable();
		}
	}
}

static void DF3_SetArmor( int entID, int data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetArmor: invalid entID %d\n", entID);
		return;
	}

	if(!ent->client)
	{
		return;
	}

	ent->client->ps.stats[STAT_ARMOR] = data;
	if ( ent->s.number == 0 )
	{//clamp armor to max_health
		if ( ent->client->ps.stats[STAT_ARMOR] > ent->client->ps.stats[STAT_MAX_HEALTH] )
		{
			ent->client->ps.stats[STAT_ARMOR] = ent->client->ps.stats[STAT_MAX_HEALTH];
		}
	}
}

static qboolean DF3_SetBState( int entID, const char *bs_name )
{
	gentity_t	*ent  = &g_entities[entID];
	bState_t	bSID;

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetBState: invalid entID %d\n", entID);
		return qtrue;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetBState: '%s' is not an NPC\n", ent->targetname );
		return qtrue;//ok to complete
	}

	bSID = (bState_t)(GetIDForString( BSTable, bs_name ));
	if ( bSID != (bState_t)-1 )
	{
		if ( bSID == BS_SEARCH || bSID == BS_WANDER )
		{
			//FIXME: Reimplement

			if( ent->waypoint != WAYPOINT_NONE )
			{
				NPC_BSSearchStart( ent->waypoint, bSID );
			}
			else
			{
				ent->waypoint = Game_NavNearestWaypoint( ent );

				if( ent->waypoint != WAYPOINT_NONE )
				{
					NPC_BSSearchStart( ent->waypoint, bSID );
				}
				else
				{
					Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetBState: '%s' is not in a valid waypoint to search from!\n", ent->targetname );
					return qtrue;
				}
			}
		}


		ent->NPC->tempBehavior = BS_DEFAULT;//need to clear any temp behaviour
		if ( ent->NPC->behaviorState == BS_NOCLIP && bSID != BS_NOCLIP )
		{//need to rise up out of the floor after noclipping
			ent->currentOrigin[2] += 0.125;
			G_SetOrigin( ent, ent->currentOrigin );
			gi.linkentity( ent );
		}
		ent->NPC->behaviorState = bSID;
		if ( bSID == BS_DEFAULT )
		{
			ent->NPC->defaultBehavior = bSID;
		}
	}

	ent->NPC->aiFlags &= ~NPCAI_TOUCHED_GOAL;

//	if ( bSID == BS_FLY )
//	{//FIXME: need a set bState wrapper
//		ent->client->moveType = MT_FLYSWIM;
//	}
//	else
	{
		//FIXME: these are presumptions!
		//DF3_SetGravity( entID, g_gravity->value );
		//ent->client->moveType = MT_RUNJUMP;
	}

	if ( bSID == BS_NOCLIP )
	{
		ent->client->noclip = true;
	}
	else
	{
		ent->client->noclip = false;
	}

/*
	if ( bSID == BS_FACE || bSID == BS_POINT_AND_SHOOT || bSID == BS_FACE_ENEMY )
	{
		ent->NPC->aimTime = level.time + 5 * 1000;//try for 5 seconds
		return qfalse;//need to wait for task complete message
	}
*/

//	if ( bSID == BS_SNIPER || bSID == BS_ADVANCE_FIGHT )
	if ( bSID == BS_ADVANCE_FIGHT )
	{
		return qfalse;//need to wait for task complete message
	}

/*
	if ( bSID == BS_SHOOT || bSID == BS_POINT_AND_SHOOT )
	{//Let them shoot right NOW
		ent->NPC->shotTime = ent->attackDebounceTime = level.time;
	}
*/
	if ( bSID == BS_JUMP )
	{
		ent->NPC->jumpState = JS_FACING;
	}

	return qtrue;//ok to complete
}

static void DF3_SetDefaultBState( int entID, const char *bs_name )
{
	gentity_t	*ent  = &g_entities[entID];
	bState_t	bSID;

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDefaultBState: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetDefaultBState: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	bSID = (bState_t)(GetIDForString( BSTable, bs_name ));
	if ( bSID != (bState_t)-1 )
	{
		ent->NPC->defaultBehavior = bSID;
	}
}

static void DF3_SetDPitch( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDPitch: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC || !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetDPitch: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	int pitchMin = -ent->client->renderInfo.headPitchRangeUp + 1;
	int pitchMax = ent->client->renderInfo.headPitchRangeDown - 1;

	//clamp angle to -180 -> 180
	data = AngleNormalize180( data );

	//Clamp it to my valid range
	if ( data < -1 )
	{
		if ( data < pitchMin )
		{
			data = pitchMin;
		}
	}
	else if ( data > 1 )
	{
		if ( data > pitchMax )
		{
			data = pitchMax;
		}
	}

	ent->NPC->lockedDesiredPitch = ent->NPC->desiredPitch = data;
}

static void DF3_SetDYaw( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDYaw: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetDYaw: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	if(!ent->enemy)
	{//don't mess with this if they're aiming at someone
		ent->NPC->lockedDesiredYaw = ent->NPC->desiredYaw = ent->s.angles[1] = data;
	}
	else
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "Could not set DYAW: '%s' has an enemy (%s)!\n", ent->targetname, ent->enemy->targetname );
	}
}

static void DF3_SetShootDist( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetShootDist: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetShootDist: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.shootDistance = data;
}

static void DF3_SetVisrange( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetVisrange: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetVisrange: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.visrange = data;
}

static void DF3_SetEarshot( int entID, float data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetEarshot: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetEarshot: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->NPC->stats.earshot = data;
}

static void DF3_SetWidth( int entID, int data )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetWidth: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetWidth: '%s' is not an NPC\n", ent->targetname );
		return;
	}

	ent->maxs[0] = ent->maxs[1] =  data;
	ent->mins[0] = ent->mins[1] = -data;
}

static void DF3_SetTimeScale( int entID, const char *data )
{
	// if we're skipping the script DO NOT allow timescale to be set (skipping needs it at 100)
	if ( g_skippingcin->integer )
	{
		return;
	}

	gi.cvar_set("timescale", data);
}

static void DF3_SetInvisible( int entID, qboolean invisible )
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetInvisible: invalid entID %d\n", entID);
		return;
	}

	if ( invisible )
	{
		self->s.eFlags |= EF_NODRAW;
		if ( self->client )
		{
			self->client->ps.eFlags |= EF_NODRAW;
		}
		self->contents = 0;
	}
	else
	{
		self->s.eFlags &= ~EF_NODRAW;
		if ( self->client )
		{
			self->client->ps.eFlags &= ~EF_NODRAW;
		}
	}
}

static void DF3_SetVampire( int entID, qboolean vampire )
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self || !self->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetVampire: entID %d not a client\n", entID);
		return;
	}

	if ( vampire )
	{
		self->client->ps.powerups[PW_DISINT_2] = TIME_INFINITE;
	}
	else
	{
		self->client->ps.powerups[PW_DISINT_2] = 0;
	}
}

static void DF3_SetViewTarget (int entID, const char *name)
{
	gentity_t	*self  = &g_entities[entID];
	gentity_t	*viewtarget = G_Find( nullptr, FOFS(targetname), (char *) name);
	vec3_t		viewspot, selfspot, viewvec, viewangles;

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetViewTarget: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetViewTarget: '%s' is not a player/NPC!\n", self->targetname );
		return;
	}

	//FIXME: Exception handle here
	if (viewtarget == nullptr)
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetViewTarget: can't find ViewTarget: '%s'\n", name );
		return;
	}

	//FIXME: should we set behavior to BS_FACE and keep facing this ent as it moves
	//around for a script-specified length of time...?
	VectorCopy ( self->currentOrigin, selfspot );
	selfspot[2] += self->client->ps.viewheight;

	if ( viewtarget->client && (!g_skippingcin || !g_skippingcin->integer ) )
	{
		VectorCopy ( viewtarget->client->renderInfo.eyePoint, viewspot );
	}
	else
	{
		VectorCopy ( viewtarget->currentOrigin, viewspot );
	}

	VectorSubtract( viewspot, selfspot, viewvec );

	vectoangles( viewvec, viewangles );

	DF3_SetDYaw( entID, viewangles[YAW] );
	if ( !g_skippingcin || !g_skippingcin->integer )
	{
		DF3_SetDPitch( entID, viewangles[PITCH] );
	}
}

static void DF3_SetWatchTarget (int entID, const char *name)
{
	gentity_t	*self  = &g_entities[entID];
	gentity_t	*watchTarget = nullptr;

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetWatchTarget: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetWatchTarget: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if ( Q_stricmp( "NULL", name ) == 0 || Q_stricmp( "NONE", name ) == 0 || ( self->targetname && (Q_stricmp( self->targetname, name ) == 0) ) )
	{//clearing watchTarget
		self->NPC->watchTarget = nullptr;
	}

	watchTarget = G_Find( nullptr, FOFS(targetname), (char *) name);
	if ( watchTarget == nullptr )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetWatchTarget: can't find WatchTarget: '%s'\n", name );
		return;
	}

	self->NPC->watchTarget = watchTarget;
}

static void DF3_SetLoopSound(int entID, const char *name)
{
	sfxHandle_t	index;
	gentity_t	*self  = &g_entities[entID];

	if ( Q_stricmp( "NULL", name ) == 0 || Q_stricmp( "NONE", name )==0)
	{
		self->s.loopSound = 0;
		return;
	}

	if ( self->s.eType == ET_MOVER )
	{
		index = cgi_S_RegisterSound( name );
	}
	else
	{
		index = G_SoundIndex( name );
	}

	if (index)
	{
		self->s.loopSound = index;
	}
	else
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetLoopSound: can't find sound file: '%s'\n", name );
	}
}

void G_SetViewEntity(int entID, const char *name)
{
	gentity_t	*self  = &g_entities[entID];
	gentity_t	*viewtarget = G_Find( nullptr, FOFS(targetname), (char *) name);

	if ( entID != 0 )
	{//only valid on player
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "G_SetViewEntity: only valid on player, not %d\n", entID);
		return;
	}

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "G_SetViewEntity: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "G_SetViewEntity: '%s' is not a player!\n", self->targetname );
		return;
	}

	if ( !name )
	{
		G_ClearViewEntity( self );
		return;
	}

	if ( viewtarget == nullptr )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "G_SetViewEntity: can't find ViewEntity: '%s'\n", name );
		return;
	}

	G_SetViewEntity( self, viewtarget );
}

void G_SetWeapon( gentity_t *self, int wp )
{
	qboolean	hadWeapon = qfalse;

	if ( !self->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetWeapon: '%s' is not a player/NPC!\n", self->targetname );
		return;
	}

	if ( self->NPC )
	{//since a script sets a weapon, we presume we don't want to auto-match the player's weapon anymore
		self->NPC->aiFlags &= ~NPCAI_MATCHPLAYERWEAPON;
	}

	if(wp == WP_NONE)
	{//no weapon
		self->client->ps.weapon = WP_NONE;
		G_RemoveWeaponModels( self );
		if ( self->s.number < MAX_CLIENTS )
		{//make sure the cgame-side knows this
			CG_ChangeWeapon( wp );
		}
		return;
	}

	gitem_t *item = FindItemForWeapon( (weapon_t) wp);
	RegisterItem( item );	//make sure the weapon is cached in case this runs at startup

	if ( self->client->ps.stats[STAT_WEAPONS]&( 1 << wp ) )
	{
		hadWeapon = qtrue;
	}
	if ( self->NPC )
	{//Should NPCs have only 1 weapon at a time?
		self->client->ps.stats[STAT_WEAPONS] = ( 1 << wp );
		self->client->ps.ammo[weaponData[wp].ammoIndex] = 999;

		ChangeWeapon( self, wp );
		self->client->ps.weapon = wp;
		self->client->ps.weaponstate = WEAPON_READY;//WEAPON_RAISING;
		G_AddEvent( self, EV_GENERAL_SOUND, G_SoundIndex( "sound/weapons/change.wav" ));
	}
	else
	{
		self->client->ps.stats[STAT_WEAPONS] |= ( 1 << wp );
		self->client->ps.ammo[weaponData[wp].ammoIndex] = ammoData[weaponData[wp].ammoIndex].max;

		G_AddEvent( self, EV_ITEM_PICKUP, (item - bg_itemlist) );
		//force it to change
		CG_ChangeWeapon( wp );
		G_AddEvent( self, EV_GENERAL_SOUND, G_SoundIndex( "sound/weapons/change.wav" ));
	}
	G_RemoveWeaponModels( self );

	if ( wp == WP_SABER )
	{
		if ( !hadWeapon )
		{
			WP_SaberInitBladeData( self );
		}
		WP_SaberAddG2SaberModels( self );
	}
	else
	{
		G_CreateG2AttachedWeaponModel( self, weaponData[wp].weaponMdl, self->handRBolt, 0 );
	}
}

static void DF3_SetWeapon (int entID, const char *wp_name)
{
	gentity_t	*self  = &g_entities[entID];
	int		wp = GetIDForString( WPTable, wp_name );

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetWeapon: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetWeapon: '%s' is not a player/NPC!\n", self->targetname );
		return;
	}

	if ( self->NPC )
	{//since a script sets a weapon, we presume we don't want to auto-match the player's weapon anymore
		self->NPC->aiFlags &= ~NPCAI_MATCHPLAYERWEAPON;
	}

	if(!Q_stricmp("drop", wp_name))
	{//no weapon, drop it
		TossClientItems( self );
		self->client->ps.weapon = WP_NONE;
		G_RemoveWeaponModels( self );
		return;
	}

	G_SetWeapon( self, wp );
}

static void DF3_SetItem (int entID, const char *item_name)
{
	gentity_t	*self  = &g_entities[entID];
	int		inv;

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetWeapon: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetWeapon: '%s' is not a player/NPC!\n", self->targetname );
		return;
	}

	inv = GetIDForString( INVTable, item_name );


	if ( inv == INV_LIGHTAMP_GOGGLES )
	{
		// ITM-02: redirect legacy LA goggles grants to the unified binoculars slot.
		inv = INV_ELECTROBINOCULARS;
	}

	gitem_t *item = FindItemForInventory(inv);
	RegisterItem( item );	//make sure the item is cached in case this runs at startup

//		G_AddEvent( self, EV_ITEM_PICKUP, (item - bg_itemlist) );
//		G_AddEvent( self, EV_GENERAL_SOUND, G_SoundIndex( "sound/weapons/change.wav" ));

	self->client->ps.stats[STAT_ITEMS] |= (1<<item->giTag);

	if( inv == INV_ELECTROBINOCULARS )
	{
		self->client->ps.inventory[inv] = 1;
		return;
	}
	// else Bacta, seeker, sentry
	if( self->client->ps.inventory[inv] < 5 )
	{
		self->client->ps.inventory[inv]++;
	}
}

static void DF3_SetWalkSpeed (int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetWalkSpeed: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetWalkSpeed: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if(int_data == 0)
	{
		self->NPC->stats.walkSpeed = self->client->ps.speed = 1;
	}

	self->NPC->stats.walkSpeed = self->client->ps.speed = int_data;
}

static void DF3_SetRunSpeed (int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetRunSpeed: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetRunSpeed: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if(int_data == 0)
	{
		self->NPC->stats.runSpeed = self->client->ps.speed = 1;
	}

	self->NPC->stats.runSpeed = self->client->ps.speed = int_data;
}

static void DF3_SetYawSpeed (int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetYawSpeed: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetYawSpeed: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	self->NPC->stats.yawSpeed = float_data;
}

static void DF3_SetAggression(int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];


	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAggression: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetAggression: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if(int_data < 1 || int_data > 5)
		return;

	self->NPC->stats.aggression = int_data;
}

static void DF3_SetAim(int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAim: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetAim: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	if(int_data < 1 || int_data > 5)
		return;

	self->NPC->stats.aim = int_data;
}

static void DF3_SetGravity(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetGravity: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetGravity: '%s' is not an NPC/player!\n", self->targetname );
		return;
	}

	//FIXME: what if we want to return them to normal global gravity?
	self->svFlags |= SVF_CUSTOM_GRAVITY;
	self->client->ps.gravity = float_data;
}

static void DF3_SetWait(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetWait: invalid entID %d\n", entID);
		return;
	}

	self->wait = float_data;
}

static void DF3_SetShotSpacing(int entID, int int_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetShotSpacing: invalid entID %d\n", entID);
		return;
	}

	if ( !self->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetShotSpacing: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	self->NPC->aiFlags &= ~NPCAI_BURST_WEAPON;
	self->NPC->burstSpacing = DF3_MsToUs( int_data );
}

static void DF3_SetFollowDist(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetFollowDist: invalid entID %d\n", entID);
		return;
	}

	if ( !self->client || !self->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetFollowDist: '%s' is not an NPC!\n", self->targetname );
		return;
	}

	self->NPC->followDist = float_data;
}

static void DF3_SetScale(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetScale: invalid entID %d\n", entID);
		return;
	}

	self->s.scale = float_data;
}

static void DF3_SetRenderCullRadius(int entID, float float_data)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetRenderCullRadius: invalid entID %d\n", entID);
		return;
	}

	self->s.radius = (int)float_data;
}

static void DF3_SetCount(int entID, const char *data)
{
	gentity_t	*self  = &g_entities[entID];
	float		val = 0.0f;

	//FIXME: use FOFS() stuff here to make a generic entity field setting?
	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetCount: invalid entID %d\n", entID);
		return;
	}

	if ( (val = DF3_CheckStringCounterIncrement( data )) )
	{
		self->count += (int)(val);
	}
	else
	{
		self->count = atoi((char *) data);
	}
}

static void DF3_SetTargetName (int entID, const char *targetname)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetTargetName: invalid entID %d\n", entID);
		return;
	}

	if(!Q_stricmp("NULL", ((char *)targetname)))
	{
		self->targetname = nullptr;
	}
	else
	{
		self->targetname = G_NewString( targetname );
	}
}

static void DF3_SetPainTarget (int entID, const char *targetname)
{
	gentity_t	*self  = &g_entities[entID];

	if ( !self )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetPainTarget: invalid entID %d\n", entID);
		return;
	}

	if(Q_stricmp("NULL", ((char *)targetname)) == 0)
	{
		self->paintarget = nullptr;
	}
	else
	{
		self->paintarget = G_NewString((char *)targetname);
	}
}

static void DF3_SetMusicState( const char *dms )
{
	int newDMS = GetIDForString( DMSTable, dms );
	if ( newDMS != -1 )
	{
		level.dmState = newDMS;
	}
}

static void DF3_GiveSecurityKey( int entID, char *keyname )
{
	gentity_t	*other = &g_entities[entID];
	int			i, original;

	if ( !other )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_GiveSecurityKey: invalid entID %d\n", entID);
		return;
	}

	if ( !other->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_GiveSecurityKey: ent %s is not a player or NPC\n", other->targetname );
		return;
	}

	if ( !keyname || !keyname[0] || !Q_stricmp( "none", keyname ) || !Q_stricmp( "null", keyname ) )
	{//remove the key
		if ( other->message )
		{//remove it
			INV_SecurityKeyTake( other, other->message );
		}
		return;
	}

	other->client->ps.stats[STAT_ITEMS] |= (1<<INV_SECURITY_KEY);

	//give the key
	gi.SendServerCommand( 0, DF3_CP_SP_KEY("YOU_TOOK_SECURITY_KEY") );
	INV_SecurityKeyGive( other, keyname );
	// Got a security key

	// Set the inventory select, just in case it hasn't
	original = cg.inventorySelect;
	for ( i = 0 ; i < INV_MAX ; i++ )
	{
		if ((cg.inventorySelect < INV_ELECTROBINOCULARS) || (cg.inventorySelect >= INV_MAX))
		{
			cg.inventorySelect = (INV_MAX - 1);
		}

		if ( G_InventorySelectable( cg.inventorySelect,other ) )
		{
			return;
		}
		cg.inventorySelect++;
	}

	cg.inventorySelect = original;
}

void G_SetParm (int entID, int parmNum, const char *parmValue)
{
	gentity_t	*ent = &g_entities[entID];
	float		val;

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "G_SetParm: invalid entID %d\n", entID);
		return;
	}

	if ( parmNum < 0 || parmNum >= MAX_PARMS )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "SET_PARM: parmNum %d out of range!\n", parmNum );
		return;
	}

	if( !ent->parms )
	{
		ent->parms = (parms_t *)G_Alloc( sizeof(parms_t) );
		memset( ent->parms, 0, sizeof(parms_t) );
	}

	if ( (val = DF3_CheckStringCounterIncrement( parmValue )) )
	{
		val += Q_atof( ent->parms->parm[parmNum] );
		Com_sprintf( ent->parms->parm[parmNum], sizeof(ent->parms->parm[parmNum]), "%f", val );
	}
	else
	{//Just copy the string
		const bool truncated = ( strlen( parmValue ) >= sizeof(ent->parms->parm[parmNum]) );
		Q_strncpyz( ent->parms->parm[parmNum], parmValue, sizeof(ent->parms->parm[parmNum]) );
		if ( truncated )
		{//Tried to set a string that is too long
			Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "SET_PARM: parm%d string too long, truncated to '%s'!\n", parmNum, ent->parms->parm[parmNum] );
		}
	}
}

static qboolean DF3_SetBehaviorSet( int entID, int toSet, const char *scriptname)
{
	gentity_t	*ent  = &g_entities[entID];
	bSet_t		bSet = BSET_INVALID;

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetBehaviorSet: invalid entID %d\n", entID);
		return qfalse;
	}

	switch(toSet)
	{
	case SET_SPAWNSCRIPT:
		bSet = BSET_SPAWN;
		break;
	case SET_USESCRIPT:
		bSet = BSET_USE;
		break;
	case SET_AWAKESCRIPT:
		bSet = BSET_AWAKE;
		break;
	case SET_ANGERSCRIPT:
		bSet = BSET_ANGER;
		break;
	case SET_ATTACKSCRIPT:
		bSet = BSET_ATTACK;
		break;
	case SET_VICTORYSCRIPT:
		bSet = BSET_VICTORY;
		break;
	case SET_LOSTENEMYSCRIPT:
		bSet = BSET_LOSTENEMY;
		break;
	case SET_PAINSCRIPT:
		bSet = BSET_PAIN;
		break;
	case SET_FLEESCRIPT:
		bSet = BSET_FLEE;
		break;
	case SET_DEATHSCRIPT:
		bSet = BSET_DEATH;
		break;
	case SET_DELAYEDSCRIPT:
		bSet = BSET_DELAYED;
		break;
	case SET_BLOCKEDSCRIPT:
		bSet = BSET_BLOCKED;
		break;
	case SET_FFIRESCRIPT:
		bSet = BSET_FFIRE;
		break;
	case SET_FFDEATHSCRIPT:
		bSet = BSET_FFDEATH;
		break;
	case SET_MINDTRICKSCRIPT:
		bSet = BSET_MINDTRICK;
		break;
	}

	if(bSet < BSET_SPAWN || bSet >= NUM_BSETS)
	{
		return qfalse;
	}

	if(!Q_stricmp("NULL", scriptname))
	{
		if ( ent->behaviorSet[bSet] != nullptr )
		{
//			gi.TagFree( ent->behaviorSet[bSet] );
		}

		ent->behaviorSet[bSet] = nullptr;
		//memset( &ent->behaviorSet[bSet], 0, sizeof(ent->behaviorSet[bSet]) );
	}
	else
	{
		if ( scriptname )
		{
			if ( ent->behaviorSet[bSet] != nullptr )
			{
//				gi.TagFree( ent->behaviorSet[bSet] );
			}

			ent->behaviorSet[bSet] = G_NewString( (char *) scriptname );	//FIXME: This really isn't good...
		}

		//ent->behaviorSet[bSet] = scriptname;
		//strncpy( (char *) &ent->behaviorSet[bSet], scriptname, MAX_BSET_LENGTH );
	}
	return qtrue;
}

static void DF3_SetDelayScriptTime(int entID, int delayTime)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDelayScriptTime: invalid entID %d\n", entID);
		return;
	}

	ent->delayScriptTime = level.time + DF3_MsToUs( delayTime );
}

static void DF3_SetIgnorePain( int entID, qboolean data)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetIgnorePain: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetIgnorePain: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	ent->NPC->ignorePain = data;
}

static void DF3_SetIgnoreEnemies( int entID, qboolean data)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetIgnoreEnemies: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetIgnoreEnemies: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(data)
	{
		ent->svFlags |= SVF_IGNORE_ENEMIES;
	}
	else
	{
		ent->svFlags &= ~SVF_IGNORE_ENEMIES;
	}
}

static void DF3_SetIgnoreAlerts( int entID, qboolean data)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetIgnoreAlerts: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetIgnoreAlerts: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(data)
	{
		ent->NPC->scriptFlags |= SCF_IGNORE_ALERTS;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_IGNORE_ALERTS;
	}
}

static void DF3_SetNoTarget( int entID, qboolean data)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoTarget: invalid entID %d\n", entID);
		return;
	}

	if(data)
		ent->flags |= FL_NOTARGET;
	else
		ent->flags &= ~FL_NOTARGET;
}

static void DF3_SetDontShoot( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDontShoot: invalid entID %d\n", entID);
		return;
	}

	if(add)
	{
		ent->flags |= FL_DONT_SHOOT;
	}
	else
	{
		ent->flags &= ~FL_DONT_SHOOT;
	}
}

static void DF3_SetDontFire( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDontFire: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetDontFire: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_DONT_FIRE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_DONT_FIRE;
	}
}

static void DF3_SetFireWeapon(int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_FireWeapon: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetFireWeapon: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_FIRE_WEAPON;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_FIRE_WEAPON;
	}
}

static void DF3_SetSafeRemove(int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetSafeRemove: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetSafeRemove: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_SAFE_REMOVE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_SAFE_REMOVE;
	}
}

static void DF3_SetInactive(int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetInactive: invalid entID %d\n", entID);
		return;
	}

	if(add)
	{
		ent->svFlags |= SVF_INACTIVE;
	}
	else
	{
		ent->svFlags &= ~SVF_INACTIVE;
	}
}

static void DF3_SetFuncUsableVisible(int entID, qboolean visible )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetFuncUsableVisible: invalid entID %d\n", entID);
		return;
	}

	// Yeah, I know that this doesn't even do half of what the func_usable use code does, but if I've got two things on top of each other...and only
	//	one is visible at a time....and neither can ever be used......and finally, the shader on it has the shader_anim stuff going on....It doesn't seem
	//	like I can easily use the other version without nasty side effects.
	if( visible )
	{
		ent->svFlags &= ~SVF_NOCLIENT;
		ent->s.eFlags &= ~EF_NODRAW;
	}
	else
	{
		ent->svFlags |= SVF_NOCLIENT;
		ent->s.eFlags |= EF_NODRAW;
	}
}

static void DF3_SetLockedEnemy ( int entID, qboolean locked)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetLockedEnemy: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetLockedEnemy: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	//FIXME: make an NPCAI_FLAG
	if(locked)
	{
		ent->svFlags |= SVF_LOCKEDENEMY;
	}
	else
	{
		ent->svFlags &= ~SVF_LOCKEDENEMY;
	}
}

static void DF3_SetNoMindTrick( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoMindTrick: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNoMindTrick: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_NO_MIND_TRICK;
		ent->NPC->confusionTime = 0;
		if ( ent->ghoul2.size() && ent->headBolt != -1 )
		{
			G_StopEffect("force/confusion", ent->playerModel, ent->headBolt, ent->s.number );
		}
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_MIND_TRICK;
	}
}

static void DF3_SetCrouched( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetCrouched: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetCrouched: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_CROUCHED;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_CROUCHED;
	}
}

static void DF3_SetWalking( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetWalking: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetWalking: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_WALKING;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_WALKING;
	}
}

static void DF3_SetRunning( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetRunning: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetRunning: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_RUNNING;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_RUNNING;
	}
}

static void DF3_SetForcedMarch( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetForcedMarch: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetForcedMarch: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_FORCED_MARCH;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_FORCED_MARCH;
	}
}

static void DF3_SetChaseEnemies( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetChaseEnemies: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetChaseEnemies: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_CHASE_ENEMIES;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_CHASE_ENEMIES;
	}
}

static void DF3_SetLookForEnemies( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetLookForEnemies: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetLookForEnemies: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_LOOK_FOR_ENEMIES;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_LOOK_FOR_ENEMIES;
	}
}

static void DF3_SetFaceMoveDir( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetFaceMoveDir: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetFaceMoveDir: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_FACE_MOVE_DIR;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_FACE_MOVE_DIR;
	}
}

static void DF3_SetAltFire( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAltFire: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetAltFire: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_ALT_FIRE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_ALT_FIRE;
	}

	ChangeWeapon( ent, 	ent->client->ps.weapon );

}

static void DF3_SetDontFlee( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDontFlee: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetDontFlee: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(add)
	{
		ent->NPC->scriptFlags |= SCF_DONT_FLEE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_DONT_FLEE;
	}
}

static void DF3_SetCombatTalk( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetCombatTalk: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetCombatTalk: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_COMBAT_TALK;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_COMBAT_TALK;
	}
}

static void DF3_SetAlertTalk( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAlertTalk: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetAlertTalk: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_ALERT_TALK;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_ALERT_TALK;
	}
}

static void DF3_SetUseCpNearest( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetUseCpNearest: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetUseCpNearest: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_USE_CP_NEAREST;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_USE_CP_NEAREST;
	}
}

static void DF3_SetNoForce( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoForce: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNoForce: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_FORCE;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_FORCE;
	}
}

static void DF3_SetNoAcrobatics( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoAcrobatics: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNoAcrobatics: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_ACROBATICS;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_ACROBATICS;
	}
}

static void DF3_SetUseSubtitles( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetUseSubtitles: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetUseSubtitles: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_USE_SUBTITLES;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_USE_SUBTITLES;
	}
}

static void DF3_SetNoFallToDeath( int entID, qboolean add)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoFallToDeath: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNoFallToDeath: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_NO_FALLTODEATH;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_NO_FALLTODEATH;
	}
}

static void DF3_SetDismemberable( int entID, qboolean dismemberable)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDismemberable: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetDismemberable: '%s' is not an client!\n", ent->targetname );
		return;
	}

	//not client->dismembered: that one means "has already lost a limb", it is
	//cleared by anything that resets the body, and realistic combat ignores it
	//on purpose. What the script is saying is a standing instruction.
	ent->client->noDismember = (char)(!dismemberable);
}

static void DF3_SetMoreLight( int entID, qboolean add )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetMoreLight: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetMoreLight: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if ( add )
	{
		ent->NPC->scriptFlags |= SCF_MORELIGHT;
	}
	else
	{
		ent->NPC->scriptFlags &= ~SCF_MORELIGHT;
	}
}

static void DF3_SetUndying( int entID, qboolean undying)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetUndying: invalid entID %d\n", entID);
		return;
	}

	if(undying)
	{
		ent->flags |= FL_UNDYING;
	}
	else
	{
		ent->flags &= ~FL_UNDYING;
	}
}

static void DF3_SetInvincible( int entID, qboolean invincible)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetInvincible: invalid entID %d\n", entID);
		return;
	}

	if ( !Q_stricmp( "func_breakable", ent->classname ) )
	{
		if ( invincible )
		{
			ent->spawnflags |= 1;
		}
		else
		{
			ent->spawnflags &= ~1;
		}
		return;
	}

	if ( invincible )
	{
		ent->flags |= FL_GODMODE;
	}
	else
	{
		ent->flags &= ~FL_GODMODE;
	}
}

static void DF3_SetNoAvoid( int entID, qboolean noAvoid)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoAvoid: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->NPC )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetNoAvoid: '%s' is not an NPC!\n", ent->targetname );
		return;
	}

	if(noAvoid)
	{
		ent->NPC->aiFlags |= NPCAI_NO_COLL_AVOID;
	}
	else
	{
		ent->NPC->aiFlags &= ~NPCAI_NO_COLL_AVOID;
	}
}

void SolidifyOwner( gentity_t *self )
{
	self->nextthink = level.time + FRAMETIME;
	self->e_ThinkFunc = thinkF_G_FreeEntity;

	if ( !self->owner || !self->owner->inuse )
	{
		return;
	}

	int oldContents = self->owner->contents;
	self->owner->contents = CONTENTS_BODY;
	if ( SpotWouldTelefrag2( self->owner, self->owner->currentOrigin ) )
	{
		self->owner->contents = oldContents;
		self->e_ThinkFunc = thinkF_SolidifyOwner;
	}
	else
	{
		if ( self->owner->NPC && !(self->owner->spawnflags & SFB_NOTSOLID) )
		{
			self->owner->clipmask |= CONTENTS_BODY;
		}
		G_TaskIDComplete( self->owner, TID_RESIZE );
	}
}

static qboolean DF3_SetSolid( int entID, qboolean solid)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetSolid: invalid entID %d\n", entID);
		return qtrue;
	}

	if ( solid )
	{//FIXME: Presumption
		int oldContents = ent->contents;
		ent->contents = CONTENTS_BODY;
		if ( SpotWouldTelefrag2( ent, ent->currentOrigin ) )
		{
			gentity_t *solidifier = G_Spawn();

			solidifier->owner = ent;

			solidifier->e_ThinkFunc = thinkF_SolidifyOwner;
			solidifier->nextthink = level.time + FRAMETIME;

			ent->contents = oldContents;
			return qfalse;
		}
		ent->clipmask |= CONTENTS_BODY;
	}
	else
	{//FIXME: Presumption
		if ( ent->s.eFlags & EF_NODRAW )
		{//We're invisible too, so set contents to none
			ent->contents = 0;
		}
		else
		{
			ent->contents = CONTENTS_CORPSE;
		}
		if ( ent->NPC )
		{
			if(!(ent->spawnflags & SFB_NOTSOLID))
			{
				ent->clipmask &= ~CONTENTS_BODY;
			}
		}
	}
	return qtrue;
}

static void DF3_SetForwardMove( int entID, int fmoveVal)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetForwardMove: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetForwardMove: '%s' is not an NPC/player!\n", ent->targetname );
		return;
	}

	ent->client->forced_forwardmove = fmoveVal;
}

static void DF3_SetLockAngle( int entID, const char *lockAngle)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetLockAngle: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_SetLockAngle: '%s' is not an NPC/player!\n", ent->targetname );
		return;
	}

	if(Q_stricmp("off", lockAngle) == 0)
	{//free it
		ent->client->renderInfo.renderFlags &= ~RF_LOCKEDANGLE;
	}
	else
	{
		ent->client->renderInfo.renderFlags |= RF_LOCKEDANGLE;


		if(Q_stricmp("auto", lockAngle) == 0)
		{//use current yaw
			if( ent->NPC )	// I need this to work on NPCs, so their locked value
			{
				ent->NPC->lockedDesiredYaw =  NPC->client->ps.viewangles[YAW]; // could also set s.angles[1] and desiredYaw to this value...
			}
			else
			{
				ent->client->renderInfo.lockYaw = ent->client->ps.viewangles[YAW];
			}
		}
		else
		{//specified yaw
			if( ent->NPC ) // I need this to work on NPCs, so their locked value
			{
				ent->NPC->lockedDesiredYaw = Q_atof((char *)lockAngle); // could also set s.angles[1] and desiredYaw to this value...
			}
			else
			{
				ent->client->renderInfo.lockYaw = Q_atof((char *)lockAngle);
			}
		}
	}
}

static void DF3_RemoveRHandModel( int entID, char *addModel)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( ent->cinematicModel >= 0 )
	{
		gi.G2API_RemoveGhoul2Model(ent->ghoul2,ent->cinematicModel);
	}
}

static void DF3_AddRHandModel( int entID, char *addModel)
{
	gentity_t	*ent  = &g_entities[entID];

	ent->cinematicModel = gi.G2API_InitGhoul2Model(ent->ghoul2, addModel, G_ModelIndex( addModel ), 0, 0, 0, 0);
	if ( ent->cinematicModel != -1 )
	{
		// attach it to the hand
		gi.G2API_AttachG2Model(&ent->ghoul2[ent->cinematicModel], &ent->ghoul2[ent->playerModel],
					ent->handRBolt, ent->playerModel);
	}
}

static void DF3_AddLHandModel( int entID, char *addModel)
{
	gentity_t	*ent  = &g_entities[entID];

	ent->cinematicModel = gi.G2API_InitGhoul2Model(ent->ghoul2, addModel, G_ModelIndex( addModel ), 0, 0, 0, 0);
	if ( ent->cinematicModel != -1 )
	{
		// attach it to the hand
		gi.G2API_AttachG2Model(&ent->ghoul2[ent->cinematicModel], &ent->ghoul2[ent->playerModel],
					ent->handLBolt, ent->playerModel);
	}
}

static void DF3_RemoveLHandModel( int entID, char *addModel)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( ent->cinematicModel >= 0 )
	{
		gi.G2API_RemoveGhoul2Model(ent->ghoul2, ent->cinematicModel);
	}
}

static void DF3_LookTarget( int entID, char *targetName)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_LookTarget: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_LookTarget: '%s' is not an NPC/player!\n", ent->targetname );
		return;
	}

	if(Q_stricmp("none", targetName) == 0 || Q_stricmp("NULL", targetName) == 0)
	{//clearing look target
		NPC_ClearLookTarget( ent );
		return;
	}

	gentity_t	*targ  = G_Find(nullptr, FOFS(targetname), targetName);
	if(!targ)
	{
		targ  = G_Find(nullptr, FOFS(script_targetname), targetName);
		if (!targ)
		{
			targ  = G_Find(nullptr, FOFS(NPC_targetname), targetName);
			if (!targ)
			{
				Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_LookTarget: Can't find ent %s\n", targetName );
				return;
			}
		}
	}

	NPC_SetLookTarget( ent, targ->s.number, 0 );
}

static void DF3_Face( int entID,int expression, float holdtime)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_Face: invalid entID %d\n", entID);
		return;
	}

	if ( !ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "DF3_Face: '%s' is not an NPC/player!\n", ent->targetname );
		return;
	}

	(void)holdtime;

	switch(expression)
	{
	case SET_FACEEYESCLOSED:
		ent->client->facial_blink = 1;
		break;
	case SET_FACEEYESOPENED:
		ent->client->facial_blink = -1;
		break;

	case SET_FACENORMAL:
		ent->client->facial_timer = level.time + DF3_MsFToUs( Q_flrand(6000.0, 10000.0) );
		ent->client->facial_blink = level.time + DF3_MsFToUs( Q_flrand(3000.0, 5000.0) );
		break;
	}

}

static void DF3_SetPlayerUsable( int entID, qboolean usable )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetPlayerUsable: invalid entID %d\n", entID);
		return;
	}

	if(usable)
	{
		ent->svFlags |= SVF_PLAYER_USABLE;
	}
	else
	{
		ent->svFlags &= ~SVF_PLAYER_USABLE;
	}
}

static void DF3_SetDisableShaderAnims( int entID, int disabled )
{
	gentity_t *ent = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetDisableShaderAnims: invalid entID %d\n", entID);
		return;
	}

	if ( disabled )
	{
		ent->s.eFlags |= EF_DISABLE_SHADER_ANIM;
	}
	else
	{
		ent->s.eFlags &= ~EF_DISABLE_SHADER_ANIM;
	}
}

static void DF3_SetShaderAnim( int entID, int disabled )
{
	gentity_t *ent = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetShaderAnim: invalid entID %d\n", entID);
		return;
	}

	if ( disabled )
	{
		ent->s.eFlags |= EF_SHADER_ANIM;
	}
	else
	{
		ent->s.eFlags &= ~EF_SHADER_ANIM;
	}
}

static void DF3_SetBroadcast( int entID, qboolean broadcast )
{
	gentity_t *ent = &g_entities[entID];
	if ( broadcast )
	{
		ent->svFlags |= SVF_BROADCAST;
	}
	else
	{
		ent->svFlags &= ~SVF_BROADCAST;
	}
	if ( ent->linked )
	{
		gi.linkentity( ent );
	}
}

static void DF3_SetStartFrame( int entID, int startFrame )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetStartFrame: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetLoopAnim: command not valid on players/NPCs!\n" );
		return;
	}

	if ( startFrame >= 0 )
	{
		ent->s.frame = startFrame;
		ent->startFrame = startFrame;
	}
}

static void DF3_SetEndFrame( int entID, int endFrame )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetEndFrame: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetEndFrame: command not valid on players/NPCs!\n" );
		return;
	}

	if ( endFrame >= 0 )
	{
		ent->endFrame = endFrame;
	}
}

static void DF3_SetAnimFrame( int entID, int animFrame )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAnimFrame: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAnimFrame: command not valid on players/NPCs!\n" );
		return;
	}

	if ( animFrame >= ent->endFrame )
	{
		ent->s.frame = ent->endFrame;
	}
	else if ( animFrame >= ent->startFrame )
	{
		ent->s.frame = animFrame;
	}
	else
	{
		// FIXME/NOTE: Set s.frame anyway??
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetAnimFrame: value must be valid number between StartFrame and EndFrame.\n" );
		return;
	}
}

void InflateOwner( gentity_t *self )
{
	self->nextthink = level.time + FRAMETIME;
	self->e_ThinkFunc = thinkF_G_FreeEntity;

	if ( !self->owner || !self->owner->inuse )
	{
		return;
	}

	trace_t	trace;

	gi.trace( &trace, self->currentOrigin, self->mins, self->maxs, self->currentOrigin, self->owner->s.number, self->owner->clipmask&~(CONTENTS_SOLID|CONTENTS_MONSTERCLIP), (EG2_Collision)0, 0 );
	if ( trace.allsolid || trace.startsolid )
	{
		self->e_ThinkFunc = thinkF_InflateOwner;
		return;
	}

	if ( G_TaskIDPending( self->owner, TID_RESIZE ) )
	{
		G_TaskIDComplete( self->owner, TID_RESIZE );

		VectorCopy( self->mins, self->owner->mins );
		VectorCopy( self->maxs, self->owner->maxs );
		gi.linkentity( self->owner );
	}
}

static void DF3_SetLoopAnim( int entID, qboolean loopAnim )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetLoopAnim: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetLoopAnim: command not valid on players/NPCs!\n" );
		return;
	}

	ent->loopAnim = loopAnim;
}

static qboolean DF3_SetLocation( int entID, const char *location )
{
	gentity_t	*ent = &g_entities[entID];
	char		*currentLoc;

	if ( !ent )
	{
		return qtrue;
	}

	currentLoc = G_GetLocationForEnt( ent );
	if ( currentLoc && currentLoc[0] && Q_stricmp( location, currentLoc ) == 0 )
	{
		return qtrue;
	}

	ent->message = G_NewString( location );
	return qfalse;
}

static void DF3_SetPlayerLocked( int entID, qboolean locked )
{
	gentity_t	*ent = &g_entities[0];

	player_locked = locked;
	if ( ent && ent->client )
	{//stop him too
		VectorClear(ent->client->ps.velocity);
	}
}

static void DF3_SetLockPlayerWeapons( int entID, qboolean locked )
{
	gentity_t	*ent = &g_entities[0];

	ent->flags &= ~FL_LOCK_PLAYER_WEAPONS;

	if( locked )
	{
		ent->flags |= FL_LOCK_PLAYER_WEAPONS;
	}

}

static void DF3_SetNoImpactDamage( int entID, qboolean noImp )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_SetNoImpactDamage: invalid entID %d\n", entID);
		return;
	}

	ent->flags &= ~FL_NO_IMPACT_DMG;

	if( noImp )
	{
		ent->flags |= FL_NO_IMPACT_DMG;
	}

}

static void DF3_RemoveEnt( gentity_t *victim )
{
	if (!victim || !victim->inuse)
	{
		return;
	}

	if( victim->client )
	{
		if ( victim->client->NPC_class == CLASS_VEHICLE )
		{//eject everyone out of a vehicle that's about to remove itself
			Vehicle_t *pVeh = victim->m_pVehicle;
			if ( pVeh && pVeh->m_pVehicleInfo )
			{
				pVeh->m_pVehicleInfo->EjectAll( pVeh );
			}
		}
		//ClientDisconnect(ent);
		victim->s.eFlags |= EF_NODRAW;
		victim->svFlags &= ~SVF_NPC;
		victim->s.eType = ET_INVISIBLE;
		victim->contents = 0;
		victim->health = 0;
		victim->targetname = nullptr;

		if ( victim->NPC && victim->NPC->tempGoal != nullptr )
		{
			G_FreeEntity( victim->NPC->tempGoal );
			victim->NPC->tempGoal = nullptr;
		}
		if ( victim->client->ps.saberEntityNum != ENTITYNUM_NONE && victim->client->ps.saberEntityNum > 0 )
		{
			if ( g_entities[victim->client->ps.saberEntityNum].inuse )
			{
				G_FreeEntity( &g_entities[victim->client->ps.saberEntityNum] );
			}
			victim->client->ps.saberEntityNum = ENTITYNUM_NONE;
		}
		//Disappear in half a second
		victim->e_ThinkFunc = thinkF_G_FreeEntity;
		victim->nextthink = level.time + DF3_MsToUs( 500 );
		return;
	}
	else
	{
		victim->e_ThinkFunc = thinkF_G_FreeEntity;
		victim->nextthink = level.time + DF3_MsToUs( 100 );
	}
}

void MakeOwnerInvis(gentity_t *self)
{
	if(self->owner && self->owner->client)
	{
		self->owner->client->ps.powerups[PW_CLOAKED] = level.time + DF3_MsToUs( 500 );
	}

	//HACKHGACLHACK!! - MCG
	self->e_ThinkFunc = thinkF_RemoveOwner;
	self->nextthink = level.time + DF3_MsToUs( 400 );
}

void MakeOwnerEnergy(gentity_t *self)
{
	if(self->owner && self->owner->client)
	{
//		self->owner->client->ps.powerups[PW_QUAD] = level.time + 1000;
	}

	G_FreeEntity(self);
}

void RemoveOwner (gentity_t *self)
{
	if ( self->owner && self->owner->inuse )
	{//I have an owner and they heavn't been freed yet
		Df3Game()->Remove( self->owner->s.number, "self" );
	}

	G_FreeEntity( self );
}

void CDf3GameInterface::SetVar( int taskID, int entID, const char *type_name, const char *data )
{
	int	vret = VariableDeclared( type_name ) ;
	float	float_data = 0.0f;
	float	val = 0.0f;

	if ( vret != VTYPE_NONE )
	{
		switch ( vret )
		{
		case VTYPE_FLOAT:
			//Check to see if increment command
			if ( (val = DF3_CheckStringCounterIncrement( data )) )
			{
				GetFloatVariable( type_name, &float_data );
				float_data += val;
			}
			else
			{
				float_data = Q_atof((char *) data);
			}
			SetFloatVariable( type_name, float_data );
			break;

		case VTYPE_STRING:
			SetStringVariable( type_name, data );
			break;

		case VTYPE_VECTOR:
			SetVectorVariable( type_name, (char *) data );
			break;
		}

		return;
	}

	DebugPrint( WL_ERROR, "%s variable or field not found!\n", type_name );
}

/*
-------------------------
GetFloatVariable
-------------------------
*/

// Static Singleton Instance.
CDf3GameInterface *CDf3GameInterface::m_pInstance = nullptr;

CDf3GameInterface *CDf3GameInterface::GetGame()
{
	if ( !CDf3GameInterface::m_pInstance )
	{
		CDf3GameInterface::m_pInstance = new CDf3GameInterface();
	}

	return CDf3GameInterface::m_pInstance;
}

void CDf3GameInterface::Destroy()
{
	if ( CDf3GameInterface::m_pInstance )
	{
		delete CDf3GameInterface::m_pInstance;
		CDf3GameInterface::m_pInstance = nullptr;
	}
}

// Determines whether or not a Game Element needs ICARUS information.
bool CDf3GameInterface::ValidEntity( gentity_t *pEntity )
{
	int i;

	// Targeted by a script.
	if ( pEntity->script_targetname && pEntity->script_targetname[0] )
		return true;

	// Potentially able to call a script.
	for ( i = 0; i < NUM_BSETS; i++ )
	{
		if VALIDSTRING( pEntity->behaviorSet[i] )
		{
			//Com_Printf( "WARNING: Entity %d (%s) has behaviorSet but no script_targetname -- using targetname\n", pEntity->s.number, pEntity->targetname );
			pEntity->script_targetname = G_NewString(pEntity->targetname);
			return true;
		}
	}

	return false;
}

// Prints a message in the center of the screen.
void	CDf3GameInterface::CenterPrint( const char *format, ... )
{
	va_list		argptr;
	char		text[1024];

	va_start (argptr, format);
	Q_vsnprintf (text, sizeof(text), format, argptr);
	va_end (argptr);

	// FIXME: added '!' so you can print something that's hasn't been precached, '@' searches only for precache text
	// this is just a TEMPORARY placeholder until objectives are in!!!  -- dmv 11/26/01

	if ((text[0] == '@') || text[0] == '!')	// It's a key
	{
		if( text[0] == '!')
		{
			gi.SendServerCommand( 0, "cp \"%s\"", (text+1) );
			return;
		}

		gi.SendServerCommand( 0, "cp \"%s\"", text );
	}

	DebugPrint( WL_VERBOSE, "%s\n", text); 	// Just a developers note
}

// Print a debug message.
void	CDf3GameInterface::DebugPrint( e_DebugPrintLevel level, const char *format, ... )
{
	//Don't print messages they don't want to see
	if ( g_ICARUSDebug->integer < level )
		return;

	va_list		argptr;
	char		text[1024];

	va_start (argptr, format);
	Q_vsnprintf (text, sizeof(text), format, argptr);
	va_end (argptr);

	//Add the color formatting
	switch ( level )
	{
		case WL_ERROR:
			Com_Printf ( S_COLOR_RED"ERROR: %s", text );
			break;

		case WL_WARNING:
			Com_Printf ( S_COLOR_YELLOW"WARNING: %s", text );
			break;

		case WL_DEBUG:
			{
				int		entNum;
				char	*buffer;

				entNum = -1;
				if ( sscanf( text, "%d", &entNum ) != 1 )
					entNum = -1;

				const int entFilter = GetEntFilter();
				if ( ( entFilter >= 0 ) && ( entFilter != entNum ) )
					return;

				buffer = ( strlen( text ) > 5 ) ? (char *)( text + 5 ) : (char *)"";

				if ( ( entNum < 0 ) || ( entNum >= MAX_GENTITIES ) )
					entNum = 0;

				Com_Printf ( S_COLOR_BLUE"DEBUG: %s(%d): %s\n", g_entities[entNum].script_targetname, entNum, buffer );
				break;
			}
		default:
		case WL_VERBOSE:
			Com_Printf ( S_COLOR_GREEN"INFO: %s", text );
			break;
	}
}

//Gets the current time
unsigned int CDf3GameInterface::GetTime( void )
{
	return (unsigned int)DF3_UsToMs( level.time );
}

//	 DWORD	CDf3GameInterface::GetTimeScale(void ) {}

// NOTE: This extern does not really fit here, fix later please...
extern void G_SoundBroadcast( gentity_t *ent, int soundIndex );
// Plays a sound from an entity.
int 	CDf3GameInterface::PlayIcarusSound( int taskID, int entID, const char *name, const char *channel )
{
	gentity_t		*ent = &g_entities[entID];
	char			finalName[MAX_QPATH];
	soundChannel_t	voice_chan = CHAN_VOICE; // set a default so the compiler doesn't bitch
	qboolean		type_voice = qfalse;

	Q_strncpyz( finalName, name, MAX_QPATH );
	Q_strlwr(finalName);

	COM_StripExtension( (const char *)finalName, finalName, sizeof(finalName) );

	int soundHandle = G_SoundIndex( (char *) finalName );
	bool bBroadcast = false;

	if ( ( Q_stricmp( channel, "CHAN_ANNOUNCER" ) == 0 ) || (ent->classname && Q_stricmp("target_scriptrunner", ent->classname ) == 0) ) {
		bBroadcast = true;
	}


	// moved here from further down so I can easily check channel-type without code dup...
	//
	if ( Q_stricmp( channel, "CHAN_VOICE" ) == 0 )
	{
		voice_chan = CHAN_VOICE;
		type_voice = qtrue;
	}
	else if ( Q_stricmp( channel, "CHAN_VOICE_ATTEN" ) == 0 )
	{
		voice_chan = CHAN_VOICE_ATTEN;
		type_voice = qtrue;
	}
	else if ( Q_stricmp( channel, "CHAN_VOICE_GLOBAL" ) == 0 ) // this should broadcast to everyone, put only casue animation on G_SoundOnEnt...
	{
		voice_chan = CHAN_VOICE_GLOBAL;
		type_voice = qtrue;
		bBroadcast = true;
	}

	// if we're in-camera, check for skipping cinematic and ifso, no subtitle print (since screen is not being
	//	updated anyway during skipping). This stops leftover subtitles being left onscreen after unskipping.
	//
	if (!in_camera ||
		(!g_skippingcin || !g_skippingcin->integer)
		)	// paranoia towards project end <g>
	{
		// Text on
		// certain NPC's we always want to use subtitles regardless of subtitle setting
		if (g_subtitles->integer == 1 || (ent->NPC && (ent->NPC->scriptFlags & SCF_USE_SUBTITLES) ) ) // Show all text
		{
			if ( in_camera)	// Cinematic
			{
				gi.SendServerCommand( 0, "ct \"%s\" %i", finalName, soundHandle );
			}
			else //if (precacheWav[i].speaker==SP_NONE)	//  lower screen text
			{
				gentity_t		*ent2 = &g_entities[0];
				// the numbers in here were either the original ones Bob entered (350), or one arrived at from checking the distance Chell stands at in stasis2 by the computer core that was submitted as a bug report...
				//
				if (bBroadcast || (DistanceSquared(ent->currentOrigin, ent2->currentOrigin) < ((voice_chan == CHAN_VOICE_ATTEN)?(350 * 350):(1200 * 1200)) ) )
				{
					gi.SendServerCommand( 0, "ct \"%s\" %i", finalName, soundHandle );
				}
			}
		}
		// Cinematic only
		else if (g_subtitles->integer == 2) // Show only talking head text and CINEMATIC
		{
			if ( in_camera)	// Cinematic text
			{
				gi.SendServerCommand( 0, "ct \"%s\" %i", finalName, soundHandle);
			}
		}
	}

	if ( type_voice )
	{
		const bool keepVoiceInFastMode = g_fastVoiceClock && g_fastVoiceClock->integer != 0
			&& gi.Cvar_VariableIntegerValue( "devMode" ) != 0;
		if ( g_timescale->value > 1.0f && !keepVoiceInFastMode )
		{//Skip the damn sound!
			return qtrue;
		}
		else
		{
			//This the voice channel
			G_SoundOnEnt( ent, voice_chan, ((char *) finalName) );
		}
		//Remember we're waiting for this
		DF3_TaskIDSet( ent, TID_CHAN_VOICE, taskID );
		//do not task_return complete
	//	if( voice_chan == CHAN_VOICE_GLOBAL )
	//	{
	//		G_SoundBroadcast( ent, soundHandle );
	//	}
		return qfalse;
	}

	if ( bBroadcast )
	{//Broadcast the sound
		G_SoundBroadcast( ent, soundHandle );
	}
	else
	{
		G_Sound( ent, soundHandle );
	}

	return qtrue;
}

// Lerps the origin and angles of an entity to the destination values.
void	CDf3GameInterface::Lerp2Pos( int taskID, int entID, vec3_t origin, vec3_t angles, float duration )
{
	gentity_t	*ent = &g_entities[entID];
	vec3_t		ang;
	int			i;

	if(!ent)
	{
		DebugPrint( WL_WARNING, "Lerp2Pos: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || ent->NPC || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		DebugPrint( WL_ERROR, "Lerp2Pos: ent %d is NOT a mover!\n", entID);
		return;
	}

	if ( ent->s.eType != ET_MOVER )
	{
		ent->s.eType = ET_MOVER;
	}

	//Don't allow a zero duration
	if ( duration == 0 )
		duration = 1;

	//
	// Movement

	moverState_t moverState = ent->moverState;

	if ( moverState == MOVER_POS1 || moverState == MOVER_2TO1 )
	{
		VectorCopy( ent->currentOrigin, ent->pos1 );
		VectorCopy( origin, ent->pos2 );

		if ( moverState == MOVER_POS1 )
		{//open the portal
			if ( ent->svFlags & SVF_MOVER_ADJ_AREA_PORTALS )
			{
				gi.AdjustAreaPortalState( ent, qtrue );
			}
		}

		moverState = MOVER_1TO2;
	}
	else /*if ( moverState == MOVER_POS2 || moverState == MOVER_1TO2 )*/
	{
		VectorCopy( ent->currentOrigin, ent->pos2 );
		VectorCopy( origin, ent->pos1 );

		moverState = MOVER_2TO1;
	}

	InitMoverTrData( ent );

	ent->s.pos.trDuration = DF3_MsFToUs( duration );

	// start it going
	MatchTeam( ent, moverState, level.time );
	//SetMoverState( ent, moverState, level.time );

	//Only do the angles if specified
	if ( angles != nullptr )
	{
		//
		// Rotation

		for ( i = 0; i < 3; i++ )
		{
			ang[i] = AngleDelta( angles[i], ent->currentAngles[i] );
			ent->s.apos.trDelta[i] = ( ang[i] / ( duration * 0.001f ) );
		}

		VectorCopy( ent->currentAngles, ent->s.apos.trBase );

		if ( ent->alt_fire )
		{
			ent->s.apos.trType = TR_LINEAR_STOP;
		}
		else
		{
			ent->s.apos.trType = TR_NONLINEAR_STOP;
		}
		ent->s.apos.trDuration = DF3_MsFToUs( duration );

		ent->s.apos.trTime = level.time;

		ent->e_ReachedFunc = reachedF_moveAndRotateCallback;
		DF3_TaskIDSet( ent, TID_ANGLE_FACE, taskID );
	}
	else
	{
		//Setup the last bits of information
		ent->e_ReachedFunc  = reachedF_moverCallback;
	}

	if ( ent->damage )
	{
		ent->e_BlockedFunc = blockedF_Blocked_Mover;
	}

	DF3_TaskIDSet( ent, TID_MOVE_NAV, taskID );
	// starting sound
	G_PlayDoorLoopSound( ent );
	G_PlayDoorSound( ent, BMS_START );	//??

	gi.linkentity( ent );
}

//	 void	CDf3GameInterface::Lerp2Origin( int taskID, int entID, vec3_t origin, float duration ) {}

// Lerps the angles to the destination value.
void	CDf3GameInterface::Lerp2Angles( int taskID, int entID, vec3_t angles, float duration )
{
	gentity_t	*ent = &g_entities[entID];
	vec3_t		ang;
	int			i;

	if(!ent)
	{
		DebugPrint( WL_WARNING, "Lerp2Angles: invalid entID %d\n", entID);
		return;
	}

	if ( ent->client || ent->NPC || Q_stricmp(ent->classname, "target_scriptrunner") == 0 )
	{
		DebugPrint( WL_ERROR, "Lerp2Angles: ent %d is NOT a mover!\n", entID);
		return;
	}

	//If we want an instant move, don't send 0...
	ent->s.apos.trDuration = (duration>0) ? DF3_MsFToUs( duration ) : DF3_MsToUs( 1 );

	for ( i = 0; i < 3; i++ )
	{
		ang [i] = AngleSubtract( angles[i], ent->currentAngles[i]);
		ent->s.apos.trDelta[i] = ( ang[i] / DF3_UsToSecF( ent->s.apos.trDuration ) );
	}

	VectorCopy( ent->currentAngles, ent->s.apos.trBase );

	if ( ent->alt_fire )
	{
		ent->s.apos.trType = TR_LINEAR_STOP;
	}
	else
	{
		ent->s.apos.trType = TR_NONLINEAR_STOP;
	}

	ent->s.apos.trTime = level.time;

	DF3_TaskIDSet( ent, TID_ANGLE_FACE, taskID );

	//ent->e_ReachedFunc = reachedF_NULL;
	ent->e_ThinkFunc = thinkF_anglerCallback;
	ent->nextthink = level.time + DF3_MsFToUs( duration );

	// starting sound
	G_PlayDoorLoopSound( ent );
	G_PlayDoorSound( ent, BMS_START );	//??

	gi.linkentity( ent );
}

// Gets the value of a tag by the give name.


void CDf3GameInterface::SyncScriptCvar( const char *name, const char *data )
{
	if ( !DF3_HasScriptCvar( gi.GameDesc(), name ) )
	{
		return;
	}
	float float_data = 0.0f;
	if ( GetFloatVariable( name, &float_data ) )
	{
		gi.cvar_set( name, va( "%d", (int)float_data ) );
	}
	else if ( data )
	{
		gi.cvar_set( name, data );
	}
}
// Uses an entity.
void	CDf3GameInterface::Use( int entID, const char *name )
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		DebugPrint( WL_WARNING, "Use: invalid entID %d\n", entID );
		return;
	}

	if( !name || !name[0] )
	{
		DebugPrint( WL_WARNING, "Use: string is NULL!\n" );
		return;
	}

	if ( ent->s.number == 0 && ent->client && ent->client->NPC_class == CLASS_ATST )
	{//a player trying to get out of his ATST
		GEntity_UseFunc( ent->activator, ent, ent );
		return;
	}
	/*
	if ( ent->client )
	{//put the button on him, too, since some other things (like getting out of a vehicle?) check for the use button directly...
		ent->client->usercmd.buttons |= BUTTON_USE;
	}
	*/
	G_UseTargets2( ent, ent, name );
}

// Kill an entity.
void	CDf3GameInterface::Kill( int entID, const char *name )
{
	gentity_t	*ent = &g_entities[entID];
	gentity_t	*victim = nullptr;
	int			o_health;

	if( !Q_stricmp( name, "self") )
	{
		victim = ent;
	}
	else if( !Q_stricmp( name, "enemy" ) )
	{
		victim = ent->enemy;
	}
	else
	{
		victim = G_Find (nullptr, FOFS(targetname), (char *) name );
	}

	if ( !victim )
	{
		DebugPrint( WL_WARNING, "Kill: can't find %s\n", name);
		return;
	}

	/*
	if ( victim == ent )
	{
		DebugPrint( WL_ERROR, "Kill: entity %s trying to kill self - not allowed!\n", name);
		return;
	}
	*/
	if ( victim == ent )
	{//don't ICARUS_FreeEnt me, I'm in the middle of a script!  (FIXME: shouldn't ICARUS handle this internally?)
		victim->svFlags |= SVF_KILLED_SELF;
	}

	o_health = victim->health;
	victim->health = 0;
	if ( victim->client )
	{
		victim->flags |= FL_NO_KNOCKBACK;
	}
	//G_SetEnemy(victim, ent);
	if( victim->e_DieFunc != dieF_NULL )	// check can be omitted
	{
		GEntity_DieFunc( victim, nullptr, nullptr, o_health, MOD_UNKNOWN );
	}
}

// Remove an entity.
void	CDf3GameInterface::Remove( int entID, const char *name )
{
	gentity_t *ent = &g_entities[entID];
	gentity_t	*victim = nullptr;

	if( !Q_stricmp( "self", name ) )
	{
		victim = ent;
		if ( !victim )
		{
			DebugPrint( WL_WARNING, "Remove: can't find %s\n", name );
			return;
		}
		DF3_RemoveEnt( victim );
	}
	else if( !Q_stricmp( "enemy", name ) )
	{
		victim = ent->enemy;
		if ( !victim )
		{
			DebugPrint( WL_WARNING, "Remove: can't find %s\n", name );
			return;
		}
		DF3_RemoveEnt( victim );
	}
	else
	{
		victim = G_Find( nullptr, FOFS(targetname), (char *) name );
		if ( !victim )
		{
			DebugPrint( WL_WARNING, "Remove: can't find %s\n", name );
			return;
		}

		while ( victim )
		{
			DF3_RemoveEnt( victim );
			victim = G_Find( victim, FOFS(targetname), (char *) name );
		}
	}
}

// Get a random (float) number.
float	CDf3GameInterface::Random( float min, float max )
{
	return Q_flrand( min, max );
}

void	CDf3GameInterface::Play( int taskID, int entID, const char *type, const char *name )
{
	gentity_t *ent = &g_entities[entID];

	if ( !Q_stricmp( type, "PLAY_ROFF" ) )
	{
		// Try to load the requested ROFF
		if ( G_LoadRoff( name ) )
		{
			ent->roff = G_NewString( name );

			// Start the roff from the beginning
			ent->roff_ctr = 0;

			//Save this off for later
			DF3_TaskIDSet( ent, TID_MOVE_NAV, taskID );

			// Let the ROFF playing start.
			ent->next_roff_time = level.time;

			// These need to be initialised up front...
			VectorCopy( ent->currentOrigin, ent->pos1 );
			VectorCopy( ent->currentAngles, ent->pos2 );
			gi.linkentity( ent );
		}
	}
}

//Camera functions


using SetHandlerFn = bool (*)( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data );

struct SetDispatchEntry
{
	setType_t    id;
	SetHandlerFn fn;
};

static bool DF3_HandleSet_ORIGIN( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		sscanf( data, "%f %f %f", &vector_data[0], &vector_data[1], &vector_data[2] );
		G_SetOrigin( ent, vector_data );
		if ( Q_strncmp( "NPC_", ent->classname, 4 ) == 0 )
		{//hack for moving spawners
			VectorCopy( vector_data, ent->s.origin);
		}
		if ( ent->client )
		{//clear jump start positions so we don't take damage when we land...
			ent->client->ps.jumpZStart = ent->client->ps.forceJumpZStart = vector_data[2];
		}
		gi.linkentity( ent );
		return false;

	return false;
}

static bool DF3_HandleSet_COPY_ORIGIN( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetCopyOrigin( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_ANGLES( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		//DF3_SetAngles( entID, *(vec3_t *) data);
		sscanf( data, "%f %f %f", &vector_data[0], &vector_data[1], &vector_data[2] );
		DF3_SetAngles( entID, vector_data);
		return false;

	return false;
}

static bool DF3_HandleSet_XVELOCITY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetVelocity( entID, 0, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_ZVELOCITY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetVelocity( entID, 2, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_Z_OFFSET( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetOriginOffset( entID, 2, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_ENEMY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetEnemy( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_LEADER( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetLeader( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_NAVGOAL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if ( DF3_SetNavGoal( entID, (char *) data ) )
		{
			DF3_TaskIDSet( ent, TID_MOVE_NAV, taskID );
			return true;	//Don't call it back
		}
		return false;

	return false;
}

static bool DF3_HandleSet_ANIM_UPPER( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if ( DF3_SetAnimUpper( entID, (char *) data ) )
		{
			G_TaskIDClear( &ent->taskID[TID_ANIM_BOTH] );//We only want to wait for the top
			DF3_TaskIDSet( ent, TID_ANIM_UPPER, taskID );
			return true;	//Don't call it back
		}
		return false;

	return false;
}

static bool DF3_HandleSet_ANIM_LOWER( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if ( DF3_SetAnimLower( entID, (char *) data ) )
		{
			G_TaskIDClear( &ent->taskID[TID_ANIM_BOTH] );//We only want to wait for the bottom
			DF3_TaskIDSet( ent, TID_ANIM_LOWER, taskID );
			return true;	//Don't call it back
		}
		return false;

	return false;
}

static bool DF3_HandleSet_ANIM_BOTH( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		{
			int	both = 0;
			if ( DF3_SetAnimUpper( entID, (char *) data ) )
			{
				DF3_TaskIDSet( ent, TID_ANIM_UPPER, taskID );
				both++;
			}
			else
			{
				self->DebugPrint( IGameInterface::WL_ERROR, "SetAnimUpper: %s does not have anim %s!\n", ent->targetname, (char *)data );
			}
			if ( DF3_SetAnimLower( entID, (char *) data ) )
			{
				DF3_TaskIDSet( ent, TID_ANIM_LOWER, taskID );
				both++;
			}
			else
			{
				self->DebugPrint( IGameInterface::WL_ERROR, "SetAnimLower: %s does not have anim %s!\n", ent->targetname, (char *)data );
			}
			if ( both >= 2 )
			{
				DF3_TaskIDSet( ent, TID_ANIM_BOTH, taskID );
			}
			if ( both )
			{
				return true;	//Don't call it back
			}
		}
		return false;

	return false;
}

static bool DF3_HandleSet_ANIM_HOLDTIME_LOWER( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetAnimHoldTime( entID, int_data, qtrue );
		G_TaskIDClear( &ent->taskID[TID_ANIM_BOTH] );//We only want to wait for the bottom
		DF3_TaskIDSet( ent, TID_ANIM_LOWER, taskID );
		return true;	//Don't call it back
		return false;

	return false;
}

static bool DF3_HandleSet_ANIM_HOLDTIME_UPPER( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetAnimHoldTime( entID, int_data, qfalse );
		G_TaskIDClear( &ent->taskID[TID_ANIM_BOTH] );//We only want to wait for the top
		DF3_TaskIDSet( ent, TID_ANIM_UPPER, taskID );
		return true;	//Don't call it back
		return false;

	return false;
}

static bool DF3_HandleSet_ANIM_HOLDTIME_BOTH( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetAnimHoldTime( entID, int_data, qfalse );
		DF3_SetAnimHoldTime( entID, int_data, qtrue );
		DF3_TaskIDSet( ent, TID_ANIM_BOTH, taskID );
		DF3_TaskIDSet( ent, TID_ANIM_UPPER, taskID );
		DF3_TaskIDSet( ent, TID_ANIM_LOWER, taskID );
		return true;	//Don't call it back
		return false;

	return false;
}

static bool DF3_HandleSet_PLAYER_TEAM( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetPlayerTeam( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_ENEMY_TEAM( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetEnemyTeam( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_HEALTH( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetHealth( entID, int_data );
		return false;

	return false;
}

static bool DF3_HandleSet_ARMOR( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetArmor( entID, int_data );
		return false;

	return false;
}

static bool DF3_HandleSet_BEHAVIOR_STATE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if( !DF3_SetBState( entID, (char *) data ) )
		{
			DF3_TaskIDSet( ent, TID_BSTATE, taskID );
			return true;//don't complete
		}
		return false;

	return false;
}

static bool DF3_HandleSet_DEFAULT_BSTATE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetDefaultBState( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_DPITCH( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetDPitch( entID, float_data );
		DF3_TaskIDSet( ent, TID_ANGLE_FACE, taskID );
		return true;
		return false;

	return false;
}

static bool DF3_HandleSet_DYAW( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetDYaw( entID, float_data );
		DF3_TaskIDSet( ent, TID_ANGLE_FACE, taskID );
		return true;
		return false;

	return false;
}

static bool DF3_HandleSet_VIEWTARGET( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetViewTarget( entID, (char *) data );
		DF3_TaskIDSet( ent, TID_ANGLE_FACE, taskID );
		return true;
		return false;

	return false;
}

static bool DF3_HandleSet_WATCHTARGET( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetWatchTarget( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_VIEWENTITY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		G_SetViewEntity( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_LOOPSOUND( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetLoopSound( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_WEAPON( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetWeapon ( entID, (char *) data);
		return false;

	return false;
}

static bool DF3_HandleSet_ITEM( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetItem ( entID, (char *) data);
		return false;

	return false;
}

static bool DF3_HandleSet_WALKSPEED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetWalkSpeed ( entID, int_data);
		return false;

	return false;
}

static bool DF3_HandleSet_RUNSPEED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetRunSpeed ( entID, int_data);
		return false;

	return false;
}

static bool DF3_HandleSet_WIDTH( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetWidth( entID, int_data );
		return true;
		return false;

	return false;
}

static bool DF3_HandleSet_YAWSPEED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetYawSpeed ( entID, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_AGGRESSION( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetAggression ( entID, int_data);
		return false;

	return false;
}

static bool DF3_HandleSet_AIM( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetAim ( entID, int_data);
		return false;

	return false;
}

static bool DF3_HandleSet_GRAVITY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetGravity ( entID, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_WAIT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetWait( entID, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_FOLLOWDIST( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetFollowDist( entID, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_SCALE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetScale( entID, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_RENDER_CULL_RADIUS( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetRenderCullRadius(entID, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_COUNT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetCount( entID, (char *) data);
		return false;

	return false;
}

static bool DF3_HandleSet_SHOT_SPACING( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetShotSpacing( entID, int_data );
		return false;

	return false;
}

static bool DF3_HandleSet_IGNOREPAIN( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetIgnorePain( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			DF3_SetIgnorePain( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_IGNOREENEMIES( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetIgnoreEnemies( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			DF3_SetIgnoreEnemies( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_IGNOREALERTS( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetIgnoreAlerts( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			DF3_SetIgnoreAlerts( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_DONTSHOOT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetDontShoot( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			DF3_SetDontShoot( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_DONTFIRE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetDontFire( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			DF3_SetDontFire( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_LOCKED_ENEMY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetLockedEnemy( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			DF3_SetLockedEnemy( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_NOTARGET( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetNoTarget( entID, qtrue);
		else if(!Q_stricmp("false", ((char *)data)))
			DF3_SetNoTarget( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_SHOOTDIST( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetShootDist( entID, float_data );
		return false;

	return false;
}

static bool DF3_HandleSet_TIMESCALE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetTimeScale( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_VISRANGE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetVisrange( entID, float_data );
		return false;

	return false;
}

static bool DF3_HandleSet_EARSHOT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_SetEarshot( entID, float_data );
		return false;

	return false;
}

static bool DF3_HandleSet_TARGETNAME( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetTargetName( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_LOCATION( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if ( !DF3_SetLocation( entID, (char *) data ) )
		{
			DF3_TaskIDSet( ent, TID_LOCATION, taskID );
			return true;
		}
		return false;

	return false;
}

static bool DF3_HandleSet_PAINTARGET( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetPainTarget( entID, (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_PARM1( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		G_SetParm( entID, (toSet-SET_PARM1), (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_SPAWNSCRIPT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if( !DF3_SetBehaviorSet(entID, toSet, (char *) data) )
			self->DebugPrint( IGameInterface::WL_ERROR, "SetBehaviorSet: Invalid bSet %s\n", GetStringForID( setTable, toSet ) );
		return false;

	return false;
}

static bool DF3_HandleSet_NO_MINDTRICK( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetNoMindTrick( entID, qtrue);
		else
			DF3_SetNoMindTrick( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_CINEMATIC_SKIPSCRIPT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetCinematicSkipScript((char *) data);
		return false;

	return false;
}

static bool DF3_HandleSet_RAILCENTERTRACKLOCKED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		Rail_LockCenterOfTrack((char *) data);
		return false;

	return false;
}

static bool DF3_HandleSet_RAILCENTERTRACKUNLOCKED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		Rail_UnLockCenterOfTrack((char *) data);
		return false;

	return false;
}

static bool DF3_HandleSet_DELAYSCRIPTTIME( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetDelayScriptTime( entID, int_data );
		return false;

	return false;
}

static bool DF3_HandleSet_CROUCHED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetCrouched( entID, qtrue);
		else
			DF3_SetCrouched( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_WALKING( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetWalking( entID, qtrue);
		else
			DF3_SetWalking( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_RUNNING( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetRunning( entID, qtrue);
		else
			DF3_SetRunning( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_CHASE_ENEMIES( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetChaseEnemies( entID, qtrue);
		else
			DF3_SetChaseEnemies( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_LOOK_FOR_ENEMIES( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetLookForEnemies( entID, qtrue);
		else
			DF3_SetLookForEnemies( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_FACE_MOVE_DIR( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetFaceMoveDir( entID, qtrue);
		else
			DF3_SetFaceMoveDir( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_ALT_FIRE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetAltFire( entID, qtrue);
		else
			DF3_SetAltFire( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_DONT_FLEE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetDontFlee( entID, qtrue);
		else
			DF3_SetDontFlee( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_FORCED_MARCH( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetForcedMarch( entID, qtrue);
		else
			DF3_SetForcedMarch( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_NO_COMBAT_TALK( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetCombatTalk( entID, qtrue);
		else
			DF3_SetCombatTalk( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_NO_ALERT_TALK( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetAlertTalk( entID, qtrue);
		else
			DF3_SetAlertTalk( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_USE_CP_NEAREST( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetUseCpNearest( entID, qtrue);
		else
			DF3_SetUseCpNearest( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_NO_FORCE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetNoForce( entID, qtrue);
		else
			DF3_SetNoForce( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_NO_ACROBATICS( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetNoAcrobatics( entID, qtrue);
		else
			DF3_SetNoAcrobatics( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_USE_SUBTITLES( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetUseSubtitles( entID, qtrue);
		else
			DF3_SetUseSubtitles( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_NO_FALLTODEATH( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetNoFallToDeath( entID, qtrue);
		else
			DF3_SetNoFallToDeath( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_DISMEMBERABLE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetDismemberable( entID, qtrue);
		else
			DF3_SetDismemberable( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_MORELIGHT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetMoreLight( entID, qtrue);
		else
			DF3_SetMoreLight( entID, qfalse);
		return false;


	return false;
}

static bool DF3_HandleSet_UNDYING( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetUndying( entID, qtrue);
		else
			DF3_SetUndying( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_INVINCIBLE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetInvincible( entID, qtrue);
		else
			DF3_SetInvincible( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_NOAVOID( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
			DF3_SetNoAvoid( entID, qtrue);
		else
			DF3_SetNoAvoid( entID, qfalse);
		return false;

	return false;
}

static bool DF3_HandleSet_SOLID( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			if ( !DF3_SetSolid( entID, qtrue) )
			{
				DF3_TaskIDSet( ent, TID_RESIZE, taskID );
				return true;
			}
		}
		else
		{
			DF3_SetSolid( entID, qfalse);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_INVISIBLE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if( !Q_stricmp("true", ((char *)data)) )
			DF3_SetInvisible( entID, qtrue );
		else
			DF3_SetInvisible( entID, qfalse );
		return false;

	return false;
}

static bool DF3_HandleSet_VAMPIRE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if( !Q_stricmp("true", ((char *)data)) )
			DF3_SetVampire( entID, qtrue );
		else
			DF3_SetVampire( entID, qfalse );
		return false;

	return false;
}

static bool DF3_HandleSet_FORCE_INVINCIBLE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetForceInvincible( ent, (qboolean)(Q_stricmp("true", (const char *)data) == 0) );
		return false;

	return false;
}

static bool DF3_HandleSet_PLAYER_LOCKED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if( !Q_stricmp("true", ((char *)data)) )
			DF3_SetPlayerLocked( entID, qtrue );
		else
			DF3_SetPlayerLocked( entID, qfalse );
		return false;

	return false;
}

static bool DF3_HandleSet_LOCK_PLAYER_WEAPONS( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if( !Q_stricmp("true", ((char *)data)) )
			DF3_SetLockPlayerWeapons( entID, qtrue );
		else
			DF3_SetLockPlayerWeapons( entID, qfalse );
		return false;

	return false;
}

static bool DF3_HandleSet_NO_IMPACT_DAMAGE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if( !Q_stricmp("true", ((char *)data)) )
			DF3_SetNoImpactDamage( entID, qtrue );
		else
			DF3_SetNoImpactDamage( entID, qfalse );
		return false;

	return false;
}

static bool DF3_HandleSet_FORWARDMOVE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetForwardMove( entID, int_data);
		return false;

	return false;
}

static bool DF3_HandleSet_LOCKYAW( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetLockAngle( entID, data);
		return false;

	return false;
}

static bool DF3_HandleSet_CAMERA_GROUP( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_CameraGroup(entID, (char *)data);
		return false;
	return false;
}

static bool DF3_HandleSet_CAMERA_GROUP_Z_OFS( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_CameraGroupZOfs( float_data );
		return false;
	return false;
}

static bool DF3_HandleSet_LOOK_TARGET( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_LookTarget(entID, (char *)data);
		return false;

	return false;
}

static bool DF3_HandleSet_ADDRHANDBOLT_MODEL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_AddRHandModel(entID, (char *)data);
		return false;

	return false;
}

static bool DF3_HandleSet_REMOVERHANDBOLT_MODEL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_RemoveRHandModel(entID, (char *)data);
		return false;

	return false;
}

static bool DF3_HandleSet_ADDLHANDBOLT_MODEL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_AddLHandModel(entID, (char *)data);
		return false;

	return false;
}

static bool DF3_HandleSet_REMOVELHANDBOLT_MODEL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_RemoveLHandModel(entID, (char *)data);
		return false;

	return false;
}

static bool DF3_HandleSet_FACEEYESCLOSED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		float_data = Q_atof((char *) data);
		DF3_Face(entID, toSet, float_data);
		return false;

	return false;
}

static bool DF3_HandleSet_CENTERTEXT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		self->CenterPrint( (char *)data );
		return false;

	return false;
}

static bool DF3_HandleSet_CENTERTEXTCOLOR( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetCenterTextColor ( (char *)data );
		return false;
	return false;
}

static bool DF3_HandleSet_PLAYER_USABLE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetPlayerUsable(entID, qtrue);
		}
		else
		{
			DF3_SetPlayerUsable(entID, qfalse);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_STARTFRAME( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetStartFrame(entID, int_data);
		return false;

	return false;
}

static bool DF3_HandleSet_ENDFRAME( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetEndFrame(entID, int_data);

		DF3_TaskIDSet( ent, TID_ANIM_BOTH, taskID );
		return true;
		return false;

	return false;
}

static bool DF3_HandleSet_ANIMFRAME( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		int_data = atoi((char *) data);
		DF3_SetAnimFrame(entID, int_data);
		return true;
		return false;

	return false;
}

static bool DF3_HandleSet_LOOP_ANIM( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetLoopAnim(entID, qtrue);
		}
		else
		{
			DF3_SetLoopAnim(entID, qfalse);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_SABERACTIVE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetSaberActive( ent, (qboolean)(Q_stricmp("true", (const char *)data) == 0) );
		return false;

	return false;
}

static bool DF3_HandleSet_SABER1BLADEON( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetSaberBladeActive( ent, 0, atoi((const char *)data), qtrue );
		return false;

	return false;
}

static bool DF3_HandleSet_SABER1BLADEOFF( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetSaberBladeActive( ent, 0, atoi((const char *)data), qfalse );
		return false;

	return false;
}

static bool DF3_HandleSet_SABER2BLADEON( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetSaberBladeActive( ent, 1, atoi((const char *)data), qtrue );
		return false;

	return false;
}

static bool DF3_HandleSet_SABER2BLADEOFF( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetSaberBladeActive( ent, 1, atoi((const char *)data), qfalse );
		return false;

	return false;
}

static bool DF3_HandleSet_DAMAGEENTITY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		G_ScriptDamageEntity( ent, atoi((const char *)data) );
		return false;

	return false;
}

static bool DF3_HandleSet_SABER_ORIGIN( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		sscanf( data, "%f %f %f", &vector_data[0], &vector_data[1], &vector_data[2] );
		WP_SetSaberOrigin( ent, vector_data );
		return false;

	return false;
}

static bool DF3_HandleSet_DMG_BY_HEAVY_WEAP_ONLY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		G_SetDmgByHeavyWeapOnly( ent, (qboolean)(Q_stricmp("true", (const char *)data) == 0) );
		return false;

	return false;
}

static bool DF3_HandleSet_SHIELDED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		G_SetShielded( ent, (qboolean)(Q_stricmp("true", (const char *)data) == 0) );
		return false;

	return false;
}

static bool DF3_HandleSet_NO_GROUPS( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetNoGroups( entID, qtrue );
		}
		else
		{
			DF3_SetNoGroups( entID, qfalse );
		}
		return false;

	return false;
}

static bool DF3_HandleSet_FIRE_WEAPON( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetFireWeapon( entID, qtrue);
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			DF3_SetFireWeapon( entID, qfalse);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_SAFE_REMOVE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetSafeRemove( entID, qtrue);
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			DF3_SetSafeRemove( entID, qfalse);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_INACTIVE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetInactive( entID, qtrue);
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			DF3_SetInactive( entID, qfalse);
		}
		else if(!Q_stricmp("unlocked", ((char *)data)))
		{
extern void UnLockDoors(gentity_t *const ent);
			UnLockDoors(&g_entities[entID]);
		}
		else if(!Q_stricmp("locked", ((char *)data)))
		{
extern void LockDoors(gentity_t *const ent);
			LockDoors(&g_entities[entID]);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_END_SCREENDISSOLVE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		gi.SendConsoleCommand( "endscreendissolve\n");
		return false;

	return false;
}

static bool DF3_HandleSet_FUNC_USABLE_VISIBLE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetFuncUsableVisible( entID, qtrue);
		}
		else if(!Q_stricmp("false", ((char *)data)))
		{
			DF3_SetFuncUsableVisible( entID, qfalse);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_NO_KNOCKBACK( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		G_SetNoKnockback( ent, (qboolean)(Q_stricmp("true", (const char *)data) == 0) );
		return false;

	return false;
}

static bool DF3_HandleSet_VIDEO_PLAY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		// CIN-13: skip scripted in-game videos when the player is already skipping a cutscene.
		if ( !DF3_ShouldSkipQueuedVideo( g_skippingcin && g_skippingcin->integer != 0 ) )
		{
			gi.SendConsoleCommand( va("inGameCinematic %s\n", (char *)data) );
		}
		return false;

	return false;
}

static bool DF3_HandleSet_VIDEO_FADE_IN( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			gi.cvar_set("cl_VidFadeUp", "1");
		}
		else
		{
			gi.cvar_set("cl_VidFadeUp", "0");
		}
		return false;

	return false;
}

static bool DF3_HandleSet_VIDEO_FADE_OUT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			gi.cvar_set("cl_VidFadeDown", "1");
		}
		else
		{
			gi.cvar_set("cl_VidFadeDown", "0");
		}
		return false;
	return false;
}

static bool DF3_HandleSet_OBJECTIVE_SHOW( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		missionInfo_Updated = qtrue;	// Activate flashing text
		gi.cvar_set("cg_updatedDataPadObjective", "1");

		DF3_SetObjective((const char *) data ,SET_OBJ_SHOW);
		DF3_SetObjective((const char *) data ,SET_OBJ_PENDING);
		return false;
	return false;
}

static bool DF3_HandleSet_OBJECTIVE_HIDE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetObjective((const char *) data ,SET_OBJ_HIDE);
		return false;
	return false;
}

static bool DF3_HandleSet_OBJECTIVE_SUCCEEDED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		missionInfo_Updated = qtrue;	// Activate flashing text
		gi.cvar_set("cg_updatedDataPadObjective", "1");
		DF3_SetObjective((const char *) data ,SET_OBJ_SUCCEEDED);
		return false;
	return false;
}

static bool DF3_HandleSet_OBJECTIVE_SUCCEEDED_NO_UPDATE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetObjective((const char *) data ,SET_OBJ_SUCCEEDED);
		return false;
	return false;
}

static bool DF3_HandleSet_OBJECTIVE_FAILED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetObjective((const char *) data ,SET_OBJ_FAILED);
		return false;

	return false;
}

static bool DF3_HandleSet_MISSIONFAILED( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetMissionFailed((const char *) data);
		return false;

	return false;
}

static bool DF3_HandleSet_CLOSINGCREDITS( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		gi.cvar_set("cg_endcredits", "1");
		G_RpgOnCampaignCleared();
		return false;

	return false;
}

static bool DF3_HandleSet_SKILL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
//		//can never be set
		return false;

	return false;
}

static bool DF3_HandleSet_DISABLE_SHADER_ANIM( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetDisableShaderAnims( entID, qtrue);
		}
		else
		{
			DF3_SetDisableShaderAnims( entID, qfalse);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_SHADER_ANIM( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			DF3_SetShaderAnim( entID, qtrue);
		}
		else
		{
			DF3_SetShaderAnim( entID, qfalse);
		}
		return false;

	return false;
}

static bool DF3_HandleSet_MUSIC_STATE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetMusicState( (char *) data );
		return false;

	return false;
}

static bool DF3_HandleSet_CLEAN_DAMAGING_ENTS( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		G_CleanDamagingEnts();
		return false;

	return false;
}

static bool DF3_HandleSet_HUD( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if(!Q_stricmp("true", ((char *)data)))
		{
			gi.cvar_set("cg_drawHUD", "1");
		}
		else
		{
			gi.cvar_set("cg_drawHUD", "0");
		}
		return false;

	return false;
}

static bool DF3_HandleSet_FORCE_HEAL_LEVEL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		static_assert( SET_FORCE_JUMP_LEVEL - SET_FORCE_HEAL_LEVEL == FP_LEVITATION,
			"SET_FORCE_JUMP_LEVEL does not line up with FP_LEVITATION" );
		static_assert( SET_FORCE_SPEED_LEVEL - SET_FORCE_HEAL_LEVEL == FP_SPEED,
			"SET_FORCE_SPEED_LEVEL does not line up with FP_SPEED" );
		static_assert( SET_FORCE_PUSH_LEVEL - SET_FORCE_HEAL_LEVEL == FP_PUSH,
			"SET_FORCE_PUSH_LEVEL does not line up with FP_PUSH" );
		static_assert( SET_FORCE_PULL_LEVEL - SET_FORCE_HEAL_LEVEL == FP_PULL,
			"SET_FORCE_PULL_LEVEL does not line up with FP_PULL" );
		static_assert( SET_FORCE_MINDTRICK_LEVEL - SET_FORCE_HEAL_LEVEL == FP_TELEPATHY,
			"SET_FORCE_MINDTRICK_LEVEL does not line up with FP_TELEPATHY" );
		static_assert( SET_FORCE_GRIP_LEVEL - SET_FORCE_HEAL_LEVEL == FP_GRIP,
			"SET_FORCE_GRIP_LEVEL does not line up with FP_GRIP" );
		static_assert( SET_FORCE_LIGHTNING_LEVEL - SET_FORCE_HEAL_LEVEL == FP_LIGHTNING,
			"SET_FORCE_LIGHTNING_LEVEL does not line up with FP_LIGHTNING" );
		static_assert( SET_SABER_THROW - SET_FORCE_HEAL_LEVEL == FP_SABERTHROW,
			"SET_SABER_THROW does not line up with FP_SABERTHROW" );
		static_assert( SET_SABER_DEFENSE - SET_FORCE_HEAL_LEVEL == FP_SABER_DEFENSE,
			"SET_SABER_DEFENSE does not line up with FP_SABER_DEFENSE" );
		static_assert( SET_SABER_OFFENSE - SET_FORCE_HEAL_LEVEL == FP_SABER_OFFENSE,
			"SET_SABER_OFFENSE does not line up with FP_SABER_OFFENSE" );
		static_assert( SET_FORCE_RAGE_LEVEL - SET_FORCE_HEAL_LEVEL == FP_RAGE,
			"SET_FORCE_RAGE_LEVEL does not line up with FP_RAGE" );
		static_assert( SET_FORCE_PROTECT_LEVEL - SET_FORCE_HEAL_LEVEL == FP_PROTECT,
			"SET_FORCE_PROTECT_LEVEL does not line up with FP_PROTECT" );
		static_assert( SET_FORCE_ABSORB_LEVEL - SET_FORCE_HEAL_LEVEL == FP_ABSORB,
			"SET_FORCE_ABSORB_LEVEL does not line up with FP_ABSORB" );
		static_assert( SET_FORCE_DRAIN_LEVEL - SET_FORCE_HEAL_LEVEL == FP_DRAIN,
			"SET_FORCE_DRAIN_LEVEL does not line up with FP_DRAIN" );
		static_assert( SET_FORCE_SIGHT_LEVEL - SET_FORCE_HEAL_LEVEL == FP_SEE,
			"SET_FORCE_SIGHT_LEVEL does not line up with FP_SEE" );
		int_data = atoi((char *) data);
		WP_SetForcePowerLevel( ent, (toSet-SET_FORCE_HEAL_LEVEL), int_data );
		return false;

	return false;
}

static bool DF3_HandleSet_HOLOGRAM( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
	{
		const qboolean enable = ( Q_stricmp( "true", (const char *)data ) == 0 || atoi( (const char *)data ) != 0 ) ? qtrue : qfalse;
		if ( ent->client ) {
			ent->client->ps.powerups[PW_HOLOGRAM] = enable ? TIME_INFINITE : 0;
		}
		if ( enable ) {
			ent->s.powerups |= ( 1 << PW_HOLOGRAM );
		} else {
			ent->s.powerups &= ~( 1 << PW_HOLOGRAM );
		}
		return false;
	}

	return false;
}

static bool DF3_HandleSet_SPAWN_NPC( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
	{
		extern void NPC_PrecacheByClassName( const char *type );
		extern void NPC_Spawn( gentity_t *ent, gentity_t *other, gentity_t *activator );
		char npcType[64] = {};
		char npcTarget[64] = {};
		const char *p = (const char *)data;
		if ( p && p[0] ) {
			const char *tok = COM_Parse( &p );
			Q_strncpyz( npcType, tok, sizeof( npcType ) );
			tok = COM_Parse( &p );
			if ( tok && tok[0] ) {
				Q_strncpyz( npcTarget, tok, sizeof( npcTarget ) );
			}
		}
		if ( npcType[0] ) {
			// Avoid duplicate spawns when a script re-triggers the same targetname.
			if ( npcTarget[0] && G_Find( nullptr, FOFS( script_targetname ), npcTarget ) != nullptr ) {
				return false;
			}
			gentity_t *spawner = G_Spawn();
			if ( spawner ) {
				spawner->e_ThinkFunc = thinkF_G_FreeEntity;
				spawner->nextthink = level.time + FRAMETIME;
				G_SetOrigin( spawner, ent->currentOrigin );
				VectorCopy( spawner->currentOrigin, spawner->s.origin );
				VectorCopy( ent->s.angles, spawner->s.angles );
				spawner->spawnflags = 32 | 64 | 128; // CINEMATIC | NOTSOLID | STARTINSOLID
				spawner->NPC_type = Q_strlwr( G_NewString( npcType ) );
				if ( npcTarget[0] ) {
					spawner->NPC_targetname = G_NewString( npcTarget );
				}
				spawner->count = 1;
				spawner->delay = 0;
				spawner->wait = -1;
				gi.linkentity( spawner );
				NPC_PrecacheByClassName( spawner->NPC_type );
				NPC_Spawn( spawner, spawner, spawner );
			}
		}
		return false;
	}

	return false;
}

static bool DF3_HandleSet_SABER1( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetSaber( &g_entities[entID], toSet-SET_SABER1, (char *)data );
		return false;

	return false;
}

static bool DF3_HandleSet_SECURITY_KEY( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_GiveSecurityKey( entID, (char *)data );
		return false;

	return false;
}

static bool DF3_HandleSet_DISMEMBER_LIMB( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		G_DismemberLimbByName( ent, (const char *)data );
		return false;
	return false;
}

static bool DF3_HandleSet_NO_PVS_CULL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		DF3_SetBroadcast( entID, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		return false;
	// Set a Saboteur to cloak (true) or un-cloak (false).
	return false;
}

static bool DF3_HandleSet_CLOAK( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
extern void Saboteur_Cloak( gentity_t *self );
		if( Q_stricmp("true", ((char *)data)) == 0 )
		{
			Saboteur_Cloak( &g_entities[entID] );
		}
		else
		{
			Saboteur_Decloak( &g_entities[entID] );
		}
		return false;
	return false;
}

static bool DF3_HandleSet_FORCE_HEAL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetForcePowerForced( ent, FP_HEAL, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		return false;
	return false;
}

static bool DF3_HandleSet_FORCE_PUSH( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetForcePowerForced( ent, FP_PUSH, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		return false;
	return false;
}

static bool DF3_HandleSet_FORCE_PUSH_FAKE( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		ForceThrow( ent, qfalse, qtrue );
		return false;
	return false;
}

static bool DF3_HandleSet_FORCE_PULL( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetForcePowerForced( ent, FP_PULL, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		return false;
	return false;
}

static bool DF3_HandleSet_FORCE_GRIP( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetForcePowerForced( ent, FP_GRIP, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		return false;
	return false;
}

static bool DF3_HandleSet_FORCE_LIGHTNING( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetForcePowerForced( ent, FP_LIGHTNING, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		return false;
	return false;
}

static bool DF3_HandleSet_FORCE_PROTECT( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		WP_SetForcePowerForced( ent, FP_PROTECT, (qboolean)(Q_stricmp("true",(char*)data)==0) );
		return false;
	return false;
}

static bool DF3_HandleSet_WINTER_GEAR( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
	{
		Game_SetWinterGear( ent, entID, (qboolean)(Q_stricmp( "true", ((char *)data) ) == 0) );
		return false;
	}
	return false;
}

static bool DF3_HandleSet_NO_ANGLES( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		if ( entID >= 0 && entID < ENTITYNUM_WORLD )
		{
			if ( (Q_stricmp("true",(char*)data)==0) )
			{
				g_entities[entID].flags |= FL_NO_ANGLES;
			}
			else
			{
				g_entities[entID].flags &= ~FL_NO_ANGLES;
			}
		}
		return false;
	return false;
}

static bool DF3_HandleSet_SKIN( CDf3GameInterface *self, int taskID, int entID, gentity_t *ent, int toSet, const char *data )
{
	(void)self; (void)taskID; (void)entID; (void)ent; (void)toSet; (void)data;
	float float_data = 0.0f; (void)float_data;
	int int_data = 0; (void)int_data;
	vec3_t vector_data = { 0.0f, 0.0f, 0.0f }; (void)vector_data;
		// If this is a (fake) Player NPC or this IS the Player...
		{//just blindly sets whatever skin you set!  include full path after "base/"... eg: "models/players/tavion_new/model_possessed.skin"
			gentity_t *ent = &g_entities[entID];
			if ( ent && ent->inuse && ent->ghoul2.size() )
			{
				int iSkinID = gi.RE_RegisterSkin( (char *)data );
				if ( iSkinID )
				{
					gi.G2API_SetSkin( &ent->ghoul2[ent->playerModel], G_SkinIndex( (char *)data ), iSkinID );
				}
			}
		}
		return false;

	return false;
}


static const SetDispatchEntry kSetDispatchEntries[] =
{
	{ SET_ORIGIN, DF3_HandleSet_ORIGIN },
	{ SET_COPY_ORIGIN, DF3_HandleSet_COPY_ORIGIN },
	{ SET_ANGLES, DF3_HandleSet_ANGLES },
	{ SET_XVELOCITY, DF3_HandleSet_XVELOCITY },
	{ SET_ZVELOCITY, DF3_HandleSet_ZVELOCITY },
	{ SET_Z_OFFSET, DF3_HandleSet_Z_OFFSET },
	{ SET_ENEMY, DF3_HandleSet_ENEMY },
	{ SET_LEADER, DF3_HandleSet_LEADER },
	{ SET_NAVGOAL, DF3_HandleSet_NAVGOAL },
	{ SET_ANIM_UPPER, DF3_HandleSet_ANIM_UPPER },
	{ SET_ANIM_LOWER, DF3_HandleSet_ANIM_LOWER },
	{ SET_ANIM_BOTH, DF3_HandleSet_ANIM_BOTH },
	{ SET_ANIM_HOLDTIME_LOWER, DF3_HandleSet_ANIM_HOLDTIME_LOWER },
	{ SET_ANIM_HOLDTIME_UPPER, DF3_HandleSet_ANIM_HOLDTIME_UPPER },
	{ SET_ANIM_HOLDTIME_BOTH, DF3_HandleSet_ANIM_HOLDTIME_BOTH },
	{ SET_PLAYER_TEAM, DF3_HandleSet_PLAYER_TEAM },
	{ SET_ENEMY_TEAM, DF3_HandleSet_ENEMY_TEAM },
	{ SET_HEALTH, DF3_HandleSet_HEALTH },
	{ SET_ARMOR, DF3_HandleSet_ARMOR },
	{ SET_BEHAVIOR_STATE, DF3_HandleSet_BEHAVIOR_STATE },
	{ SET_DEFAULT_BSTATE, DF3_HandleSet_DEFAULT_BSTATE },
	{ SET_DPITCH, DF3_HandleSet_DPITCH },
	{ SET_DYAW, DF3_HandleSet_DYAW },
	{ SET_VIEWTARGET, DF3_HandleSet_VIEWTARGET },
	{ SET_WATCHTARGET, DF3_HandleSet_WATCHTARGET },
	{ SET_VIEWENTITY, DF3_HandleSet_VIEWENTITY },
	{ SET_LOOPSOUND, DF3_HandleSet_LOOPSOUND },
	{ SET_WEAPON, DF3_HandleSet_WEAPON },
	{ SET_ITEM, DF3_HandleSet_ITEM },
	{ SET_WALKSPEED, DF3_HandleSet_WALKSPEED },
	{ SET_RUNSPEED, DF3_HandleSet_RUNSPEED },
	{ SET_WIDTH, DF3_HandleSet_WIDTH },
	{ SET_YAWSPEED, DF3_HandleSet_YAWSPEED },
	{ SET_AGGRESSION, DF3_HandleSet_AGGRESSION },
	{ SET_AIM, DF3_HandleSet_AIM },
	{ SET_GRAVITY, DF3_HandleSet_GRAVITY },
	{ SET_WAIT, DF3_HandleSet_WAIT },
	{ SET_FOLLOWDIST, DF3_HandleSet_FOLLOWDIST },
	{ SET_SCALE, DF3_HandleSet_SCALE },
	{ SET_RENDER_CULL_RADIUS, DF3_HandleSet_RENDER_CULL_RADIUS },
	{ SET_COUNT, DF3_HandleSet_COUNT },
	{ SET_SHOT_SPACING, DF3_HandleSet_SHOT_SPACING },
	{ SET_IGNOREPAIN, DF3_HandleSet_IGNOREPAIN },
	{ SET_IGNOREENEMIES, DF3_HandleSet_IGNOREENEMIES },
	{ SET_IGNOREALERTS, DF3_HandleSet_IGNOREALERTS },
	{ SET_DONTSHOOT, DF3_HandleSet_DONTSHOOT },
	{ SET_DONTFIRE, DF3_HandleSet_DONTFIRE },
	{ SET_LOCKED_ENEMY, DF3_HandleSet_LOCKED_ENEMY },
	{ SET_NOTARGET, DF3_HandleSet_NOTARGET },
	{ SET_SHOOTDIST, DF3_HandleSet_SHOOTDIST },
	{ SET_TIMESCALE, DF3_HandleSet_TIMESCALE },
	{ SET_VISRANGE, DF3_HandleSet_VISRANGE },
	{ SET_EARSHOT, DF3_HandleSet_EARSHOT },
	{ SET_TARGETNAME, DF3_HandleSet_TARGETNAME },
	{ SET_LOCATION, DF3_HandleSet_LOCATION },
	{ SET_PAINTARGET, DF3_HandleSet_PAINTARGET },
	{ SET_PARM1, DF3_HandleSet_PARM1 },
	{ SET_PARM2, DF3_HandleSet_PARM1 },
	{ SET_PARM3, DF3_HandleSet_PARM1 },
	{ SET_PARM4, DF3_HandleSet_PARM1 },
	{ SET_PARM5, DF3_HandleSet_PARM1 },
	{ SET_PARM6, DF3_HandleSet_PARM1 },
	{ SET_PARM7, DF3_HandleSet_PARM1 },
	{ SET_PARM8, DF3_HandleSet_PARM1 },
	{ SET_PARM9, DF3_HandleSet_PARM1 },
	{ SET_PARM10, DF3_HandleSet_PARM1 },
	{ SET_PARM11, DF3_HandleSet_PARM1 },
	{ SET_PARM12, DF3_HandleSet_PARM1 },
	{ SET_PARM13, DF3_HandleSet_PARM1 },
	{ SET_PARM14, DF3_HandleSet_PARM1 },
	{ SET_PARM15, DF3_HandleSet_PARM1 },
	{ SET_PARM16, DF3_HandleSet_PARM1 },
	{ SET_SPAWNSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_USESCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_AWAKESCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_ANGERSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_ATTACKSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_VICTORYSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_PAINSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_FLEESCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_DEATHSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_DELAYEDSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_BLOCKEDSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_FFIRESCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_FFDEATHSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_MINDTRICKSCRIPT, DF3_HandleSet_SPAWNSCRIPT },
	{ SET_NO_MINDTRICK, DF3_HandleSet_NO_MINDTRICK },
	{ SET_CINEMATIC_SKIPSCRIPT, DF3_HandleSet_CINEMATIC_SKIPSCRIPT },
	{ SET_RAILCENTERTRACKLOCKED, DF3_HandleSet_RAILCENTERTRACKLOCKED },
	{ SET_RAILCENTERTRACKUNLOCKED, DF3_HandleSet_RAILCENTERTRACKUNLOCKED },
	{ SET_DELAYSCRIPTTIME, DF3_HandleSet_DELAYSCRIPTTIME },
	{ SET_CROUCHED, DF3_HandleSet_CROUCHED },
	{ SET_WALKING, DF3_HandleSet_WALKING },
	{ SET_RUNNING, DF3_HandleSet_RUNNING },
	{ SET_CHASE_ENEMIES, DF3_HandleSet_CHASE_ENEMIES },
	{ SET_LOOK_FOR_ENEMIES, DF3_HandleSet_LOOK_FOR_ENEMIES },
	{ SET_FACE_MOVE_DIR, DF3_HandleSet_FACE_MOVE_DIR },
	{ SET_ALT_FIRE, DF3_HandleSet_ALT_FIRE },
	{ SET_DONT_FLEE, DF3_HandleSet_DONT_FLEE },
	{ SET_FORCED_MARCH, DF3_HandleSet_FORCED_MARCH },
	{ SET_NO_COMBAT_TALK, DF3_HandleSet_NO_COMBAT_TALK },
	{ SET_NO_ALERT_TALK, DF3_HandleSet_NO_ALERT_TALK },
	{ SET_USE_CP_NEAREST, DF3_HandleSet_USE_CP_NEAREST },
	{ SET_NO_FORCE, DF3_HandleSet_NO_FORCE },
	{ SET_NO_ACROBATICS, DF3_HandleSet_NO_ACROBATICS },
	{ SET_USE_SUBTITLES, DF3_HandleSet_USE_SUBTITLES },
	{ SET_NO_FALLTODEATH, DF3_HandleSet_NO_FALLTODEATH },
	{ SET_DISMEMBERABLE, DF3_HandleSet_DISMEMBERABLE },
	{ SET_MORELIGHT, DF3_HandleSet_MORELIGHT },
	{ SET_UNDYING, DF3_HandleSet_UNDYING },
	{ SET_INVINCIBLE, DF3_HandleSet_INVINCIBLE },
	{ SET_NOAVOID, DF3_HandleSet_NOAVOID },
	{ SET_SOLID, DF3_HandleSet_SOLID },
	{ SET_INVISIBLE, DF3_HandleSet_INVISIBLE },
	{ SET_VAMPIRE, DF3_HandleSet_VAMPIRE },
	{ SET_FORCE_INVINCIBLE, DF3_HandleSet_FORCE_INVINCIBLE },
	{ SET_PLAYER_LOCKED, DF3_HandleSet_PLAYER_LOCKED },
	{ SET_LOCK_PLAYER_WEAPONS, DF3_HandleSet_LOCK_PLAYER_WEAPONS },
	{ SET_NO_IMPACT_DAMAGE, DF3_HandleSet_NO_IMPACT_DAMAGE },
	{ SET_FORWARDMOVE, DF3_HandleSet_FORWARDMOVE },
	{ SET_LOCKYAW, DF3_HandleSet_LOCKYAW },
	{ SET_CAMERA_GROUP, DF3_HandleSet_CAMERA_GROUP },
	{ SET_CAMERA_GROUP_Z_OFS, DF3_HandleSet_CAMERA_GROUP_Z_OFS },
	{ SET_LOOK_TARGET, DF3_HandleSet_LOOK_TARGET },
	{ SET_ADDRHANDBOLT_MODEL, DF3_HandleSet_ADDRHANDBOLT_MODEL },
	{ SET_REMOVERHANDBOLT_MODEL, DF3_HandleSet_REMOVERHANDBOLT_MODEL },
	{ SET_ADDLHANDBOLT_MODEL, DF3_HandleSet_ADDLHANDBOLT_MODEL },
	{ SET_REMOVELHANDBOLT_MODEL, DF3_HandleSet_REMOVELHANDBOLT_MODEL },
	{ SET_FACEEYESCLOSED, DF3_HandleSet_FACEEYESCLOSED },
	{ SET_FACEEYESOPENED, DF3_HandleSet_FACEEYESCLOSED },
	{ SET_FACENORMAL, DF3_HandleSet_FACEEYESCLOSED },
	{ SET_CENTERTEXT, DF3_HandleSet_CENTERTEXT },
	{ SET_CENTERTEXTCOLOR, DF3_HandleSet_CENTERTEXTCOLOR },
	{ SET_PLAYER_USABLE, DF3_HandleSet_PLAYER_USABLE },
	{ SET_STARTFRAME, DF3_HandleSet_STARTFRAME },
	{ SET_ENDFRAME, DF3_HandleSet_ENDFRAME },
	{ SET_ANIMFRAME, DF3_HandleSet_ANIMFRAME },
	{ SET_LOOP_ANIM, DF3_HandleSet_LOOP_ANIM },
	{ SET_SABERACTIVE, DF3_HandleSet_SABERACTIVE },
	{ SET_SABER1BLADEON, DF3_HandleSet_SABER1BLADEON },
	{ SET_SABER1BLADEOFF, DF3_HandleSet_SABER1BLADEOFF },
	{ SET_SABER2BLADEON, DF3_HandleSet_SABER2BLADEON },
	{ SET_SABER2BLADEOFF, DF3_HandleSet_SABER2BLADEOFF },
	{ SET_DAMAGEENTITY, DF3_HandleSet_DAMAGEENTITY },
	{ SET_SABER_ORIGIN, DF3_HandleSet_SABER_ORIGIN },
	{ SET_DMG_BY_HEAVY_WEAP_ONLY, DF3_HandleSet_DMG_BY_HEAVY_WEAP_ONLY },
	{ SET_SHIELDED, DF3_HandleSet_SHIELDED },
	{ SET_NO_GROUPS, DF3_HandleSet_NO_GROUPS },
	{ SET_FIRE_WEAPON, DF3_HandleSet_FIRE_WEAPON },
	{ SET_SAFE_REMOVE, DF3_HandleSet_SAFE_REMOVE },
	{ SET_INACTIVE, DF3_HandleSet_INACTIVE },
	{ SET_END_SCREENDISSOLVE, DF3_HandleSet_END_SCREENDISSOLVE },
	{ SET_FUNC_USABLE_VISIBLE, DF3_HandleSet_FUNC_USABLE_VISIBLE },
	{ SET_NO_KNOCKBACK, DF3_HandleSet_NO_KNOCKBACK },
	{ SET_VIDEO_PLAY, DF3_HandleSet_VIDEO_PLAY },
	{ SET_VIDEO_FADE_IN, DF3_HandleSet_VIDEO_FADE_IN },
	{ SET_VIDEO_FADE_OUT, DF3_HandleSet_VIDEO_FADE_OUT },
	{ SET_OBJECTIVE_SHOW, DF3_HandleSet_OBJECTIVE_SHOW },
	{ SET_OBJECTIVE_HIDE, DF3_HandleSet_OBJECTIVE_HIDE },
	{ SET_OBJECTIVE_SUCCEEDED, DF3_HandleSet_OBJECTIVE_SUCCEEDED },
	{ SET_OBJECTIVE_SUCCEEDED_NO_UPDATE, DF3_HandleSet_OBJECTIVE_SUCCEEDED_NO_UPDATE },
	{ SET_OBJECTIVE_FAILED, DF3_HandleSet_OBJECTIVE_FAILED },
	{ SET_MISSIONFAILED, DF3_HandleSet_MISSIONFAILED },
	{ SET_CLOSINGCREDITS, DF3_HandleSet_CLOSINGCREDITS },
	{ SET_SKILL, DF3_HandleSet_SKILL },
	{ SET_DISABLE_SHADER_ANIM, DF3_HandleSet_DISABLE_SHADER_ANIM },
	{ SET_SHADER_ANIM, DF3_HandleSet_SHADER_ANIM },
	{ SET_MUSIC_STATE, DF3_HandleSet_MUSIC_STATE },
	{ SET_CLEAN_DAMAGING_ENTS, DF3_HandleSet_CLEAN_DAMAGING_ENTS },
	{ SET_HUD, DF3_HandleSet_HUD },
	{ SET_FORCE_HEAL_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_JUMP_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_SPEED_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_PUSH_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_PULL_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_MINDTRICK_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_GRIP_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_LIGHTNING_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_SABER_THROW, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_SABER_DEFENSE, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_SABER_OFFENSE, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_RAGE_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_PROTECT_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_ABSORB_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_DRAIN_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_FORCE_SIGHT_LEVEL, DF3_HandleSet_FORCE_HEAL_LEVEL },
	{ SET_HOLOGRAM, DF3_HandleSet_HOLOGRAM },
	{ SET_SPAWN_NPC, DF3_HandleSet_SPAWN_NPC },
	{ SET_SABER1, DF3_HandleSet_SABER1 },
	{ SET_SABER2, DF3_HandleSet_SABER1 },
	{ SET_SECURITY_KEY, DF3_HandleSet_SECURITY_KEY },
	{ SET_DISMEMBER_LIMB, DF3_HandleSet_DISMEMBER_LIMB },
	{ SET_NO_PVS_CULL, DF3_HandleSet_NO_PVS_CULL },
	{ SET_CLOAK, DF3_HandleSet_CLOAK },
	{ SET_FORCE_HEAL, DF3_HandleSet_FORCE_HEAL },
	{ SET_FORCE_PUSH, DF3_HandleSet_FORCE_PUSH },
	{ SET_FORCE_PUSH_FAKE, DF3_HandleSet_FORCE_PUSH_FAKE },
	{ SET_FORCE_PULL, DF3_HandleSet_FORCE_PULL },
	{ SET_FORCE_GRIP, DF3_HandleSet_FORCE_GRIP },
	{ SET_FORCE_LIGHTNING, DF3_HandleSet_FORCE_LIGHTNING },
	{ SET_FORCE_PROTECT, DF3_HandleSet_FORCE_PROTECT },
	{ SET_WINTER_GEAR, DF3_HandleSet_WINTER_GEAR },
	{ SET_NO_ANGLES, DF3_HandleSet_NO_ANGLES },
	{ SET_SKIN, DF3_HandleSet_SKIN },
};

static SetHandlerFn DF3_LookupSetHandler( int toSet )
{
	static SetHandlerFn table[SET_];
	static bool initialized = false;
	if ( !initialized )
	{
		for ( const SetDispatchEntry &e : kSetDispatchEntries )
		{
			if ( e.id >= 0 && e.id < SET_ )
			{
				table[e.id] = e.fn;
			}
		}
		initialized = true;
	}
	if ( toSet < 0 || toSet >= SET_ )
	{
		return nullptr;
	}
	return table[toSet];
}

void CDf3GameInterface::Set( int taskID, int entID, const char *type_name, const char *data )
{
	gentity_t *ent = &g_entities[entID];

	if ( strlen( type_name ) > 5 && !Q_stricmpn( type_name, "cvar_", 5 ) )
	{
		gi.cvar_set( type_name + 5, data );
		if ( df3::script::Vm *vm = df3::script::GetVm( false ) )
			vm->CompleteTask( ent->m_iIcarusID, taskID );
		return;
	}

	const int toSet = GetIDForString( setTable, type_name );
	if ( SetHandlerFn fn = DF3_LookupSetHandler( toSet ) )
	{
		if ( fn( this, taskID, entID, ent, toSet, data ) )
		{
			return;
		}
	}
	else
	{
		SetVar( taskID, entID, type_name, data );
		SyncScriptCvar( type_name, data );
	}

	if ( df3::script::Vm *vm = df3::script::GetVm( false ) )
		vm->CompleteTask( ent->m_iIcarusID, taskID );
}

