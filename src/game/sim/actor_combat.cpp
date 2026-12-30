/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
All rights reserved. Derived from the Star Trek: Elite Force II 1.10 SDK.
Modifications Copyright (C) 2026 Hazard Engine contributors.
===========================================================================
*/

// GAME-10: Decomposed from actor.cpp/actor_dialog.cpp (Actor combat, ranged/melee attacks, pain and weapon handling)

#include "_pch_cpp.h"
#include "actor.h"
#include "behavior.h"
#include "behaviors_specific.h"
#include "scriptmaster.h"
#include "doors.h"
#include "gibs.h"
#include "misc.h"
#include "specialfx.h"
#include "object.h"
#include "scriptslave.h"
#include "explosion.h"
#include "misc.h"
#include "player_start.h"
#include "characterstate.h"
#include "weaputils.h"
#include "player.h"
#include "armor.h"
#include "groupcoordinator.h"
#include "gameplaymanager.h"
#include "teammateroster.h"
#include "talk.h"
#include "equipment.h"
#include "ai_unified.h"
#include "borg_adapt.h"
#include "cloak_system.h"
#include "combat_hit_pipeline.h"
#include "eps_grid.h"
#include "holodeck_sim.h"
#include "phaser_modes.h"
#include "progression_system.h"
#include "squad_command.h"
#include "zerog_system.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
bool WeaponOrAttackerInPhaserMode( const Entity* weaponEnt, Entity* attackerEnt, hz_sim::PhaserMode targetMode )
{
	if ( weaponEnt && weaponEnt->isSubclassOf( Weapon ) )
	{
		return static_cast<const Weapon*>( weaponEnt )->GetPhaserMode() == targetMode;
	}
	if ( attackerEnt && attackerEnt->isSubclassOf( Sentient ) )
	{
		Sentient* s = static_cast<Sentient*>( attackerEnt );
		const weaponhand_t hands[3] = { WEAPON_RIGHT, WEAPON_LEFT, WEAPON_DUAL };
		for ( weaponhand_t h : hands )
		{
			if ( Weapon* w = s->GetActiveWeapon( h ) )
			{
				if ( w->GetPhaserMode() == targetMode )
				{
					return true;
				}
			}
		}
	}
	return false;
}

bool IsPhaserStunDamage( int mod, const Entity* weaponEnt, Entity* attackerEnt )
{
	if ( mod == MOD_STASIS || hz_sim::IsStunDamageActive() )
	{
		return true;
	}
	if ( mod == MOD_PHASER )
	{
		if ( WeaponOrAttackerInPhaserMode( weaponEnt, attackerEnt, hz_sim::PhaserMode::Stun ) )
		{
			return true;
		}
		if ( weaponEnt && weaponEnt->isSubclassOf( Weapon ) )
		{
			const Weapon* w = static_cast<const Weapon*>( weaponEnt );
			if ( !Q_stricmp( w->getName().c_str(), "Phaser-stx" ) )
			{
				return true;
			}
		}
	}
	return false;
}

bool IsPhaserWideBeamDamage( int mod, const Entity* weaponEnt, Entity* attackerEnt )
{
	return ( mod == MOD_PHASER ) &&
		   WeaponOrAttackerInPhaserMode( weaponEnt, attackerEnt, hz_sim::PhaserMode::WideBeam );
}

Entity* FindNearestLivingActorForBerserk( const Actor* self )
{
	if ( !self )
	{
		return nullptr;
	}
	Entity* best = nullptr;
	float bestDistSq = 1536.0f * 1536.0f;
	for ( int e = 0; e < globals.num_entities; ++e )
	{
		const gentity_t* ge = &g_entities[e];
		if ( !ge->inuse || !ge->entity || ge->entity == self )
		{
			continue;
		}
		Entity* cand = ge->entity;
		if ( !cand->isSubclassOf( Actor ) && !cand->isSubclassOf( Player ) )
		{
			continue;
		}
		if ( cand->deadflag || cand->health <= 0.0f )
		{
			continue;
		}
		const Vector d = cand->centroid - self->centroid;
		const float d2 = d * d;
		if ( d2 < bestDistSq )
		{
			bestDistSq = d2;
			best = cand;
		}
	}
	return best;
}

bool IsFriendlyToPlayer( const Entity* ent )
{
	if ( !ent )
	{
		return false;
	}
	if ( ent->isSubclassOf( Player ) )
	{
		return true;
	}
	if ( ent->isSubclassOf( Actor ) )
	{
		const actortype_t t = static_cast<const Actor*>( ent )->actortype;
		return ( t == IS_TEAMMATE || t == IS_FRIEND );
	}
	return false;
}

Entity* FindNearestHostileEnemyForHackedTurret( const Actor* self )
{
	if ( !self )
	{
		return nullptr;
	}
	const auto& ai = hz_sim::UnifiedAiSystem::Get();
	Entity* best = nullptr;
	float bestDistSq = 1536.0f * 1536.0f;
	for ( int e = 1; e < globals.num_entities; ++e )
	{
		const gentity_t* ge = &g_entities[e];
		if ( !ge->inuse || !ge->entity || ge->entity == self || !ge->entity->isSubclassOf( Actor ) )
		{
			continue;
		}
		Actor* cand = static_cast<Actor*>( ge->entity );
		if ( cand->deadflag || cand->health <= 0.0f || cand->actortype != IS_ENEMY ||
			 ai.IsTurretHackedFriendly( e, level.time ) )
		{
			continue;
		}
		const Vector d = cand->centroid - self->centroid;
		const float d2 = d * d;
		if ( d2 < bestDistSq )
		{
			bestDistSq = d2;
			best = cand;
		}
	}
	return best;
}

bool ShouldThrottleSuppressedFire( int entNum, float nowSec )
{
	const float rateMult = hz_sim::CombatHitPipeline::Get().GetSuppressionFireRateMult( entNum, nowSec );
	if ( rateMult >= 0.999f || entNum < 0 || entNum >= MAX_GENTITIES )
	{
		return false;
	}
	static float lastShotSec[MAX_GENTITIES];
	static bool initialized = false;
	if ( !initialized )
	{
		std::fill_n( lastShotSec, MAX_GENTITIES, -1e9f );
		initialized = true;
	}
	if ( nowSec < lastShotSec[entNum] )
	{
		lastShotSec[entNum] = -1e9f;
	}
	const float minInterval = 0.25f / std::max( 0.1f, rateMult );
	if ( ( nowSec - lastShotSec[entNum] ) < minInterval )
	{
		return true;
	}
	lastShotSec[entNum] = nowSec;
	return false;
}

bool TryGetHoloDecoyAimPos( const Actor* self, Vector& outPos )
{
	if ( !self || self->actortype != IS_ENEMY || self->IsScriptedPriorityLocked() ||
		 self->mode == ACTOR_MODE_SCRIPT )
	{
		return false;
	}
	const auto& ai = hz_sim::UnifiedAiSystem::Get();
	if ( !ai.IsHoloDecoyActive() || ai.IsTurretHackedFriendly( self->entnum, level.time ) ||
		 ai.IsTurretBlindBerserk( self->entnum ) )
	{
		return false;
	}
	const hz_sim::ActiveHoloDecoy& dec = ai.GetActiveHoloDecoy();
	const float dx = dec.pos[0] - self->origin.x;
	const float dy = dec.pos[1] - self->origin.y;
	const float dz = dec.pos[2] - self->origin.z;
	const float r = std::max( 1.0f, dec.aggroRadius );
	if ( ( dx * dx + dy * dy + dz * dz ) > r * r )
	{
		return false;
	}
	outPos = Vector( dec.pos[0], dec.pos[1], dec.pos[2] + 36.0f );
	return true;
}
} // namespace

