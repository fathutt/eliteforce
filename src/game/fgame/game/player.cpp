// GAME-10: Decomposed (core Player lifecycle, initialization, state evaluation and damage)
//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/player.cpp                                $
// $Revision:: 590                                                            $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Class definition of the player.
//
#include <vector>
#include "_pch_cpp.h"
#include "entity.h"
#include "player.h"
#include "worldspawn.h"
#include "weapon.h"
#include "trigger.h"
#include "scriptmaster.h"
#include "path.h"
#include "navigate.h"
#include "misc.h"
#include "gravpath.h"
#include "armor.h"
#include "inventoryitem.h"
#include "gibs.h"
#include "actor.h"
#include "object.h"
#include "characterstate.h"
#include "weaputils.h"
#include "body.h"
#include "equipment.h"
#include "powerups.h"
#include "gamecmds.h"
#include "teammateroster.hpp"
#include <qcommon/gameplaymanager.h>

extern const float	standardTorsoMult = 0.75f;

const Vector power_color( 0.0f, 1.0f, 0.0f );
const Vector acolor( 1.0f, 1.0f, 1.0f );
const Vector bcolor( 0.5f, 0.0f, 0.0f );

const Vector damageNormalColor( 0.5f, 0.0f, 0.0f );
const Vector damageFireColor( 0.5f, 0.25f, 0.0f );

qboolean TryPush( int entnum, vec3_t move_origin, vec3_t move_end );

movecontrolfunc_t Player::MoveStartFuncs[] =
{
	NULL,					// MOVECONTROL_USER,       // Quake style
	NULL,					// MOVECONTROL_LEGS,       // Quake style, legs state system active
	NULL,					// MOVECONTROL_ANIM,       // move based on animation, with full collision testing
	NULL,					// MOVECONTROL_ABSOLUTE,   // move based on animation, with full collision testing but no turning
	NULL,					// MOVECONTROL_HANGING
	NULL,					// MOVECONTROL_WALLHUG
	NULL,					// MOVECONTROL_MONKEYBARS
	NULL,					// MOVECONTROL_PIPECRAWL
	NULL,					// MOVECONTROL_PIPEHANG
	NULL,					// MOVECONTROL_STEPUP
	NULL,					// MOVECONTROL_ROPE_GRAB
	NULL,					// MOVECONTROL_ROPE_RELEASE
	NULL,					// MOVECONTROL_ROPE_MOVE
	NULL,					// MOVECONTORL_PICKUPENEMY
	&Player::StartPush,			// MOVECONTROL_PUSH
	NULL,					// MOVECONTORL_CLIMBWALL
	&Player::StartUseAnim,		// MOVECONTROL_USEANIM
	NULL,					// MOVECONTROL_CROUCH
	&Player::StartLoopUseAnim,	// MOVECONTROL_LOOPUSEANIM
	&Player::SetupUseObject,	// MOVECONTROL_USEOBJECT
	&Player::StartCoolItemAnim,	// MOVECONTROL_COOLOBJECT
	&Player::StartFakePlayer	// MOVECONTROL_FAKEPLAYER
};

Player::Player()
{
	//
	// set the entity type
	//
	edict->s.eType       = ET_PLAYER;
	respawn_time         = -1;
	statemap_Legs        = NULL;
	statemap_Torso       = NULL;
	camera               = NULL;
	atobject             = NULL;
	atobject_dist        = 0;
	toucheduseanim       = NULL;
	useitem_in_use       = NULL;
	damage_blood         = 0;
	damage_count         = 0;
	damage_from          = vec_zero;
	damage_alpha         = 0;
	last_attack_button   = 0;
	attack_blocked       = false;
	shield_active        = false;
	canfall              = false;
	moveresult           = MOVERESULT_NONE;
	animspeed            = 0;
	airspeed             = 350;
	vehicle              = NULL;
	action_level         = 0;
	adjust_torso         = false;
	dual_wield_active    = false;
	cool_item            = NULL;
	weapons_holstered_by_code = false;
	actor_camera         = NULL;
	cool_camera          = NULL;

	_started = false;
	
	StopWatchingEntity();
	playerCameraMode = PLAYER_CAMERA_MODE_NORMAL;
	
	damage_multiplier    = 1;
	take_pain            = true;
	look_at_time			= 0;
	fakePlayer_active    = false;
	projdetonate			= false;
	
	_flashMaxTime = 0.0f;
	_flashMinTime = 0.0f;
	
	dont_turn_legs			= false;
	
	specialMoveChargeTime	= 3.0f;
	specialMoveCharge		= 0.0f;
	specialMoveEndTime		= 0.0f;
	playerKnockback			= 0.0f;
	knockbackMultiplier		= 1.0f;
	changedStanceTorso		= false;
	changedStanceLegs		= false;
	incomingMeleeAttack		= false;
	stanceNumber			= 1;
	points					= 0;
	bendTorsoMult			= standardTorsoMult;
	meleeAttackFlags		= 0;
	changingChar			= false;
	_isThirdPerson			= true; // This will get set later
	_finishActor			= 0;
	_finishState			= "";
	_doingFinishingMove		= false;
	_usingEntity			= false;
	_attackType				= "";
	_gameplayAnimIdx		= 1;
	_disableUseWeapon		= false;
	_infoHudOn				= false;
	_nextRegenTime			= 0;
	_useEntityStartTimer	= 0.0f;
	
	p_heuristics = new PlayerHeuristics;
	
	currentCallVolume = "";
	
	//Add the player to the teammates list 
	//Probably should be a better way to do this.
	TeamMateList.AddObject( this );
	
	// make sure that we are not overflowing the stats for players
	assert( STAT_LAST_STAT <= MAX_STATS );
	
	/* fov = (float)atof( Info_ValueForKey( client->pers.userinfo, "fov" ) );
	if ( fov < 1.0f )
	{
		fov = sv_defaultFov->value;
	}
	else if ( fov > 160.0f )
	{
		fov = 160.0f;
	} */

	fov = sv_defaultFov->value;
	//_userFovChoice = fov;
	
	if ( atoi( Info_ValueForKey( client->pers.userinfo, "mp_autoSwitchWeapons" ) ) )
		_autoSwitchWeapons = true;
	else
		_autoSwitchWeapons = false;
	
	//
	// set targetnameplayer
	//
	if ( !LoadingSavegame )
		SetTargetName( "player" );
	
	_powerup = NULL;
	_rune = NULL;
	_holdableItem = NULL;
	
	if ( !LoadingSavegame )
	{
		GameplayManager *gpm = GameplayManager::getTheGameplayManager();
		
		const str selectedHighlight( "target_selected_highlight" );
		if ( gpm->isDefined( selectedHighlight ) )
		{
			const str targetSelectedHighlightModelName( gpm->getDefine( selectedHighlight ) );
			_targetSelectedHighlight = new Entity;
			_targetSelectedHighlight->setModel( targetSelectedHighlightModelName );
			_targetSelectedHighlight->setSolidType( SOLID_NOT );
			_targetSelectedHighlight->setMoveType( MOVETYPE_NONE );
			_targetSelectedHighlight->takedamage = DAMAGE_NO;
			_targetSelectedHighlight->hideModel();
		}
		
		const str lockedHighlight( "target_locked_highlight" );
		if ( gpm->isDefined( lockedHighlight ) )
		{
			const str targetLockedHighlightModelName( gpm->getDefine( lockedHighlight ) );
			_targetLockedHighlight = new Entity;
			_targetLockedHighlight->setModel( targetLockedHighlightModelName );
			_targetLockedHighlight->setSolidType( SOLID_NOT );
			_targetLockedHighlight->setMoveType( MOVETYPE_NONE );
			_targetLockedHighlight->takedamage = DAMAGE_NO;
			_targetLockedHighlight->hideModel();
		}
	}
	
	Init();
	
	_viewMode = 0;
	
	addAffectingViewModes( gi.GetViewModeClassMask( "player" ) );
	
	_canTransferEnergy = false;
	
	_doDamageScreenFlash = false;
	
	const float standMaxZ = ( sv_defaultviewheight && sv_defaultviewheight->value > 0.0f && sv_defaultviewheight->value < 64.0f )
		? ( sv_defaultviewheight->value + 6.0f ) : (float)MAXS_Z;
	Vector maxs(MAXS_X,MAXS_Y,standMaxZ),mins(MINS_X,MINS_Y,MINS_Z);

	setSize( mins, maxs );
	
	// Setup ladder stuff
	
	_onLadder = false;
	_nextLadderTime = 0.0f;
	_ladderTop = 0.0f;
	
	_objectiveStates	= 0;
	_informationStates	= 0;
	_objectiveNameIndex = 0;

	_lastDamagedTimeFront = 0.0f;
	_lastDamagedTimeBack  = 0.0f;
	_lastDamagedTimeLeft  = 0.0f;
	_lastDamagedTimeRight = 0.0f;

	_totalGameFrames = 0;
	_updateGameFrames = true;

	_nextPainShaderTime = 0.0f;
	_lastPainShaderMod = MOD_NONE;

	_validPlayerModel = false;

	_secretsFound = 0;

	_allowActionMusic = true;

	setSkill( skill->integer );

	_needToSendBranchDialog = false;
	_branchDialogActor = NULL;
}

Player::~Player()
{	
	if ( p_heuristics )
	{
		p_heuristics->SaveHeuristics( this );	
		delete p_heuristics;
	}
	
	Sentient *player;
	player = this;
	
	if ( TeamMateList.ObjectInList( player ) )
		TeamMateList.RemoveObject( player );
	
	edict->s.modelindex = 0;
	
	freeConditionals( legs_conditionals );
	freeConditionals( torso_conditionals );
	
	removePowerup();
	removeRune();
	removeHoldableItem();
	
	clearFinishingMove(NULL);
}

void Player::Init( void )
{

	InitClient();
	InitPhysics();
	InitWorldEffects();
	InitSound();
	InitView();
	InitState();
	InitEdict();
	InitModel();
	InitWeapons();
	InitInventory();
	InitHealth();
	//InitArmorValue();
	InitStats();
	
	_dialogEntnum = ENTITYNUM_NONE;
	_dialogSoundIndex = -1;
	_dialogTextSoundIndex = -1;

	client->ps.objectiveNameIndex = -1;
	
	edict->s.clientNum = client->ps.clientNum ;
	
	LoadStateTable();
	
	_logfile_started = false;
	
	removePowerup();
	removeRune();
	removeHoldableItem();

	_nextEnergyTransferTime = 0.0f;
	_nextPainShaderTime = 0.0f;
	
	edict->s.renderfx &= ~RF_FORCE_ALPHA;
	
	setAlpha( 1.0f );
	
	if ( !LoadingSavegame )
	{
		ChooseSpawnPoint();
	}
	
	clearAllHuds();


	_backpackAttachOffset = Vector( -12, -9, 0 );
	_backpackAttachAngles = Vector( 0, 90, 90 );

	_flagAttachOffset = Vector( -96, -16, 0 );
	_flagAttachAngles = Vector( 0, 90, 90 );

	_cameraCutThisFrame = false;

	//Clear out deaththread
	

	// Make sure we put the player back into the world
	
	link();
}

void Player::InitEdict( void )
{
	// entity state stuff
	setSolidType( SOLID_BBOX );
	setMoveType( MOVETYPE_WALK );
	const float standMaxZ = ( sv_defaultviewheight && sv_defaultviewheight->value > 0.0f && sv_defaultviewheight->value < 64.0f )
		? ( sv_defaultviewheight->value + 6.0f ) : (float)MAXS_Z;
	setSize( Vector( MINS_X, MINS_Y, 0.0f ), Vector( MAXS_X, MAXS_Y, standMaxZ ) );
	edict->clipmask	 = MASK_PLAYERSOLID;
	edict->svflags		&= ~SVF_DEADMONSTER;
	edict->svflags    &= ~SVF_HIDEOWNER;
	edict->ownerNum    = ENTITYNUM_NONE;
	
	// clear entity state values
	edict->s.eFlags		= 0;
	edict->s.frame	      = 0;
	
	// players have precise shadows
	edict->s.renderfx |= RF_SHADOW_PRECISE;
}