//
// Name:        AttackEntity()
// Parameters:  Event *ev
// Description: Makes the actor attack the specified entity
//
void Actor::AttackEntity( Event *ev	)
	{
	Entity *target = ev->GetEntity( 1 );

	bool forceEnemy = true;

	if ( !GetActorFlag( ACTOR_FLAG_STARTED ) )
		{
		PostEvent( *ev, FRAMETIME );
		return;
		}

	if ( ev->NumArgs() > 1 )
		forceEnemy = ev->GetBoolean( 2 );

	if ( forceEnemy )
		forcedEnemy = target;

	if ( forceEnemy )
		{
		enemyManager->SetCurrentEnemy( target );
		enemyManager->LockOnCurrentEnemy( true );
		return;
		}

	sensoryPerception->Stimuli( STIMULI_SIGHT, target );
				
	if ( enemyManager->IsInHateList( target ) )
		{
		enemyManager->SetCurrentEnemy( target );
		}
	}

//
// Name:        AttackPlayer()
// Parameters:  Event *ev
// Description: Makes the Actor attack the Player
//
void Actor::AttackPlayer( Event *ev	)
	{
	if ( !GetActorFlag( ACTOR_FLAG_STARTED ) )
		{
		PostEvent( *ev, FRAMETIME );
		return;
		}

   int i;
   gentity_t *ent;

   for( i = 0; i < maxclients->integer; i++ )
		{
      ent = &g_entities[ i ];
		if ( !ent->inuse || !ent->client || !ent->entity )
			{
			continue;
			}
		
      strategos->Attack( ent->entity );
		}
	}

//===================================================================================
// Event Handlers -- Data Manipulation
//   -- These Events are meant to set data the actor uses, such as TargetType or 
//      EyeHeight.  These events are called from script, statemachines, and sometimes
//      from code.  Right now there are too many events in this section.  Much like
//      the Actions section above, the events here should be general and not part
//      of an overriding concept.  As I continue to refine, I will be working toward
//      that.
//===================================================================================

//
// Name:        SetMinimumMeleeHeight()
// Parameters:  Event *ev
// Description: Sets minimum_melee_height
//
void Actor::SetMinimumMeleeHeight ( Event *ev )
   {
	minimum_melee_height = ev->GetFloat( 1 );
	}

//
// Name:        SetDamageAngles()
// Parameters:  Event *ev
// Description: Sets damage_angles
//
void Actor::SetDamageAngles ( Event *ev )
   {
	damage_angles = ev->GetFloat( 1 );
	}

//***********************************************************************************************
//
// Sound reaction functions
//
//***********************************************************************************************

void Actor::NoPainSounds( Event *	)
	{
	SetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS, true );
	}

void Actor::HeardSound( Event *ev )
	{
	Vector location;
	int	 soundType = SOUNDTYPE_GENERAL;

	location = ev->GetVector( 2 );
	
	if (ev->NumArgs() > 2) 
		{
			soundType = ev->GetInteger( 3 );
		}
	
	Entity *soundEnt;
	Entity *theEntity;
	soundEnt = ev->GetEntity( 1 );

	theEntity = soundEnt;
	if ( soundEnt && soundEnt->isSubclassOf( Weapon ) )
		{
		Weapon *soundWeapon;
		soundWeapon = ( Weapon*)soundEnt;
		theEntity = soundWeapon->GetOwner();
		}

	
	sensoryPerception->Stimuli( STIMULI_SOUND, location, soundType );
	if( GetActorFlag( ACTOR_FLAG_NOISE_HEARD ) )
		{
		enemyManager->TryToAddToHateList( theEntity );	
		}

   //HeardDialog( soundType );

	}

void Actor::BroadcastAlert( float rad )
	{
	Vector enemypos;
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !( this->flags & FL_NOTARGET ) )
		{
		enemypos = currentEnemy->centroid;
		G_BroadcastAlert( this, centroid, enemypos, rad );
		}
	}

void Actor::BroadcastAlert( float rad,	int soundtype )
	{
	Vector enemypos;
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !( this->flags & FL_NOTARGET ) )
		{
		enemypos = currentEnemy->centroid;
		G_BroadcastSound( this, centroid, rad, soundtype );
		}
	}

void Actor::BroadcastAlert( Event *ev )
	{
	float rad = ev->GetFloat( 1 );
	BroadcastAlert( rad , SOUNDTYPE_ALERT );
	}

//***********************************************************************************************
//
// Pain and death related functions
//
//***********************************************************************************************

void Actor::Pain( Event *ev )
	{
	float damage;
	int mod;
	Vector direction;
	Vector position;
	Vector dir;
	State	*tempState;
	bool	showPain;

	damage		= ev->GetFloat( 1 );
	mod			= ev->GetInteger( 3 );
	position		= ev->GetVector( 4 );
	direction	= ev->GetVector( 5 );

	if ( ev->NumArgs() > 5 )
		{
		showPain = ev->GetBoolean( 6 );
		}
	else
		showPain = false;

	if ( deadflag )
		{
		// Do gib stuff

		if ( statemap )
			{
			tempState = statemap->FindState( "GIB" );

			if ( tempState )
				tempState = tempState->Evaluate( *this, &conditionals );

			if ( tempState )
				{
				tempState->ProcessEntryCommands( this );
				}
			}
		return;
		}

	if ( ( damage > 0.0f ) && ( next_pain_sound_time <= level.time ) && !GetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS ) )
		{
		next_pain_sound_time = level.time + 0.4f + G_Random( 0.2f );
		BroadcastSound();
		}

	
	if ( level.time >= _nextPlayPainSoundTime && !GetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS ))
		{
		_nextPlayPainSoundTime = level.time + _playPainSoundInterval;
		Sound( "snd_generalpain" );
		}

	if ( ( mod == MOD_BULLET ) && behavior && ( currentBehavior == "Pain" ) )
		{
		bullet_hits++;
		}

	// Determine which pain flags to set

	AddStateFlag( STATE_FLAG_SMALL_PAIN );

	if ( damage < pain_threshold )
		{
		if ( G_Random( 1.0f ) < ( damage / pain_threshold ) )
			{
			if ( ( means_of_death == MOD_SWORD ) || ( means_of_death == MOD_AXE ) || ( means_of_death == MOD_FIRESWORD ) ||
				  ( means_of_death == MOD_ELECTRICSWORD ) )
				pain_type = PAIN_BIG;
			else
				pain_type = PAIN_SMALL;
			AddStateFlag( STATE_FLAG_IN_PAIN );
			}
		}
	else
		{
		pain_type = PAIN_BIG;
		AddStateFlag( STATE_FLAG_IN_PAIN );
		}

	//-------------------------------------------------------------------
	// Pain Based on Damage Modification System:
	// -- Because I don't want to screw anyone over, I'm leaving
	// the old BIG_PAIN/SMALL_PAIN stuff in place, and it will
	// work like it always has, so nobody should be screwed by the 
	// changes I'm making
	//
	// However, in the future, we want to get away from this system
	// and use the damage modification system.  Basically, we have 
	// a boolean flag in this function, which is coming from
	// the DMS.  If it's true, then I'm setting the SHOW_PAIN state flag
	// to true.  To show pain, from the state machine, use the SHOW_PAIN
	// conditional
	//--------------------------------------------------------------------
	
	// Check for GPM Pain Override Here
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( gpm->hasObject(getArchetype()) )
		{
		str propName = MOD_NumToName(mod);
		float painChanceForActor = 0.0f;
		
		if ( propName.length() )
			{
			str objName;
			objName = getArchetype();
			objName += ".PainChance";

			if ( gpm->hasObject( objName ) )
				{
				if ( gpm->hasProperty( objName , propName ) )
					painChanceForActor = gpm->getFloatValue( objName, propName );
				}
			}

		if ( G_Random() <= painChanceForActor )
			showPain = true;
		else 
			showPain = false;
		}

	if ( ( level.time >= next_forced_pain_time ) || ( level.time >= next_pain_time && showPain ) )
		{
		next_pain_time = level.time + min_pain_time;
		next_forced_pain_time = level.time + max_pain_time;
		AddStateFlag( STATE_FLAG_SHOW_PAIN );
		}
		

	// Determine pain angles

	if ( Vector( position - centroid ).length() > 1.0f )
		dir = centroid - position;
	else
		dir = direction;

	dir = dir * -1.0f;

	pain_angles = dir.toAngles();

	pain_angles[YAW]   = AngleNormalize180( angles[YAW] - pain_angles[YAW] );
	pain_angles[PITCH] = AngleNormalize180( angles[PITCH] - pain_angles[PITCH] );
	}

void Actor::StunEvent( Event *ev	)
	{
	float time;

	time = ev->GetFloat( 1 );

	SetActorFlag( ACTOR_FLAG_STUNNED, true );

	stunned_end_time = level.time + time;
	}

void Actor::CheckStun( void )
	{
	if ( GetActorFlag( ACTOR_FLAG_STUNNED ) && ( stunned_end_time <= level.time ) )
		{
		SetActorFlag( ACTOR_FLAG_STUNNED, false );
		if ( _stunnedUnconscious )
			{
			_stunnedUnconscious = false;
			takedamage = DAMAGE_AIM;
			stopStasis();
			TurnAIOn();
			}
		}
	}

qboolean Actor::RespondToHitscan( void )
	{
	//First Check our response chance value, we may not need to do anything at all
	if( G_Random() > hitscan_response_chance )
		{
		SetActorFlag( ACTOR_FLAG_INCOMING_HITSCAN , false );
		return false;
		}
	

	//Let the Statemachine tell us what to do
	if ( statemap )
		{

		State	*temp_state;
		temp_state = statemap->FindState( "INCOMING_HITSCAN" );

		if ( temp_state )
			{
			SetActorFlag( ACTOR_FLAG_RESPONDING_TO_HITSCAN, true );
			currentState = temp_state;
			ProcessActorStateMachine();
			}
		else
			{
			SetActorFlag( ACTOR_FLAG_INCOMING_HITSCAN , false );
			return false;
			}
		}

	//Lastly clear our flag
	SetActorFlag( ACTOR_FLAG_INCOMING_HITSCAN , false );
	SetActorFlag( ACTOR_FLAG_RESPONDING_TO_HITSCAN, false );

	return true;	
	}

void Actor::HandleGameSpecificEvent( Event *ev )
	{
	if ( gameComponent )
		gameComponent->HandleEvent( ev );
	}

void Actor::SetHitscanResponse( Event *ev )
	{
	hitscan_response_chance = ev->GetFloat ( 1 );

	if (hitscan_response_chance > 1.0f )
		hitscan_response_chance = 1.0f;

	if (hitscan_response_chance < 0.0f )
		hitscan_response_chance = 0.0f;
	}

void Actor::SetPainThresholdEvent( Event *ev )
   {
	pain_threshold = ( ev->GetFloat( 1 ) );
   }

void Actor::Push( Event *ev )
	{
	movementSubsystem->Push(ev->GetVector( 1 ) );
	}

void Actor::Push(const Vector &dir)
   {
   movementSubsystem->Push(dir );
   }

void Actor::ClearArmorAdaptions( Event * )
   {
   AdaptiveArmor::ClearAdaptionList();
   }

//--------------------------------------------------------------
// Name:		canBeDamageBy()
// Class:		Actor
//
// Description:	Checks if we can be damaged by the specified
//              MeansOfDeath
//
// Parameters:	meansOfDeath_t MeansOfDeath
//
// Returns:		
//--------------------------------------------------------------
bool Actor::canBeDamagedBy(meansOfDeath_t MeansOfDeath)
{
	float resistance;
	resistance = GetResistanceModifier( MeansOfDeath );

	if ( resistance >= 100.0 )
		return false;

	if ( currentBaseArmor )
		{
		return currentBaseArmor->CanBeDamagedBy( MeansOfDeath );
		}

	return true;
}

//--------------------------------------------------------------
// Name:		ForceSetClip
// Class:		Actor
//
// Description:	Forces the actor's mask and contents to be 
//				"Set" type.  This will need to change to be
//				a group type mask when more group stuff is 
//				implemented
//
// Parameters:	Event *ev
//	
// Returns:		None
//--------------------------------------------------------------
void Actor::ForceSetClip( Event * )
{
	edict->contents = CONTENTS_SETCLIP ;
	edict->clipmask = MASK_SETCLIP ;
}

//--------------------------------------------------------------
// Name:		SetCombatTraceInterval()
// Class:		Actor
//
// Description:	Sets how often the actor will re-trace when doing 
//				a can_attack type of check
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetCombatTraceInterval( Event *ev )
{
	combatSubsystem->SetTraceInterval( ev->GetFloat( 1 ) );
}

//--------------------------------------------------------------
//
// Name:			UseWeaponDamage
// Class:			Actor
//
// Description:		Causes the MeleeEvent to use the damage from the
//					weapon in the specified hand
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Actor::UseWeaponDamage( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		_useWeaponDamage = WeaponHandNameToNum(ev->GetString( 1 ));
	else
		_useWeaponDamage = WEAPON_RIGHT;

	if ( ev->NumArgs() > 1 )
	{
		if ( !ev->GetBoolean( 2 ) )
			_useWeaponDamage = WEAPON_ERROR;
	}
}

void Actor::SetPlayPainSoundInterval( Event *ev )
{
	_playPainSoundInterval	= ev->GetFloat( 1 );
}

void Actor::SetMinPainTime( Event *ev )
{
	SetMinPainTime( ev->GetFloat( 1 ) );
}

void Actor::SetMinPainTime( float time )
{
	min_pain_time = time;
}

void Actor::SetEnemyTargeted( Event *ev )
{
	SetEnemyTargeted(ev->GetBoolean(1) );
}

void Actor::SetEnemyTargeted( bool targeted )
{
	Entity* enemy;
	enemy = enemyManager->GetCurrentEnemy();

	if ( !enemy ) return;

	if ( enemy->isSubclassOf(Player) )
		{
		Player* player;
		player = (Player*)enemy;
		player->setTargeted(targeted);
		}
}

void Actor::SetActivationDelay( Event *ev )
{
	SetActivationDelay(ev->GetFloat(1) );
}

void Actor::SetActivationDelay( float delay )
{
	activationDelay = delay;
}

void Actor::SetActivationStart( Event * )
{
	SetActivationStart();
}

void Actor::SetActivationStart()
{
	activationStart = level.time;
}

void Actor::SetCheckConeOfFireDistance( Event* ev )
{
	SetCheckConeOfFireDistance( ev->GetFloat( 1 ) );
}