void Player::InitSound( void )
{
	//
	// reset the music
	//
	client->ps.current_music_mood  = mood_normal;
	client->ps.fallback_music_mood = mood_normal;
	ChangeMusic( "normal", "normal", false );
	
	client->ps.music_volume           = 1.0f;
	client->ps.music_volume_fade_time = 0.0f;
	
	_allowMusicDucking					= true;
	client->ps.allowMusicDucking		= true;
	
	ChangeMusicVolume( 1.0f, 0.0f );
	
	music_forced = false;
	
	// Reset the reverb stuff
	
	client->ps.reverb_type  = eax_generic;
	client->ps.reverb_level = 0;
	SetReverb( client->ps.reverb_type, client->ps.reverb_level );
}

void Player::InitClient( void )
{
	// save things that should be saved before memset-ing the client
	// during loadgame, ps.stats is loaded before this point, so don't trample that data
	int savedstats[ sizeof( client->ps.stats ) ]; // only a few hundred bytes
	assert( sizeof( savedstats ) < 2048 ); // should be allocated if it gets too big

	memcpy( savedstats, client->ps.stats, sizeof( client->ps.stats ) );
	client_persistant_t	savedpers = client->pers;

	memset( client, 0, sizeof( *client ) );

	client->pers = savedpers;
	memcpy( client->ps.stats, savedstats, sizeof( client->ps.stats ) );
	
	client->ps.clientNum = client - game.clients;
	client->ps.vehicleoffset[0] = 0;
	client->ps.vehicleoffset[1] = 0;
	client->ps.vehicleoffset[2] = 0;
	client->ps.in_vehicle = false;

	client->ps.viewheight = (int) sv_defaultviewheight->value;
	client->ps.pm_defaultviewheight = (int) sv_defaultviewheight->value;
}

void Player::InitState( void )
{
	gibbed             = false;
	pain               = 0;
	accumulated_pain   = 0;
	nextpaintime       = 0.0f;
	knockdown          = false;
	pain_dir           = PAIN_NONE;
	pain_type          = MOD_NONE;
	takedamage			 = DAMAGE_AIM;
	deadflag				 = DEAD_NO;
	flags					&= ~FL_NO_KNOCKBACK;
	flags					|= ( FL_BLOOD | FL_DIE_GIBS );
	
	if ( !com_blood->integer )
	{
		flags &= ~FL_BLOOD;
		flags &= ~FL_DIE_GIBS;
	}
}

void Player::InitModel( const char *modelName )
{
	orientation_t orient;
	int anim;
	int tagnum;
	int i;
	
	
	// Reset all surface to visible
	
	for ( i = 0 ; i < MAX_MODEL_SURFACES ; i++ )
	{
		edict->s.surfaces[ i ] &= ~MDL_SURFACE_NODRAW;
	}
	
	if ( modelName )
		setModel( modelName );
	else
		setModel( str( g_playermodel->string ) + ".tik" );
	
	SetControllerTag( HEAD_TAG,   gi.Tag_NumForName( edict->s.modelindex, "Bip01 Head" ) );
	SetControllerTag( TORSO_TAG,  gi.Tag_NumForName( edict->s.modelindex, "Bip01 Spine1" ) );
	SetControllerTag( R_ARM_TAG,  gi.Tag_NumForName( edict->s.modelindex, R_ARM_NAME ) );
	SetControllerTag( L_ARM_TAG,  gi.Tag_NumForName( edict->s.modelindex, L_ARM_NAME ) );
	SetControllerTag( MOUTH_TAG,   gi.Tag_NumForName( edict->s.modelindex, "tag_mouth" ) );
	
	anim = gi.Anim_NumForName( edict->s.modelindex, "stand_idle" );
	
	tagnum = gi.Tag_NumForName( edict->s.modelindex, "Bip01 R Foot" ) & TAG_MASK;
	orient = gi.Tag_Orientation( edict->s.modelindex, anim, 0, tagnum, 1.0f, NULL, NULL );
	base_rightfoot_pos = orient.origin;
	base_rightfoot_pos.z = 0;
	
	tagnum = gi.Tag_NumForName( edict->s.modelindex, "Bip01 L Foot" ) & TAG_MASK;
	orient = gi.Tag_Orientation( edict->s.modelindex, anim, 0, tagnum, 1.0f, NULL, NULL );
	base_leftfoot_pos = orient.origin;
	base_leftfoot_pos.z = 0;
	
	showModel();
	
	yawing_left = false;
	yawing_right = false;
}

void Player::InitPhysics( void )
{
	// Physics stuff
	oldvelocity = vec_zero;
	velocity    = vec_zero;
	old_v_angle = v_angle;
	gravity     = 1.0;
	falling     = false;
	hardimpact  = false;
	mass			= 200;
	setContents( CONTENTS_BODY );
	memset( &last_ucmd, 0, sizeof( last_ucmd ) );

	_forcedMoveType = PM_NONE;
}

void Player::InitWorldEffects( void )
{
	// world effects
	next_drown_time    = 0;
	next_painsound_time    = 0;
	air_finished       = level.time + 20.0f;
	old_waterlevel     = 0;
	drown_damage       = 0.0f;
}

void Player::InitView( void )
{
	// view stuff
	camera         = NULL;
	v_angle			= vec_zero;
	SetViewAngles( v_angle );
	viewheight	   = STAND_EYE_HEIGHT;
	
	head_target       = NULL;
	targetEnemy  = NULL;
	targetEnemyLocked = false;
	_targetedEntity		= NULL;
	
	// blend stuff
	damage_blend	= vec_zero;
}

void Player::InitStats( void )
{
	if ( p_heuristics )
	{
		p_heuristics->LoadHeuristics();
		p_heuristics->ClearLevelStatistics();
	}
}

void Player::ChooseSpawnPoint( void )
{
	str thread;
	// set up the player's spawn location
	SelectSpawnPoint( origin, angles, thread );
	setOrigin( origin	+ Vector( "0 0 1" ) );
	origin.copyTo( edict->s.origin2 );
	edict->s.renderfx |= RF_FRAMELERP;
	
	KillBox( this );
	
	setAngles( angles );
	SetViewAngles( angles );
	
	if ( thread.length() )
	{
		ExecuteThread( thread );
	}
}

void Player::EndLevel( Event * )
{
	// this happens here to avoid the last frame (displayed while loading) from being fullbright or whatever
	setViewMode( "none" );

	if ( health > max_health )
	{
		health = max_health;
	}
	
	if ( health < 1.0f )
	{
		health = 1.0f;
	}

	_updateGameFrames = false;
}

void Player::LevelCleanup( void )
{
	// Do any re-initialization things that affect visuals that aren't supposed to be visible to player
	// reset stats that aren't supposed to carry across missions, i.e. only between sublevels
	// should only be called in single player
	
	if( !gi.areSublevels( level.mapname, level.nextmap ) && client )
	{
		client->ps.stats[ STAT_ENEMIES_KILLED ] = 0;
		client->ps.stats[ STAT_TEAMMATES_KILLED ] = 0;
		client->ps.stats[ STAT_SHOTS_FIRED ] = 0;
		client->ps.stats[ STAT_SHOTS_HIT ] = 0;
		client->ps.stats[ STAT_MISSION_DURATION ] =0;
	}

	client->ps.pm_flags &= ~PMF_NIGHTVISION;
}

void Player::Respawn( Event * )
{
	_logfile_started = false;
}

void Player::SetDeltaAngles( void )
{
	int i;
	
	// Use v_angle since we may be in a camera
	for( i = 0; i < 3; i++ )
	{
		client->ps.delta_angles[ i ] = ANGLE2SHORT( v_angle[ i ] );
	}
}

void Player::Dead( Event * )
{
	
	CancelEventsOfType( EV_Player_Dead );
	
	animate->StopAnimatingAtEnd();
	
	if ( edict->s.torso_anim & ANIM_BLEND )
		animate->StopAnimatingAtEnd(torso);
	
	//if ( ( pain_type == MOD_VAPORIZE || pain_type == MOD_VAPORIZE_COMP || pain_type == MOD_VAPORIZE_DISRUPTOR ) && ( edict->s.eFlags | EF_EFFECT_PHASER ) && ( edict->s.alpha > 0.0f ) )
	if ( ( ( pain_type == MOD_VAPORIZE ) || ( pain_type == MOD_VAPORIZE_COMP ) || 
		( pain_type == MOD_VAPORIZE_DISRUPTOR ) || ( pain_type == MOD_VAPORIZE_PHOTON ) || ( pain_type == MOD_SNIPER ) ) && 
		( edict->s.alpha > 0.0f ) && ( level.time < respawn_time ) )
	{
		PostEvent( EV_Player_Dead, FRAMETIME );
		return;
	}
	
	deadflag = DEAD_DEAD;
	
	// stop animating
	//animate->StopAnimating( legs );
	
	// increase player's death count
	if ( p_heuristics )
		p_heuristics->IncrementNumberOfDeaths();	
	
	// Heuristics Stay Persistant Regardless of deaths.
	if ( p_heuristics )
		p_heuristics->SaveHeuristics( this );
	
	//pick random player killed string.
	int i = G_RandomInt( 10 ) + 1;
	str playerKilled = "PlayerKilled";
	playerKilled += i;
	G_MissionFailed(playerKilled);
	
	_updateGameFrames = false;
}

void Player::Killed( Event *ev )
{
	int      meansofdeath;
	Vector direction;
	
	meansofdeath = ev->GetInteger( 4 );
	direction    = ev->GetVector( 7 );
	
	pain_type = (meansOfDeath_t)meansofdeath;

	damage_from = direction;

	SpawnDamageEffect( (meansOfDeath_t)meansofdeath );

	animate->ClearTorsoAnim();
	animate->ClearLegsAnim();
	
	deadflag	= DEAD_DYING;
	
	respawn_time = level.time + 1.0f;
	
	edict->clipmask = MASK_DEADSOLID;
	edict->svflags |= SVF_DEADMONSTER;
	
	setContents( CONTENTS_CORPSE );
	
	setMoveType( MOVETYPE_NONE );
	
	angles.x = 0;
	angles.z = 0;
	setAngles( angles );
	
	//
	// change music
	//
	ChangeMusic( "failure", "normal", true );
	
	health = 0;
	
	// Stop targeting monsters
	if( _targetedEntity != NULL)
	{
		_targetedEntity->edict->s.eFlags &= ~EF_DISPLAY_INFO;
		_targetedEntity = NULL;
	}
	
	// Post a dead event just in case
	PostEvent( EV_Player_Dead, 5.0f );
	
	dropRune();
	dropPowerup();
	removeHoldableItem();

	ClearNewActiveWeapon();
	
	// Now take away the rest of the weapons
	FreeInventory();
	

	_updateGameFrames = false;
}