void Actor::SetCheckConeOfFireDistance( float distance )
{
	assert( strategos );
	assert( distance > 0 );
	this->strategos->SetCheckInConeDistMax( distance );
}

void Actor::SetActorToActorDamageModifier( Event *ev )
	{
	float modifier = ev->GetFloat( 1 );

	if ( modifier > 2.0f ) modifier = 2.0f; //Don't get out of hand
	if ( modifier < 0.0f ) modifier = 0.0f; //That's as low as you can go... we don't want them healing each other

	actor_to_actor_damage_modifier = modifier;

	}

void Actor::ReturnProjectile(	Event * )
	{
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if (!incoming_proj) return;
	
	Vector dir = currentEnemy->origin - origin;
	Vector vel = incoming_proj->velocity;

	Vector Angles = dir.toAngles();
	vel*=-1.0f;
	
	incoming_proj->setAngles(Angles);
	incoming_proj->velocity = vel;
	

	}

//***********************************************************************************************
//
// General functions
//
//***********************************************************************************************

void Actor::IgnorePainFromActors( Event * )
	{
	SetActorFlag( ACTOR_FLAG_IGNORE_PAIN_FROM_ACTORS, true );
	}

void Actor::ArmorDamage( Event *ev )
	{	
	
	AddStateFlag( STATE_FLAG_ATTACKED );

	//if (!TakeDamage())  
	//	return;
	
	Entity *enemy;
	enemy = ev->GetEntity( 3 );
	
	if ( enemy->isSubclassOf( Player) )
		{
		//Teammates don't count MOD explosion, because it might
		//be splash damage
		if ( actortype == IS_TEAMMATE )
			{
			int MOD = ev->GetInteger(9);
			if ( MOD != MOD_EXPLOSION )
				AddStateFlag( STATE_FLAG_ATTACKED_BY_PLAYER );
			}
		else
			{
			AddStateFlag( STATE_FLAG_ATTACKED_BY_PLAYER );
			}
		}

	if ( !enemy )
		return;

	::Damage damage(ev);

	// Only react to an attack if we respond to pain
	if ( sensoryPerception && sensoryPerception->ShouldRespondToStimuli( STIMULI_PAIN ) )
	{
		enemyManager->TryToAddToHateList( enemy );
	}

	enemyManager->AdjustDamageCaused( enemy , damage.damage );
	strategos->NotifyDamageChanged( enemy , damage.damage );

	if( GetActorFlag( ACTOR_FLAG_RESPONDING_TO_HITSCAN ) )
		return;

	//Okay, if we're about take damage from a hitscan weapon, we need to give the actor a chance to
	//respond to it.  If we get a 'true' back, then that means the function handled it and we can bail,
	//if not, then we need to deal with the damage
	if ( GetActorFlag(ACTOR_FLAG_INCOMING_HITSCAN) )
		{
		if ( RespondToHitscan() )
			return;
		}

	//Here for Legacy
	if ( ondamage_thread.length() )
		{
		RunDamageThread();
		}

	//New Way
	RunCustomThread( "damaged" );

	//Handle the GameSpecificStuff
	if ( gameComponent )
		gameComponent->HandleArmorDamage( ev ); // What's this?

   if ( GetNotifyFlag(NOTIFY_FLAG_DAMAGED) )
      _notifyGroupOfDamage();
  
	//Now Check if the damage is coming from another Actor, if so, we may need to modifiy it.
	//This is because the some enemies are so haus, they could knock the living crap out of each other
	//if we don't modifiy the damage
	/*Entity* ent = ev->GetEntity(3);
	
	if (ent->isSubclassOf(Actor) )
		{
		float modDamage = (ev->GetFloat(1)) * actor_to_actor_damage_modifier;
		
		Event *event = 0;  //Shut up compiler... sheesh...
		event = new Event( EV_Damage );
      event->AddFloat(modDamage);
		event->AddEntity(ev->GetEntity(2));
		event->AddEntity(ev->GetEntity(3));
		event->AddVector(ev->GetVector(4));
		event->AddVector(ev->GetVector(5));
		event->AddVector(ev->GetVector(6));
		event->AddInteger(ev->GetInteger(7));
		event->AddInteger(ev->GetInteger(8));
		event->AddInteger(ev->GetInteger(9));

		Sentient::ArmorDamage(event);
		delete event;
		return;
		}*/
	

	if ( damage.attacker && damage.attacker->isSubclassOf( Player ) )
	{
		damage.damage *= hz_sim::ProgressionSystem::Get().GetDamageOutputMultiplier();
	}
	else if ( damage.attacker && damage.attacker->isSubclassOf( Actor ) &&
			  static_cast<const Actor*>( damage.attacker )->actortype == IS_TEAMMATE )
	{
		auto& sq = hz_sim::SquadCommandManager::Get();
		const int slot = sq.FindSlotByEntNum( damage.attacker->entnum );
		if ( slot >= 0 )
		{
			damage.damage *= sq.GetSquadDamageMultiplier( slot );
		}
	}

	auto& cloak = hz_sim::CloakSystemManager::Get();
	hz_sim::DamageImpulse impulse;
	impulse.attackerEntNum = damage.attacker ? damage.attacker->entnum : -1;
	impulse.targetEntNum = entnum;
	impulse.origin[0] = damage.position.x;
	impulse.origin[1] = damage.position.y;
	impulse.origin[2] = damage.position.z;
	impulse.dir[0] = damage.direction.x;
	impulse.dir[1] = damage.direction.y;
	impulse.dir[2] = damage.direction.z;
	impulse.baseDamage = damage.damage;
	impulse.knockback = static_cast<float>( damage.knockback );
	impulse.meansOfDeath = damage.meansofdeath;
	impulse.channel = hz_sim::CombatHitPipeline::ClassifyDamageChannel(
		damage.meansofdeath,
		IsPhaserStunDamage( damage.meansofdeath, damage.weapon, damage.attacker ),
		IsPhaserWideBeamDamage( damage.meansofdeath, damage.weapon, damage.attacker ),
		false );
	impulse.material = hz_sim::SurfaceMaterialKind::Flesh;
	impulse.targetIsBorg = IsBorgActor();
	impulse.targetIsCloaked = ( cloak.GetState( entnum ) != hz_sim::CloakState::Revealed || cloak.IsCloakCapable( entnum ) );
	impulse.targetHasMagBoots = ( IsBorgActor() || actortype == IS_TEAMMATE );
	impulse.inZeroG = hz_sim::ZeroGSystem::Get().IsPointInZeroG( impulse.origin );
	impulse.holodeckNonLethal = hz_sim::HolodeckSimManager::Get().IsEnemyHolographicNonLethal();
	if ( damage.weapon && damage.weapon->isSubclassOf( Weapon ) )
	{
		const Weapon* hitWeap = static_cast<const Weapon*>( static_cast<const Entity*>( damage.weapon ) );
		impulse.weaponClass = hitWeap->getName().c_str();
		impulse.freqBand = hitWeap->GetFreqBand();
	}

	// COMB-01: evaluate enemy weak-point module (Borg shield node, Romulan cloak belt, Turret optics).
	const float heightSpan = std::max( 1.0f, absmax.z - absmin.z );
	impulse.hitRelHeight01 = std::clamp( ( damage.position.z - absmin.z ) / heightSpan, 0.0f, 1.0f );
	Vector actorFwd;
	angles.AngleVectors( &actorFwd );
	const Vector hitOffset = damage.position - centroid;
	const float hitOffLenSq = hitOffset.x * hitOffset.x + hitOffset.y * hitOffset.y;
	if ( hitOffLenSq > 1.0f )
	{
		impulse.frontHit = ( hitOffset.x * actorFwd.x + hitOffset.y * actorFwd.y ) >= 0.0f;
	}
	else
	{
		impulse.frontHit = ( damage.direction.x * actorFwd.x + damage.direction.y * actorFwd.y ) <= 0.15f;
	}
	std::string weakTag;
	if ( IsBorgActor() )
	{
		weakTag = "borg";
	}
	else
	{
		weakTag = model.c_str();
		weakTag.push_back( ' ' );
		weakTag += getArchetype().c_str();
		weakTag.push_back( ' ' );
		weakTag += targetname.c_str();
	}
	impulse.targetClassOrModel = weakTag.c_str();

	const hz_sim::HitResolutionResult hitRes = hz_sim::CombatHitPipeline::Get().Resolve( impulse, level.inttime );
	if ( hitRes.blockedByBorgAdaptation )
	{
		return;
	}
	if ( hitRes.weakModule == hz_sim::EnemyWeakModule::TurretOpticalSensor )
	{
		if ( Entity* berserkTarget = FindNearestLivingActorForBerserk( this ) )
		{
			enemyManager->SetCurrentEnemy( berserkTarget );
		}
	}
	if ( impulse.baseDamage > 0.0f && hitRes.finalDamage >= 0.0f &&
		 std::fabs( hitRes.finalDamage - impulse.baseDamage ) > 1e-3f )
	{
		damage.damage = hitRes.finalDamage;
	}
	if ( impulse.inZeroG && !impulse.targetHasMagBoots && damage.knockback > 0 )
	{
		const float kbMag = std::sqrt(
			hitRes.knockbackVec[0] * hitRes.knockbackVec[0] +
			hitRes.knockbackVec[1] * hitRes.knockbackVec[1] +
			hitRes.knockbackVec[2] * hitRes.knockbackVec[2] );
		if ( kbMag > static_cast<float>( damage.knockback ) )
		{
			damage.knockback = static_cast<int>( kbMag + 0.5f );
		}
	}
	if ( hitRes.triggeredDecloak )
	{
		cloak.SyncEntityFlags( entnum, edict->s.eFlags, edict->s.renderfx, edict->s.alpha );
	}
	if ( hitRes.triggeredStun && !deadflag &&
		 actortype != IS_TEAMMATE && actortype != IS_FRIEND && actortype != IS_CIVILIAN &&
		 !IsScriptedPriorityLocked() )
	{
		if ( damage.damage >= health || ( impulse.channel == hz_sim::DamageChannel::Stun && damage.damage >= 10.0f ) )
		{
			const float stunSec = 12.0f * hz_sim::ProgressionSystem::Get().GetStasisDurationMultiplier();
			EnterUnconsciousStun( stunSec );
			return;
		}
	}

	Sentient::ArmorDamage(damage);
	sensoryPerception->Stimuli( STIMULI_PAIN , enemy );
	}