void Player::Pain( Event *ev )
{
	float		damage,yawdiff;
	int      meansofdeath;
	Vector   dir,pos,attack_angle;
	
	damage	      = ev->GetFloat( 1 );
	meansofdeath   = ev->GetInteger( 3 );
	pos            = ev->GetVector( 4 );
	dir            = ev->GetVector( 5 );
	
	if ( !damage && !knockdown )
		return;
	
	client->ps.stats[ STAT_LAST_PAIN ] = (int) damage;
	
	// Determine direction
	attack_angle = dir.toAngles();
	yawdiff = torsoAngles[YAW] - attack_angle[YAW] + 180.0f;
	yawdiff = AngleNormalize180( yawdiff );
	
	if ( ( yawdiff > -45.0f ) && ( yawdiff < 45.0f ) )
		pain_dir = PAIN_FRONT;
	else if ( ( yawdiff < -45.0f ) && ( yawdiff > -135.0f ) )
		pain_dir = PAIN_LEFT;
	else if ( ( yawdiff > 45.0f ) && ( yawdiff < 135.0f ) )
		pain_dir = PAIN_RIGHT;
	else
		pain_dir = PAIN_REAR;
	
	// accumulate pain for animation purposes
	if ( take_pain )
	{
		accumulated_pain   += damage;
	}
	
	// Spawn off any damage effect if we get hit with a certain type of damage
	SpawnDamageEffect( (meansOfDeath_t)meansofdeath );
	
	pain_type          = (meansOfDeath_t)meansofdeath;
	
	// Only set the regular pain level if enough time since last pain has passed
	if ( ( level.time > nextpaintime ) && take_pain )
	{
		pain = damage;
	}

	if ( ( level.time > next_painsound_time ) && ( health > 0.0f ) )
	{
		if ( G_GetDatabaseFloat( "MOD", MOD_NumToName( meansofdeath ), "DoPainSound" ) )
		{
			next_painsound_time = level.time + 0.25f + G_Random( 0.25f );
			Sound( "snd_pain", CHAN_VOICE, DEFAULT_VOL, 300.0f );
		}
	}
	
	// add to the damage inflicted on a player this frame
	// the total will be turned into screen blends and view angle kicks
	// at the end of the frame

	damage_blood += damage;

	if ( deadflag == DEAD_NO )
	{
		if ( meansofdeath == MOD_DEATH_QUAD )
			damage_from = vec_zero;
		else
			damage_from = ev->GetVector( 5 ) * damage;
	}


	if ( meansofdeath == MOD_FIRE || meansofdeath == MOD_ON_FIRE )
		damage_blend = damageFireColor;
	else
		damage_blend = damageNormalColor;

	// Determine which side was hit

	if ( damage_from == vec_zero )
	{
		_lastDamagedTimeFront = level.time;
		_lastDamagedTimeLeft  = level.time;
		_lastDamagedTimeRight = level.time;
		_lastDamagedTimeBack  = level.time;
	}
	else
	{
		Vector damageAngles;
		float yaw;

		damageAngles = damage_from * -1.0f;
		damageAngles = damageAngles.toAngles();

		yaw = AngleNormalize180( AngleNormalize180( damageAngles[ YAW ] ) - AngleNormalize180( v_angle[ YAW ] ) );

		if ( ( yaw >= -45.0f ) && ( yaw <= 45.0f ) )
			_lastDamagedTimeFront = level.time;
		else if ( ( yaw > 45.0f ) && ( yaw < 135.0f ) )
			_lastDamagedTimeLeft = level.time;
		else if ( ( yaw < -45.0f ) && ( yaw > -135.0f ) )
			_lastDamagedTimeRight = level.time;
		else
			_lastDamagedTimeBack = level.time;
	}
}


//--------------------------------------------------------------
//
// Name:			SetState
// Class:			Player
//
// Description:		Sets the state machine to the specific legs and torso state specified
//
// Parameters:		const str& legsstate -- Legs state name
//					const str& torsostate -- Torso state name
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::SetState(const str& legsstate, const str& torsostate)
{
	animdone_Legs = false;
	animdone_Torso = false;
	
	movecontrol = MOVECONTROL_USER;
	
	currentState_Legs = statemap_Legs->FindState( legsstate.c_str() );
	currentState_Torso = statemap_Torso->FindState( torsostate.c_str() );
	
	str legsAnim( currentState_Legs->getLegAnim( *this, &legs_conditionals ) );
	if ( !animate->HasAnim(legsAnim) )
		legsAnim = getGameplayAnim(legsAnim);
	if ( legsAnim == "" )
	{
		partAnim[ legs ] = "";
		animate->ClearLegsAnim();
	}
	else if ( legsAnim != "none" )
	{
		SetAnim( legsAnim, legs );
	}
	
	str torsoAnim( currentState_Torso->getTorsoAnim( *this, &torso_conditionals ) );
	if ( !animate->HasAnim(torsoAnim) )
		torsoAnim = getGameplayAnim(torsoAnim);
	if ( torsoAnim == "" )
	{
		partAnim[ torso ] = "";
		animate->ClearTorsoAnim();
	}
	else if ( torsoAnim != "none" )
	{
		SetAnim( torsoAnim.c_str(), torso );
	}
	
	movecontrol = currentState_Legs->getMoveType();
	if ( ( movecontrol < ( sizeof( MoveStartFuncs ) / sizeof( MoveStartFuncs[ 0 ] ) ) ) && ( MoveStartFuncs[ movecontrol ] ) )
	{
		( this->*MoveStartFuncs[ movecontrol ] )();
	}
	
	// This seems breaks the secret move mode because it's called at a bad time and causes the client/server angles
	// to get out of sync because delta_angles is not updated correctly.
	// I don't think it's necessary to call it anyway, so I'm removing it.
	//SetViewAngles( v_angle );
}


//--------------------------------------------------------------
//
// Name:			LoadStateTable
// Class:			Player
//
// Description:		Loads the state table for the player.
//
// Parameters:		None
//
// Returns:			None
//
//--------------------------------------------------------------
void Player::LoadStateTable()
{
	statemap_Legs = NULL;
	statemap_Torso = NULL;

	freeConditionals( legs_conditionals );
	freeConditionals( torso_conditionals );

	statemap_Legs = GetStatemap( str( g_statefile->string ) + "_legs.dfscript", ( Condition<Class> * )Conditions, &legs_conditionals, false );
	statemap_Torso = GetStatemap( str( g_statefile->string ) + "_torso.dfscript", ( Condition<Class> * )Conditions, &torso_conditionals, false );

	SetState("STAND", "START");
}

void Player::ResetState( Event * )
{
	movecontrol = MOVECONTROL_USER;
	LoadStateTable();
}

void Player::EvaluateState( State *forceTorso, State *forceLegs )
{
	int count;
	State *laststate_Legs;
	State *laststate_Torso;
	State *startstate_Legs;
	State *startstate_Torso;
	movecontrol_t move;
	
	if ( getMoveType() == MOVETYPE_NOCLIP )
	{
		return;
	}
	
	// Evaluate the current state.
	// When the state changes, we reevaluate the state so that if the
	// conditions aren't met in the new state, we don't play one frame of
	// the animation for that state before going to the next state.
	startstate_Torso = laststate_Torso = currentState_Torso;
	count = 0;
	do
	{
		// since we could get into an infinite loop here, do a check
		// to make sure we don't.
		count++;
		if ( count > 10 )
		{
			gi.WDPrintf( "Possible infinite loop in state '%s'\n", currentState_Torso->getName() );
			assert( 0 );
			if ( count > 20 )
            {
				gi.Error( ERR_DROP, "Stopping due to possible infinite state loop\n" );
				break;
            }
		}
		
		laststate_Torso = currentState_Torso;
		
		if ( forceTorso )
			currentState_Torso = forceTorso;
		else
			currentState_Torso = currentState_Torso->Evaluate( *this, &torso_conditionals );
		
		animdone_Torso = false;
		if ( movecontrol != MOVECONTROL_LEGS )
		{
			animdone_Legs = false;
		}
		if ( laststate_Torso != currentState_Torso )
		{
			// Process exit commands of the last state
			laststate_Torso->ProcessExitCommands( this );
			
			// Process entry commands of the new state
			currentState_Torso->ProcessEntryCommands( this );
			
			if ( waitForState.length() && ( !waitForState.icmpn( currentState_Torso->getName(), waitForState.length() ) ) )
            {
				waitForState = "";
				PlayerDone( NULL );
            }
			
			move = currentState_Torso->getMoveType();
			
			str legsAnim( currentState_Torso->getLegAnim( *this, &torso_conditionals ) );
			if ( !animate->HasAnim(legsAnim) )
				legsAnim = getGameplayAnim(legsAnim);
			str torsoAnim( currentState_Torso->getTorsoAnim( *this, &torso_conditionals ) );
			if ( !animate->HasAnim(torsoAnim) )
				torsoAnim = getGameplayAnim(torsoAnim);
			
			if ( legsAnim != "" )
			{
				animdone_Legs = false;
				if ( !vehicle )
					SetAnim( legsAnim, legs );
			}
			else if ( move == MOVECONTROL_LEGS )
			{
				if ( !currentState_Legs )
				{
					animdone_Legs = false;
					currentState_Legs = statemap_Legs->FindState( "STAND" );
					legsAnim = currentState_Legs->getLegAnim( *this, &legs_conditionals );
					if ( !animate->HasAnim(legsAnim) )
						legsAnim = getGameplayAnim(legsAnim);
					if ( legsAnim == "" )
					{
						partAnim[ legs ] = "";
						animate->ClearLegsAnim();
					}
					else if ( legsAnim != "none" )
					{
						if ( !vehicle )
							SetAnim( legsAnim, legs );
					}
				}
			}
			else
			{
				partAnim[ legs ] = "";
				animate->ClearLegsAnim();
			}
			
			if ( torsoAnim == "" )
            {
				partAnim[ torso ] = "";
				animate->ClearTorsoAnim();
            }
			else if ( torsoAnim != "none" )
            {
				SetAnim( torsoAnim.c_str(), torso );
            }
			
			if ( movecontrol != move )
            {
				movecontrol = move;
				if ( ( move < ( sizeof( MoveStartFuncs ) / sizeof( MoveStartFuncs[ 0 ] ) ) ) && ( MoveStartFuncs[ move ] ) )
				{
					( this->*MoveStartFuncs[ move ] )();
				}
            }
			
			// This seems breaks the secret move mode because it's called at a bad time and causes the client/server angles
			// to get out of sync because delta_angles is not updated correctly.
			// I don't think it's necessary to call it anyway, so I'm removing it.
			//SetViewAngles( v_angle );
		}
	}
	while( laststate_Torso != currentState_Torso );
	  
	// Evaluate the current state.
	// When the state changes, we reevaluate the state so that if the
	// conditions aren't met in the new state, we don't play one frame of
	// the animation for that state before going to the next state.
	startstate_Legs = laststate_Legs = currentState_Legs;
	if ( movecontrol == MOVECONTROL_LEGS )
	{
		count = 0;
		do
		{
			// since we could get into an infinite loop here, do a check
			// to make sure we don't.
			count++;
			if ( count > 10 )
			{
				gi.WDPrintf( "Possible infinite loop in state '%s'\n", currentState_Legs->getName() );
				assert( 0 );
				if ( count > 20 )
				{
					gi.Error( ERR_DROP, "Stopping due to possible infinite state loop\n" );
					break;
				}
			}
			
			if ( !currentState_Legs )
			{
				currentState_Legs = statemap_Legs->FindState( "STAND" );
			}
			
			laststate_Legs = currentState_Legs;
			
			if ( forceLegs )
				currentState_Legs = forceLegs;
			else
				currentState_Legs = currentState_Legs->Evaluate( *this, &legs_conditionals );
			
			animdone_Legs = false;
			if ( laststate_Legs != currentState_Legs )
			{
				// Process exit commands of the last state
				laststate_Legs->ProcessExitCommands( this );
				
				// Process entry commands of the new state
				currentState_Legs->ProcessEntryCommands( this );
				
				if ( waitForState.length() && ( !waitForState.icmpn( currentState_Legs->getName(), waitForState.length() ) ) )
				{
					waitForState = "";
					PlayerDone( NULL );
				}
				
				str legsAnim( currentState_Legs->getLegAnim( *this, &legs_conditionals ) );
				if ( !animate->HasAnim(legsAnim) )
					legsAnim = getGameplayAnim(legsAnim);
				if ( legsAnim == "" )
				{
					partAnim[ legs ] = "";
					animate->ClearLegsAnim();
				}
				else if ( legsAnim != "none" )
				{
					if ( !vehicle )
						SetAnim( legsAnim, legs );
				}
			}
		}
		while( laststate_Legs != currentState_Legs );
	}
	else
	{
		currentState_Legs = NULL;
	}
	
	if ( g_showplayeranim->integer )
	{
		if ( last_leg_anim_name != animate->AnimName( legs ) )
		{
			gi.DPrintf( "Legs change from %s to %s\n", last_leg_anim_name.c_str(), animate->AnimName( legs ) );
			last_leg_anim_name = animate->AnimName( legs );
		}
		
		if ( last_torso_anim_name != animate->AnimName( torso ) )
		{
			gi.DPrintf( "Torso change from %s to %s\n", last_torso_anim_name.c_str(), animate->AnimName( torso ) );
			last_torso_anim_name = animate->AnimName( torso );
		}
	}
	
	if ( g_showplayerstate->integer )
	{
		if ( startstate_Legs != currentState_Legs )
		{
			gi.DPrintf( "Legs change from %s to %s\n",
				startstate_Legs ? startstate_Legs->getName() : "NULL",
				currentState_Legs ? currentState_Legs->getName() : "NULL" );
		}
		
		if ( startstate_Torso != currentState_Torso )
		{
			gi.DPrintf( "Torso change from %s to %s\n",
				startstate_Torso ? startstate_Torso->getName() : "NULL",
				currentState_Torso ? currentState_Torso->getName() : "NULL" );
		}
	}
	
	if ( g_showplayerweapon->integer )
	{
		Weapon *weapon;
		
		weapon = GetActiveWeapon( WEAPON_DUAL );
		
		if ( !weapon )
			weapon = GetActiveWeapon( WEAPON_RIGHT );
		
		if ( !weapon )
			weapon = GetActiveWeapon( WEAPON_LEFT );
		
		if ( weapon )
		{
			gi.DPrintf( "Weapon - anim %s, frame %d\n", weapon->animate->GetName().c_str(), weapon->animate->CurrentFrame() );
		}
	}
	
	// This is so we don't remember pain when we change to a state that has a PAIN condition
	pain = 0;
	// Every second drop accumulated pain by 1
	if ( ( float )( int )( level.time ) == level.time )
	{
		accumulated_pain -= 1.0f;
		if ( accumulated_pain < 0.0f )
			accumulated_pain = 0.0f;
	}
}