void Actor::GiveActorWeapon( Event *ev	)
	{
	const char	*type;
	float       amount;
	float		skillLevel;
	
	amount = 1.0;
	skillLevel = 1.0f;
	type     = ev->GetString( 1 );
	
	if ( ev->NumArgs() > 1 )
		skillLevel = ev->GetFloat( 2 );

	giveItem( type, (int)amount, false, skillLevel );
	}

void Actor::RemoveActorWeapon( Event *ev )
	{
	takeItem( ev->GetString( 1 ) );
	}

void Actor::PutawayWeapon( Event *ev )
{
	weaponhand_t hand = WEAPON_RIGHT;
	if ( ev->NumArgs() > 0 )
		hand = WeaponHandNameToNum(ev->GetString( 1 ));

	Sentient::DeactivateWeapon(hand);
}

void Actor::UseActorWeapon( Event *ev )
	{
	str weaponName;
	str handToUse;
	weaponhand_t hand;
	
	weaponName = ev->GetString( 1 );
	hand = WEAPON_DUAL;
		
	if ( ev->NumArgs() > 1 )
		{
		handToUse = ev->GetString( 2 );

		if ( !stricmp( handToUse.c_str() , "right" ) )		
			hand = WEAPON_RIGHT;

		if ( !stricmp( handToUse.c_str() , "left" ) )
			hand = WEAPON_LEFT;

		if ( !stricmp( handToUse.c_str() , "dual" ) )
			hand = WEAPON_DUAL;
		}
		
	combatSubsystem->UseActorWeapon( weaponName , hand );
	}

//***********************************************************************************************
//
// Combat functions
//
//***********************************************************************************************

void Actor::IncomingProjectile( Event *ev )
	{
	incoming_proj = ev->GetEntity( 1 );
	incoming_time = level.time + .1f; //+ G_Random( .1 );
	}

void Actor::FireProjectile( Event *ev )
	{
	Vector orig;
	Vector dir;
	str tag_name;
	str projectile_name;
	int number_of_tags = 1;
	qboolean arc = false;
	float speed = 0.0f;
	float offset = 0.0f;
	bool leadTarget = false;
	float spread = 0.0f;

	if ( ShouldThrottleSuppressedFire( entnum, level.time ) )
		return;

	// Get our current enemy
	Entity *currentEnemy = nullptr;
	const auto& unifiedAi = hz_sim::UnifiedAiSystem::Get();
	if ( unifiedAi.IsTurretBlindBerserk( entnum ) )
	{
		currentEnemy = FindNearestLivingActorForBerserk( this );
		if ( currentEnemy )
		{
			enemyManager->SetCurrentEnemy( currentEnemy );
		}
	}
	else if ( unifiedAi.IsTurretHackedFriendly( entnum, level.time ) )
	{
		currentEnemy = enemyManager->GetCurrentEnemy();
		if ( !currentEnemy || currentEnemy->deadflag || IsFriendlyToPlayer( currentEnemy ) )
		{
			currentEnemy = FindNearestHostileEnemyForHackedTurret( this );
			if ( currentEnemy )
			{
				enemyManager->SetCurrentEnemy( currentEnemy );
			}
			else
			{
				enemyManager->ClearCurrentEnemy();
				return;
			}
		}
	}
	else
	{
		currentEnemy = enemyManager->GetCurrentEnemy();

		if ( !currentEnemy )
		{
			enemyManager->FindHighestHateEnemy();
			currentEnemy = enemyManager->GetCurrentEnemy();
		}
	}

	Vector decoyTargetPos;
	const bool aimAtDecoy = TryGetHoloDecoyAimPos( this, decoyTargetPos );
	if ( !currentEnemy && !aimAtDecoy )
		return;

	tag_name        = ev->GetString( 1 );
	projectile_name = ev->GetString( 2 );

	if ( ev->NumArgs() > 2 )
		number_of_tags = ev->GetInteger( 3 );

	if ( ev->NumArgs() > 3 )
		arc = ev->GetBoolean( 4 );

	if ( ev->NumArgs() > 4 )
		speed = ev->GetFloat( 5 );

	if ( ev->NumArgs() > 5 )
		offset = ev->GetFloat( 6 );

	if ( ev->NumArgs() > 6 )
		leadTarget = ev->GetBoolean( 7 );

	if ( ev->NumArgs() > 7 )
		spread = ev->GetFloat( 8 );

	// Find the closest tag

	const Vector targetPos = aimAtDecoy ? decoyTargetPos : currentEnemy->centroid;
	if ( !GetClosestTag( tag_name, number_of_tags, targetPos, &orig ) )
		{
		// Could not find the tag so just use the centroid of the actor
		orig[0] = edict->centroid[0];
		orig[1] = edict->centroid[1];
		orig[2] = edict->centroid[2];
		}

		// Add projectile to world
		Vector newTargetPos = targetPos;

	if ( leadTarget && !aimAtDecoy && currentEnemy )
		{
		float projSpeed = speed;
		if ( projSpeed <= 0 )
			projSpeed = 1;

		newTargetPos = combatSubsystem->GetLeadingTargetPos( projSpeed , currentEnemy->centroid , currentEnemy );
		}

	//Apply Spread
	if ( spread > 0 )
		{
		newTargetPos.x = newTargetPos.x + ( G_CRandom(spread) );
		newTargetPos.y = newTargetPos.y + ( G_CRandom(spread) );
		newTargetPos.z = newTargetPos.z + ( G_CRandom(spread) );
		}

		dir = newTargetPos - orig;

	if ( arc )
		{
		Vector xydir;
		float traveltime;
		float vertical_speed;
		Vector proj_velocity;

		xydir = dir;
		xydir.z = 0.0f;

		if ( speed == 0.0f )
			speed = 500.0f;

		traveltime = xydir.length() / speed;

      vertical_speed = ( dir.z  / traveltime ) + ( 0.5f * gravity * sv_currentGravity->value * traveltime );

		xydir.normalize();

		proj_velocity = speed * xydir;
		proj_velocity.z = vertical_speed;

		speed = proj_velocity.length();
		proj_velocity.normalize();	
		dir = proj_velocity;
		}
   
	if ( offset )
		{
		Vector offset_angle = dir.toAngles();
		offset_angle[YAW] += offset;		
		offset_angle.AngleVectors( &dir );		
		}

	dir.normalize();

	ProjectileAttack( orig, dir, this, projectile_name.c_str(), 1.0f, speed );

	SaveAttack( orig, dir );
	}