/*
=============
WorldEffects
=============
*/
void Player::WorldEffects( void )
{
	if ( deadflag == DEAD_DEAD )
	{
		// if we are dead, no world effects
		return;
	}
	
	if ( movetype == MOVETYPE_NOCLIP )
	{
		// don't need air
		air_finished = level.time + 20.0f;
		return;
	}
	
	//
	// check for on fire
	//
	if ( on_fire )
	{
		if ( next_painsound_time < level.time )
		{
			next_painsound_time = level.time + 4.0f;
			Sound( "snd_onfire", CHAN_LOCAL );
		}
	}
	
	//
	// check for lava
	//
	if ( watertype & CONTENTS_LAVA )
	{
		if ( next_drown_time < level.time )
		{
			next_drown_time = level.time + 0.2f;
			Damage( world, world, 10.0f * waterlevel, origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR, MOD_LAVA );
		}
		if ( next_painsound_time < level.time )
		{
			next_painsound_time = level.time + 3.0f;
			Sound( "snd_burned", CHAN_LOCAL );
		}
	}
	
	//
	// check for slime
	//
	if ( watertype & CONTENTS_SLIME )
	{
		if ( next_drown_time < level.time )
		{
			next_drown_time = level.time + 0.4f;
			Damage( world, world, 7.0f * waterlevel, origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR, MOD_SLIME );
		}
		if ( next_painsound_time < level.time )
		{
			next_painsound_time = level.time + 5.0f;
			Sound( "snd_burned", CHAN_LOCAL );
		}
	}
	
	//
	// check for drowning
	//
	if ( waterlevel == 3 )
	{
		// if out of air, start drowning
		if ( ( air_finished < level.time ) && !( flags & FL_GODMODE ) )
		{
			// drown!
			if ( ( next_drown_time < level.time ) && ( health > 0 ) )
			{
				next_drown_time = level.time + 1.0f;
				
				// take more damage the longer underwater
				drown_damage += 2.0f;
				if ( drown_damage  > 15.0f )
				{
					drown_damage = 15.0f;
				}
				
				// play a gurp sound instead of a normal pain sound
				if ( health <= drown_damage )
				{
					Sound( "snd_drown", CHAN_LOCAL );
					BroadcastSound();
				}
				else if ( G_RandomInt( 2 ) )
				{
					Sound( "snd_choke", CHAN_LOCAL );
					BroadcastSound();
				}
				else
				{
					Sound( "snd_choke", CHAN_LOCAL );
					BroadcastSound();
				}
				
				Damage( world, world, drown_damage, origin, vec_zero, vec_zero, 0, DAMAGE_NO_ARMOR, MOD_DROWN );
			}
		}
	}
	else
	{
		air_finished = level.time + 20.0f;
		drown_damage = 2.0f;
	}
	
	GravityNodes();
	
	old_waterlevel = waterlevel;
}

/*
=================
EndFrame

Called for each player at the end of the server frame
and right after spawning
=================
*/
void Player::EndFrame( Event * )
{
	AutoAim();
	
	if ( meleeAttackFlags & MELEE_ATTACK_LEFT )
		AdvancedMeleeAttack(WEAPON_LEFT);
	
	if ( meleeAttackFlags & MELEE_ATTACK_RIGHT )
		AdvancedMeleeAttack(WEAPON_RIGHT);
	
	if ( finishableList.NumObjects() > 0 )
		HandleFinishableList();
	else
	{
		//G_EnableWidgetOfPlayer( edict, "ActionIcon_Kick", false ); // Temporary
		_doingFinishingMove = false;
		_finishActor = NULL;
		_finishState = "";
	}
	
	FinishMove();
	CheckReloadWeapons();
	UpdateStats();
	UpdateMusic();
	UpdateReverb();
	UpdateMisc();
	SetupView();
	UpdateObjectiveStatus();
	
	if ( _powerup )
		_powerup->update( level.frametime );
	
	if ( _rune )
		_rune->update( level.frametime );
	
	if ( _holdableItem )
		_holdableItem->update( level.frametime );

	if ( needToSendAllHudsToClient() )
	{
		sendAllHudsToClient();
	}

	if( _needToSendBranchDialog == true && _started )
	{
		_needToSendBranchDialog = false;
		if(_branchDialogActor)
			_branchDialogActor->setBranchDialog();
	}

	_cameraCutThisFrame = false;
}

void Player::StartFakePlayer( void )
{
	Actor * fake;
	
	//
	// if we don't have a fakePlayer active, no need to check
	//
	if ( !fakePlayer_active )
	{
		return;
	}
	
	fakePlayer_active = false;
	
	fakePlayer = new Actor;
	
	if ( !fakePlayer )
		return;
	
	fake = fakePlayer;
	
	CloneEntity( fake, this );
	
	fake->SetTargetName( "fakeplayer" );
	fake->ProcessEvent( EV_Actor_AIOff );
	
	// make sure it thinks so that it can fall when necessary
	fake->turnThinkOn();
	
	// Make the fake player a stepsize shorter to prevent some collision issues
	
	fake->maxs[2] -= STEPSIZE;
	fake->setSize( mins, maxs );
	
	fake->takedamage = DAMAGE_NO;
	
	// hide the player
	this->hideModel();
	this->ProcessEvent( EV_Sentient_TurnOffShadow );
	//
	// immobolize the player
	//
	this->flags |= FL_IMMOBILE;
	// make the player not solid
	setSolidType( SOLID_NOT );
	
	// let the scripts now we are ready
	PostEvent( EV_Player_Done, 0.0f );
}