void Actor::FireRadiusAttack ( Event *ev )
   {
   str tagName        = ev->GetString( 1 );
   str meansOfDeath  = ev->GetString( 2 );
   float damage      = ev->GetFloat( 3 );
   float radius      = ev->GetFloat( 4 );
   float knockback   = ev->GetFloat( 5 );
   qboolean constant = ev->GetBoolean( 6 );

   int MOD = MOD_NameToNum( meansOfDeath );
   RadiusDamage( this , this, damage, this, MOD, radius, knockback, constant );

   }

void Actor::FireBullet( Event *ev )
	{
	str tag_name;
	qboolean use_current_pitch;
	float range = 1000;
	float damage;
	float knockback;
	str means_of_death_string;
	int attack_means_of_death;
	Vector spread;
	Vector pos;
	Vector forward;
	Vector left;
	Vector right;
	Vector up;
	Vector attack_angles;
	Vector dir;
	Vector enemy_angles;

	tag_name						= ev->GetString( 1 );
	use_current_pitch			= ev->GetBoolean( 2 );
	damage						= ev->GetFloat( 3 );
	knockback					= ev->GetFloat( 4 );
	means_of_death_string	= ev->GetString( 5 );
	spread						= ev->GetVector( 6 );

	if ( ev->NumArgs() > 6 )
		range = ev->GetFloat( 7 );

	if ( ShouldThrottleSuppressedFire( entnum, level.time ) )
		return;

	// Get our current enemy
	Entity *currentEnemy = enemyManager->GetCurrentEnemy();
	if ( hz_sim::UnifiedAiSystem::Get().IsTurretHackedFriendly( entnum, level.time ) )
		{
		if ( !currentEnemy || currentEnemy->deadflag || IsFriendlyToPlayer( currentEnemy ) )
			{
			currentEnemy = FindNearestHostileEnemyForHackedTurret( this );
			if ( currentEnemy )
				{
				enemyManager->SetCurrentEnemy( currentEnemy );
				}
			else
				{
				enemyManager->ClearCurrentEnemy();
				return;
				}
			}
		}

	Vector decoyTargetPos;
	const bool aimAtDecoy = TryGetHoloDecoyAimPos( this, decoyTargetPos );
	
	// Get the position where the bullet starts

	GetTag( tag_name, &pos, &forward, &left, &up );

	right = left * -1.0f;

	// Get the real pitch of the bullet attack

	if ( aimAtDecoy )
		{
		dir = decoyTargetPos - pos;
		enemy_angles = dir.toAngles();
		enemy_angles.AngleVectors( &forward, &left, &up );
		right = left * -1.0f;
		}
	else if ( !use_current_pitch && currentEnemy )
		{
		attack_angles = forward.toAngles();

		dir = currentEnemy->centroid - pos;
		// Temporary Change ( 10/3/01 -- SK )
		dir.z += 10;

		enemy_angles = dir.toAngles();

		attack_angles[PITCH] = enemy_angles[PITCH];

		// Temporary Change (10/3/01 -- SK )
		//attack_angles.AngleVectors( &forward, &left, &up );
		enemy_angles.AngleVectors( &forward, &left, &up );

		right = left * -1.0f;
		}

	//Little Sanity Check
	if ( shotsFired > 1000 )
	   shotsFired = 1000;

	attack_means_of_death = MOD_NameToNum( means_of_death_string );

	BulletAttack( pos, forward, right, up, range, damage, knockback, 0, attack_means_of_death, spread, 1, this );

	SaveAttack( pos, forward );
	}

void Actor::SaveAttack( const Vector &orig, const Vector &dir )
	{
	Vector attack_mins;
	Vector attack_maxs;
	Vector end;
	trace_t trace;
	qboolean hit;
	Entity *ent;
	
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		{
		SetActorFlag( ACTOR_FLAG_LAST_ATTACK_HIT, true );
		return;
		}

	// Do trace

	attack_mins = Vector( -1.0f, -1.0f, -1.0f );
   attack_maxs = Vector( 1.0f ,1.0f ,1.0f );

	end = orig + ( dir * 8192.0f );

	trace = G_Trace( orig, attack_mins, attack_maxs, end, this, MASK_SHOT, false, "Actor::SaveAttack" );

	// See what we hit

	last_attack_entity_hit = NULL;

	if ( trace.ent )
		{
		ent = trace.ent->entity;

		if ( ent == currentEnemy )
			{
			hit = true;
			}
		else if ( ent->isSubclassOf( Entity ) && ( ent != world ) )
			{
			last_attack_entity_hit = ent;
			last_attack_entity_hit_pos = ent->origin;
			hit = false;
			}
		else
			{
			hit = false;
			}
		}
	else
		{
		hit = false;
		}

	// Do an extra check because of NOCLIP

	if ( currentEnemy->movetype == MOVETYPE_NOCLIP )
		hit = true;

	// Save last attack info

	last_attack_pos = origin;

	last_attack_enemy_pos = currentEnemy->origin;

	SetActorFlag( ACTOR_FLAG_LAST_ATTACK_HIT, hit );
	}