void Player::FakePlayer( qboolean holster )
{
	//
	// make sure we don't have one already
	//
	if ( fakePlayer )
	{
		return;
	}
	
	fakePlayer_active = true;
	
	// if we are in the holster state, wait until next frame
	// if we aren't process immediately
	if ( !holster )
	{
		StartFakePlayer();
	}
	else
	{
		if ( WeaponsOut() )
		{
			SafeHolster( true );
		}
	}
}

void Player::RemoveFakePlayer( void )
{
	Actor * fake;
	
	//
	// make sure we have one
	//
	if ( !fakePlayer )
	{
		return;
	}
	fake = fakePlayer;
	
	//
	// warp the real player to the fakeplayer location
	//
	this->setOrigin( fake->origin );
	this->setAngles( fake->angles );
	this->SetViewAngles( fake->angles );
	// show the player
	this->showModel();
	this->ProcessEvent( EV_Sentient_TurnOnShadow );
	// allow the player to move
	this->flags &= ~FL_IMMOBILE;
	// make the player solid
	setSolidType( SOLID_BBOX );
	// remove the fake
	fake->PostEvent ( EV_Remove, 0.f );
	// null out the fake player
	fakePlayer = NULL;
	SafeHolster( false );
}

void Player::DumpState( Event * )
{
	gi.DPrintf( "Legs: %s Torso: %s\n", currentState_Legs ? currentState_Legs->getName() : "NULL", currentState_Torso->getName() );
}

void Player::ForceTorsoState( Event *ev )
{
	State *ts = statemap_Torso->FindState( ev->GetString( 1 ) );
	EvaluateState( ts );
}

void Player::PlayerDone( Event * )
{
	// This is used to let scripts know that the player is done doing something
	
	// let any threads waiting on us know they can go ahead
	Director.PlayerSpawned();
}

void Player::WaitForState( Event *ev )
{
	waitForState = ev->GetString( 1 );
}

void Player::Loaded( void )
{
}

void Player::PlayerShowModel( Event * )
{
	Entity::showModel();
}

void Player::showModel( void )
{
	Entity::showModel();
}

void Player::SetStateFile( Event *ev )
{
	str stateFileName(ev->GetString(1));
	gi.cvar_set( "g_statefile", stateFileName );
	LoadStateTable();
}

//----------------------------------------------------------------
// Name:			ShouldSendToClient
// Class:			Player
//
// Description:		Decides whether or not we should send this entity to the client
//
// Parameters:		Entity *entityToSend						- entity that we deciding about
//
// Returns:			qboolean										- whether or not we should send this entity
//----------------------------------------------------------------

qboolean Player::ShouldSendToClient( Entity *entityToSend )
{
	// For now, early out if we don't have care about any view modes

	if ( !entityToSend->_affectingViewModes )
		return true;


	// Check to see if we should send this entity based on the player's current view mode
	
	if ( entityToSend->_affectingViewModes & _viewMode )
		return gi.GetViewModeSendInMode( entityToSend->_affectingViewModes & _viewMode );
	else
		return gi.GetViewModeSendNotInMode( entityToSend->_affectingViewModes & (~_viewMode) );
}

void Player::UpdateEntityStateForClient( entityState_t *state )
{
	// Single-player only: skip MP low-bandwidth angle culling.
	(void)state;
}

void Player::UpdatePlayerStateForClient( playerState_t *state )
{
	if ( !state )
		return;

	// Single-player only: skip MP spectator viewangle override.
	(void)state;
	return;
}

//----------------------------------------------------------------
// Name:			ExtraEntitiesToSendToClient
// Class:			Player
//
// Description:		Adds extra entities to send over to the client
//
// Parameters:		int *numExtraEntities					- the number of extra entities we added
//					int *extraEntities						- the list of entity numbers that we added
//
// Returns:			None
//----------------------------------------------------------------

void Player::ExtraEntitiesToSendToClient( int *numExtraEntities, int *extraEntities )
{
	*numExtraEntities = 0;
	
	// Add in our current dialog person (if any)
	if ( _dialogEntnum != ENTITYNUM_NONE )
	{
		extraEntities[ *numExtraEntities ] = _dialogEntnum;
		(*numExtraEntities)++;
		
		// Make sure we haven't added too many entities to the list
		
		if ( *numExtraEntities == MAX_EXTRA_ENTITIES_FROM_GAME )
			return;
	}
}

//
// Multiplayer stuff
//

void Player::Score( Event * )
{
}

void Player::joinTeam( Event * )
{
}

void Player::multiplayerCommand( Event * )
{
}

void Player::Disconnect( void )
{
}

void Player::CallVote( Event * )
{
}

void Player::Vote( Event * )
{
}

void Player::notifyPlayerOfMultiplayerEvent( const char *, const char *, Player * )
{
	// Put stuff here :)
}

void Player::setValidPlayerModel( Event * )
{
	_validPlayerModel = true;
}

bool Player::canRegenerate( void )
{
	if ( _powerup && !_powerup->canOwnerRegenerate() )
		return false;

	if ( _rune && !_rune->canOwnerRegenerate() )
		return false;

	return true;
}

void Player::modelChanged( void )
{
	if ( _powerup )
	{
		removePowerupEffect( _powerup );
		addPowerupEffect( _powerup );
	}

	if ( _rune )
	{
		removePowerupEffect( _rune );
		addPowerupEffect( _rune );
	}
}

void Player::setBackupModel( Event *ev )
{
	setBackupModel( ev->GetString( 1 ) );
}

void Player::setBackupModel( const str &modelName )
{
	gi.setviewmodel( edict, modelName );
}