qboolean Actor::TestAttack( const str &tag_name )
	{
	qboolean hit;
	trace_t trace;
	Vector attack_mins;
	Vector attack_maxs;
	Vector start;

	// Make sure we still have an enemy and he is hitable
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( currentEnemy->movetype == MOVETYPE_NOCLIP )
		return false;

	// Make sure we won't hit any friends

	attack_mins = Vector( -1.0f, -1.0f, -1.0f );
   attack_maxs = Vector( 1.0f, 1.0f, 1.0f );

	if ( tag_name.length() )
		{
		GetTag( tag_name.c_str(), &start );
		}
	else
		{
		start = centroid;
		}

	trace = G_Trace( start, attack_mins, attack_maxs, currentEnemy->centroid, this, MASK_SHOT, false, "Actor::TestAttack" );

	if ( trace.ent && ( trace.ent->entity != currentEnemy ) && trace.ent->entity->isSubclassOf( Sentient ) && !enemyManager->IsValidEnemy( trace.ent->entity ) )
		return false;

	// See if we hit last time

	hit = GetActorFlag( ACTOR_FLAG_LAST_ATTACK_HIT );

	if ( hit )
		return true;

	// Didn't hit last time so see if anything has changed

	// See if actor has moved

	if ( last_attack_pos != origin )
		return true;

	// See if enemy has moved

	if ( last_attack_enemy_pos != currentEnemy->origin )
		return true;

	// See if entity in the way has moved

	if ( last_attack_entity_hit && ( last_attack_entity_hit_pos != last_attack_entity_hit->origin ) )
		return true;

	// See if entity in the way was a door and has opened

	if ( last_attack_entity_hit && last_attack_entity_hit->isSubclassOf( Door ) )
		{
		Door *door;

		door = (Door *)(Entity *)last_attack_entity_hit;

		if ( door->isOpen() )
			return true;
		}

	// See if entity in the way has become non-solid

	if ( last_attack_entity_hit && ( last_attack_entity_hit->edict->solid == SOLID_NOT ) )
		return true;

	// Nothing has changed so this attack should fail too

	return false;
	}

void Actor::MeleeEvent( Event *ev )
   {
	Vector pos;
	Vector end;
	Vector   dir;
	float damage = 20;
	qboolean success;
	str tag_name;
	Vector attack_vector;
	float attack_width  = 0;
	float attack_max_height = 0;
	float attack_min_height = 0;
	float attack_length = 100;
	str means_of_death_string;
	meansOfDeath_t attack_means_of_death;
	float knockback;
	qboolean use_pitch_to_enemy = false;
	float attack_final_height;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();

	// See if we should really attack

	if ( GetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON ) && GetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_DAMAGED ) )
		return;

	if ( !GetActorFlag( ACTOR_FLAG_DAMAGE_ALLOWED ) )
		return;

	// Get all of the parameters

	if ( ev->NumArgs() > 0 )
		damage = ev->GetFloat( 1 );

	if ( _useWeaponDamage != WEAPON_ERROR )
		{
		Weapon *weap = GetActiveWeapon(_useWeaponDamage);
		if ( weap )
			damage = weap->GetBulletDamage();
		}

	if ( ev->NumArgs() > 1 )
		tag_name = ev->GetString( 2 );

	if ( ev->NumArgs() > 2 )
		means_of_death_string = ev->GetString( 3 );

	if ( ev->NumArgs() > 3 )
		{
		attack_vector = ev->GetVector( 4 );

		attack_width      = attack_vector[0];
		attack_length     = attack_vector[1];
		attack_max_height = attack_vector[2];
		}

	if ( ev->NumArgs() > 4 )
		{
		knockback = ev->GetFloat( 5 );
		}
	else
		{
		knockback = damage * 8.0f;
		}

	if ( ev->NumArgs() > 5 )
		{
		use_pitch_to_enemy = ev->GetInteger( 6 );
		}

	if ( ev->NumArgs() > 6 )
		attack_min_height = ev->GetFloat( 7 );
	else
		attack_min_height = -attack_max_height;

	if ( ev->NumArgs() > 7 )
		attack_final_height = ev->GetFloat( 8 );
	else
		attack_final_height = 50.0f;

	if ( tag_name.length() && GetTag( tag_name.c_str(), &pos, &dir ) )
		{
		end = pos + ( dir * attack_length );
		}
	else
		{
		pos = edict->centroid;
		dir = orientation[0];
		dir.normalize();
		end = pos + ( dir * attack_length );

		if ( attack_length )
			end[2] += attack_final_height;
		}

	if ( use_pitch_to_enemy )
		{
		if ( currentEnemy )
			{
			Vector enemy_dir;
			Vector angles;
			Vector enemy_angles;
			float length;

			dir    = end - pos;
			length = dir.length();
			angles = dir.toAngles();

			enemy_dir    = currentEnemy->centroid - pos;
			enemy_angles = enemy_dir.toAngles();

			angles[PITCH] = enemy_angles[PITCH];
			angles.AngleVectors( &dir );
			end = pos + ( dir * length );
			}
		}

	if ( means_of_death_string.length() > 0 )
		attack_means_of_death = (meansOfDeath_t)MOD_NameToNum( means_of_death_string );
	else
		attack_means_of_death = MOD_CRUSH;

	// Do the actual attack
	Weapon *weap = 0;
	if ( _useWeaponDamage != WEAPON_ERROR )
		weap = GetActiveWeapon(_useWeaponDamage);

	if ( currentEnemy && currentEnemy->isSubclassOf( Player ) )
		{
		damage *= hz_sim::ProgressionSystem::Get().GetIncomingDamageMultiplier();
		}

	if ( weap )
		success = MeleeAttack( pos, end, damage, this, attack_means_of_death, attack_width, attack_min_height, attack_max_height, knockback, true, NULL, weap );
	else
		success = MeleeAttack( pos, end, damage, this, attack_means_of_death, attack_width, attack_min_height, attack_max_height, knockback );

	if ( success )
		{
		AddStateFlag( STATE_FLAG_MELEE_HIT );

		RunCustomThread( "meleehit" );

		if ( GetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON ) )
			SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_DAMAGED, true );
		}
	}

void Actor::ChargeWater( Event *ev )
	{
	int cont;
	float damage;
	float radius;
	Entity *ent;
	int brushnum;
	int entity_brushnum;
	float real_damage;
	Vector dir;
	float dist;

	// See if we are standing in water

	cont = gi.pointcontents( origin, 0 );

	if ( !(cont & MASK_WATER) )
		return;

	// Get parms

	damage = ev->GetFloat( 1 );
	radius = ev->GetFloat( 2 );

	if ( !damage || !radius )
		return;

	// Determine what brush we are in

	brushnum = gi.pointbrushnum( origin, 0 );

	// Find everything in radius

	ent = NULL;

	for( ent = findradius( ent, origin, radius ) ; ent ; ent = findradius( ent, origin, radius ) )
		{
		if ( ent->takedamage )
			{
			entity_brushnum = gi.pointbrushnum( origin, 0 );

			if ( brushnum == entity_brushnum )
				{
				dir = ent->origin - origin;
				dist = dir.length();

				if ( dist < radius )
					{
					real_damage = damage - ( damage * ( dist / radius ) );
					if ( ent->isSubclassOf( Player ) )
						real_damage *= hz_sim::ProgressionSystem::Get().GetIncomingDamageMultiplier();
					ent->Damage( this, this, real_damage, origin, dir, vec_zero, 0, 0, MOD_ELECTRICWATER );
					}
				}
			}
		}
	}

void Actor::DamageOnceStart( Event * )
   {
	SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON, true );
	SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_DAMAGED, false );
	}

void Actor::DamageOnceStop( Event * )
   {
	SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON, false );
	}

void Actor::DamageAllowed( Event *ev )
   {
	SetActorFlag( ACTOR_FLAG_DAMAGE_ALLOWED, ev->GetBoolean( 1 ) );
	}

qboolean Actor::CanAttackFrom( const Vector &pos, const Entity *ent, qboolean usecurrentangles )
	{
   int      mask;
	Vector	delta;
	Vector	start;
	Vector	end;
	float		len;
	trace_t	trace;
	Entity	*t;
   Vector   ang;

	if ( usecurrentangles )
		{
   	Vector	dir;

		// Fixme ?
      //start = pos + GunPosition() - origin;
		start = pos + centroid - origin;
		end = ent->centroid;
		end.z += ( ent->absmax.z - ent->centroid.z ) * 0.75f;
		delta = end - start;
      ang = delta.toAngles();
      ang.x = ang.x;
      ang.y = angles.y;
		len = delta.length();
   	ang.AngleVectors( &dir, NULL, NULL );
      dir *= len;
      end = start + dir;
		}
	else
		{
		// Fixme ?
      //start = pos + GunPosition() - origin;
		start = pos + centroid - origin;
		end = ent->centroid;
		end.z += ( ent->absmax.z - ent->centroid.z ) * 0.75f;
      delta = end - start;
      len = delta.length();
		}

	// shoot past the guy we're shooting at
	end += delta * 4.0f;

	// Check if he's visible
   mask = MASK_SHOT;
	trace = G_Trace( start, vec_zero, vec_zero, end, this, mask, false, "Actor::CanShootFrom" );
	if ( trace.startsolid )
		{
		return false;
		}

   // see if we hit anything at all
   if ( !trace.ent )
      {
      return false;
      }

	// If we hit the guy we wanted, then shoot
	if ( trace.ent == ent->edict )
		{
		return true;
		}

	// If we hit someone else we don't like, then shoot
	t = trace.ent->entity;
	if ( enemyManager->IsValidEnemy( t ) )
		{
		return true;
		}

	// if we hit something breakable, check if shooting it will
   // let us shoot someone.
	if ( t->isSubclassOf( Object ) ||
		t->isSubclassOf( ScriptModel ) )
		{
      trace = G_Trace( Vector( trace.endpos ), vec_zero, vec_zero, end, t, mask, false, "Actor::CanShootFrom 2" );
	   if ( trace.startsolid )
		   {
		   return false;
		   }
      // see if we hit anything at all
      if ( !trace.ent )
         {
         return false;
         }

	   // If we hit the guy we wanted, then shoot
	   if ( trace.ent == ent->edict )
		   {
		   return true;
		   }

	   // If we hit someone else we don't like, then shoot
	   if ( enemyManager->IsValidEnemy( trace.ent->entity ) )
		   {
		   return true;
		   }

      // Forget it then
      return false;
		}

	return false;
	}

qboolean Actor::CanAttack( Entity *ent,	qboolean usecurrentangles )
	{
   return CanAttackFrom( origin, ent, usecurrentangles );
	}

qboolean Actor::EntityHasFireType( Entity *ent, firetype_t fire_type	)
	{
	Player *player;
	Weapon *weapon;
	firetype_t weapon_fire_type;

	if ( !ent )
		return false;

	if ( !ent->isSubclassOf( Player ) )
		return true;

	player = (Player *)(Entity *)ent;

	// Try left hand

	weapon = player->GetActiveWeapon( WEAPON_LEFT );

	if ( weapon )
		{
		weapon_fire_type = weapon->GetFireType( FIRE_MODE1 );

		if ( weapon_fire_type == fire_type )
			return true;
		}

	// Try right hand

	weapon = player->GetActiveWeapon( WEAPON_RIGHT );

	if ( weapon )
		{
		weapon_fire_type = weapon->GetFireType( FIRE_MODE1 );

		if ( weapon_fire_type == fire_type )
			return true;
		}

	// Try dual weapons

	weapon = player->GetActiveWeapon( WEAPON_DUAL );

	if ( weapon )
		{
		weapon_fire_type = weapon->GetFireType( FIRE_MODE1 );

		if ( weapon_fire_type == fire_type )
			return true;
		}

	return false;
	}

void Actor::DamageEnemy( Event *ev )
	{
	// Get our current enemy
	Entity *currentEnemy;
	Vector dir;

	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	dir = currentEnemy->origin - origin;
	dir.normalize();

	float damage = 0.0f;
	float knockback = 0.0f;
	
	if ( ev->NumArgs() > 0 )
		damage = ev->GetFloat( 1 );

	if ( ev->NumArgs() > 1 )
		{
		str modelName = ev->GetString( 2 );

		Event *attachEvent = new Event(EV_SpawnEffect);
		if ( !attachEvent )
			return;

		attachEvent->AddString( modelName );
		attachEvent->AddString( "Bip01" );
		attachEvent->AddFloat( 2.5 );
		
		currentEnemy->ProcessEvent( attachEvent );
		}

	if ( ev->NumArgs() > 2 )
		knockback = ev->GetFloat( 3 );

	if ( damage > 0.0f )
		{
		if ( currentEnemy->isSubclassOf( Player ) )
			damage *= hz_sim::ProgressionSystem::Get().GetIncomingDamageMultiplier();
		currentEnemy->Damage( this, this, damage, vec_zero, dir, vec_zero, (int)knockback, 0, MOD_CRUSH );
		}

	}

void Actor::DamageSelf( Event *ev )
	{
	float damage  = 0;
	str MOD_String = "crush";
	int attack_means_of_death;
	Event* event;

	if (ev->NumArgs() > 0 )
		damage = ev->GetFloat( 1 );

	if (ev->NumArgs() > 1 )
		MOD_String = ev->GetString( 2 );

	attack_means_of_death = MOD_NameToNum( MOD_String );
	
	event = new Event( EV_Damage );
	event->AddFloat(damage);
	event->AddEntity(this);
	event->AddEntity(this);
	event->AddVector(vec_zero);
	event->AddVector(vec_zero);
	event->AddVector(vec_zero);
	event->AddInteger( 0 );
	event->AddInteger( 0 );
	event->AddInteger( attack_means_of_death );
	ProcessEvent( event );
	}

void Actor::FireWeapon( Event * )
	{
	if ( GetActorFlag( ACTOR_FLAG_TURRET_MODE ) && !hz_sim::EpsGridManager::Get().AreTurretsPowered() )
		{
		combatSubsystem->StopFireWeapon();
		return;
		}
	if ( ShouldThrottleSuppressedFire( entnum, level.time ) )
		{
		combatSubsystem->StopFireWeapon();
		return;
		}
	if ( hz_sim::UnifiedAiSystem::Get().IsTurretHackedFriendly( entnum, level.time ) )
		{
		Entity* cur = enemyManager ? enemyManager->GetCurrentEnemy() : nullptr;
		if ( !cur || cur->deadflag || IsFriendlyToPlayer( cur ) )
			{
			if ( Entity* hostile = FindNearestHostileEnemyForHackedTurret( this ) )
				{
				enemyManager->SetCurrentEnemy( hostile );
				combatSubsystem->AimWeaponTag( hostile );
				}
			else
				{
				if ( enemyManager )
					enemyManager->ClearCurrentEnemy();
				combatSubsystem->StopFireWeapon();
				return;
				}
			}
		}
	combatSubsystem->FireWeapon();
	}

void Actor::StopFireWeapon( Event * )
	{
	combatSubsystem->StopFireWeapon();
	}
