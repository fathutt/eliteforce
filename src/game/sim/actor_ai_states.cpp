/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
All rights reserved. Derived from the Star Trek: Elite Force II 1.10 SDK.
Modifications Copyright (C) 2026 Hazard Engine contributors.
===========================================================================
*/

// GAME-10: Decomposed from actor.cpp/actor_ai.cpp (Actor state machines, behaviors, packages and group coordination)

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
#include "hull_breach.h"
#include "squad_command.h"
#include "ai_unified.h"
#include "actor_acting.h"
#include "cloak_system.h"
#include "ship_deck_graph.h"
#include "zerog_system.h"

#include <algorithm>
#include <cmath>

namespace
{

bool CanActorStepSafely( const Actor& actor, const Vector& stepDir, float stepDist )
{
	const Vector probePos = actor.origin + stepDir * stepDist;
	const Vector startUp = actor.origin + Vector( 0.0f, 0.0f, 18.0f );
	const Vector probeUp = probePos + Vector( 0.0f, 0.0f, 18.0f );
	const trace_t wallTr = G_Trace( startUp, actor.mins, actor.maxs, probeUp, &actor,
									actor.edict->clipmask, false, "ActorStepWall" );
	if ( wallTr.fraction < 0.85f || wallTr.startsolid || wallTr.allsolid )
	{
		return false;
	}
	const Vector probeDown = probePos - Vector( 0.0f, 0.0f, 48.0f );
	const trace_t floorTr = G_Trace( probeUp, actor.mins, actor.maxs, probeDown, &actor,
									 actor.edict->clipmask, false, "ActorStepFloor" );
	return ( floorTr.fraction < 1.0f && !floorTr.startsolid && floorTr.plane.normal[2] >= 0.7f );
}

bool SteerActorTowardPoint( Actor& actor, const float target[3], float desiredSpeed, float cryoMult, float minDist )
{
	if ( actor.GetActorFlag( ACTOR_FLAG_TURRET_MODE ) )
	{
		return false;
	}
	Vector dir( target[0] - actor.origin.x, target[1] - actor.origin.y, 0.0f );
	if ( dir.lengthSquared() <= minDist * minDist )
	{
		return false;
	}
	dir.normalize();
	Vector chosen = dir;
	if ( !CanActorStepSafely( actor, chosen, 44.0f ) )
	{
		const Vector left( dir.x * 0.7071f - dir.y * 0.7071f, dir.x * 0.7071f + dir.y * 0.7071f, 0.0f );
		const Vector right( dir.x * 0.7071f + dir.y * 0.7071f, -dir.x * 0.7071f + dir.y * 0.7071f, 0.0f );
		if ( CanActorStepSafely( actor, left, 40.0f ) )
		{
			chosen = left;
		}
		else if ( CanActorStepSafely( actor, right, 40.0f ) )
		{
			chosen = right;
		}
		else
		{
			return false;
		}
	}
	const float speed = std::clamp( desiredSpeed, 80.0f, 290.0f ) * cryoMult;
	actor.velocity.x = chosen.x * speed;
	actor.velocity.y = chosen.y * speed;
	return true;
}

void FaceActorTowardPoint( Actor& actor, const float target[3] )
{
	Vector delta( target[0] - actor.origin.x, target[1] - actor.origin.y, 0.0f );
	if ( delta.lengthSquared() <= 16.0f )
	{
		return;
	}
	const float targetYaw = delta.toAngles()[YAW];
	float diff = AngleSubtract( targetYaw, actor.angles[YAW] );
	diff = std::clamp( diff, -25.0f, 25.0f );
	actor.angles[YAW] = AngleMod( actor.angles[YAW] + diff );
	actor.angles[PITCH] = 0.0f;
	actor.angles[ROLL] = 0.0f;
	actor.setAngles( actor.angles );
	Vector fwd;
	actor.angles.AngleVectors( &fwd );
	if ( actor.movementSubsystem )
	{
		actor.movementSubsystem->setAnimDir( fwd );
		actor.movementSubsystem->setMoveDir( fwd );
	}
	if ( actor.combatSubsystem )
	{
		actor.combatSubsystem->AimWeaponTag( Vector( target[0], target[1], target[2] + 32.0f ) );
	}
}

Entity* FindNearestHostileActorForHacked( const Actor& self )
{
	const auto& ai = hz_sim::UnifiedAiSystem::Get();
	Entity* best = nullptr;
	float bestDistSq = 1280.0f * 1280.0f;
	for ( int e = 1; e < globals.num_entities; ++e )
	{
		const gentity_t* ge = &g_entities[e];
		if ( !ge->inuse || !ge->entity || ge->entity == &self || !ge->entity->isSubclassOf( Actor ) )
		{
			continue;
		}
		Actor* cand = static_cast<Actor*>( ge->entity );
		if ( cand->deadflag || cand->health <= 0.0f || cand->actortype != IS_ENEMY ||
			 ai.IsTurretHackedFriendly( e, level.time ) )
		{
			continue;
		}
		const float d2 = ( cand->centroid - self.centroid ).lengthSquared();
		if ( d2 < bestDistSq )
		{
			bestDistSq = d2;
			best = cand;
		}
	}
	return best;
}

} // namespace

//===================================================================================
// Stimuli Control 
//===================================================================================
void Actor::RespondTo( Event *ev )
	{
	str stimuli = ev->GetString( 1 );
	qboolean respond = ev->GetBoolean( 2 );
		
	sensoryPerception->RespondTo( stimuli , respond );
	}

void Actor::PermanentlyRespondTo( Event *ev )
	{
	str stimuli = ev->GetString( 1 );
	qboolean respond = ev->GetBoolean( 2 );
		
	sensoryPerception->PermanentlyRespondTo( stimuli , respond );

	}

//
// Name:        RepostEvent()
// Parameters:  Event *ev,
//              Event &event_type
// Description: Reposts the passed in event
//
void Actor::RepostEvent( Event *ev,	const Event &event_type )
	{
	Event *event;
	int i;
	str token;

	event = new Event( event_type );

	for( i = 1 ; i <= ev->NumArgs() ; i++ )
		{
		token = ev->GetString( i );
		event->AddString( token.c_str() );
		}

	event->SetThread( ev->GetThread() );

	PostEvent( event, FRAMETIME );
	}

//===================================================================================
// StateMachine And FuzzyEngine Functions
//   -- These Functions deal with managing the Actor's State Machine
//      and Fuzzy Engine
//===================================================================================

//
// Name:        LoadStateMap()
// Parameters:  Event *ev
// Description: Loads a StateMap into memory
//
void Actor::LoadStateMap( Event *ev	)
	{
	str anim_name;
	qboolean loading;

	// Load the new state map

	statemap_name = ev->GetString( 1 );

	freeConditionals( conditionals );
	//conditionals.FreeObjectList();
	statemap = GetStatemap( statemap_name, ( Condition<Class> * )Conditions, &conditionals, false );

	// Set the first state
	if ( ev->NumArgs() > 1 )
		idle_state_name = ev->GetString( 2 );
	else if ( fuzzyEngine )
		idle_state_name = "START";
	else
		idle_state_name = "IDLE";

	if ( ev->NumArgs() > 2 )
		loading = ev->GetBoolean( 3 );
	else
		loading = false;

	// Initialize the actors first animation

	if ( !loading )
		{
		SetState( idle_state_name.c_str() );
		SetGlobalState(global_state_name.c_str() );

		if ( currentState )
			anim_name = currentState->getLegAnim( *this, &conditionals );

		if ( anim_name == "" && !newanim.length() )
			anim_name = "idle";
			

		SetAnim( anim_name.c_str(), EV_Anim_Done );
		ChangeAnim();

		}
	}

//--------------------------------------------------------------
// Name:		LoadMasterStateMap()
// Class:		Actor
//
// Description:	Loads the Master State Map for the Actor
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::LoadMasterStateMap( Event *ev	)
	{
	qboolean loading;	

	// Load the new state map
	masterstatemap_name = ev->GetString( 1 );

	freeConditionals( master_conditionals );
	masterstatemap = GetStatemap( masterstatemap_name, ( Condition<Class> * )Conditions, &master_conditionals, false );
	
	// Set the first state
	master_idle_state_name = "START";
	
	if ( ev->NumArgs() > 2 )
		loading = ev->GetBoolean( 3 );
	else
		loading = false;

	// Initialize the actors first animation

	if ( !loading )
		{
		SetMasterState( master_idle_state_name.c_str() );		
		}
	}

//
// Name:        SetGlobalState()
// Parameters:  const char *state_name
// Description: Sets the Current Global State to state_name
//
void Actor::SetGlobalState( const char *state_name )
	{
	if ( !statemap )
		return;

	if ( deadflag )
		return;

	if ( globalState )
		globalState->ProcessExitCommands( this );

   globalState = statemap->FindGlobalState( state_name );
	}

//
// Name:        SetState()
// Parameters:  const char *state_name
// Description: Sets the Current State to state_name
//
void Actor::SetState( const char *state_name )
	{
	ClassDef *cls;
	int i;
	Event *e;

	if ( !statemap )
		return;

	if ( deadflag )
		return;

	if ( currentState )
		currentState->ProcessExitCommands( this );

   currentState = statemap->FindState( state_name );
	state_time = level.time;

	// Set the behavior

	if ( currentState  )
		{
		cls = getClass( currentState->getBehaviorName() );

		if ( cls )
			{
			if ( currentState->numBehaviorParms() )
				{
				e = new Event( EV_Behavior_Args );

				for ( i = 1 ; i <= currentState->numBehaviorParms() ; i++ )
					e->AddString( currentState->getBehaviorParm( i ) );

				SetBehavior( ( Behavior * )cls->newInstance(), e );
				}
			else
				{
				SetBehavior( ( Behavior * )cls->newInstance() );
				}
			}
		
		cls = getClass( currentState->getHeadBehaviorName() );

		if ( cls )
			{
			if ( currentState->numHeadBehaviorParms() )
				{
				e = new Event( EV_Behavior_Args );

				for ( i = 1; i <= currentState->numHeadBehaviorParms() ; i++ )
					e->AddString( currentState->getHeadBehaviorParm( i ) );

				SetHeadBehavior( ( Behavior * )cls->newInstance(), e );
				}
			else
				{
				SetHeadBehavior( ( Behavior * )cls->newInstance() );
				}
			}
		
		cls = getClass( currentState->getEyeBehaviorName() );

		if ( cls )
			{
			if ( currentState->numEyeBehaviorParms() )
				{
				e = new Event ( EV_Behavior_Args );

				for ( i = 1; i <= currentState->numEyeBehaviorParms() ; i++ )
					e->AddString( currentState->getEyeBehaviorParm( i ) );

				SetEyeBehavior( ( Behavior * )cls->newInstance(), e );
				}
			else
				{
				SetEyeBehavior( ( Behavior * )cls->newInstance() );
				}
			}

		cls = getClass( currentState->getTorsoBehaviorName() );

		if ( cls )
			{
			if ( currentState->numTorsoBehaviorParms() )
				{
				e = new Event ( EV_Behavior_Args );

				for ( i = 1; i <= currentState->numTorsoBehaviorParms(); i++ )
					e->AddString( currentState->getTorsoBehaviorParm( i ) );

				SetTorsoBehavior( (Behavior *)cls->newInstance(), e );
				}
			else
				{
				SetTorsoBehavior( (Behavior *)cls->newInstance() );
				}
			}

		InitState();
		currentState->ProcessEntryCommands( this );
		}
	else
		{
		gi.WDPrintf( "State %s not found\n", state_name );
		}
	}

void Actor::resetStateMachine( void )
{
	SetState( idle_state_name );
}

void Actor::SetMasterState( Event *ev )
{
	SetMasterState(ev->GetString( 1 ) );
}

//--------------------------------------------------------------
// Name:		SetMasterState()
// Class:		Actor
//
// Description:	Sets the Current Master State to state_name
//
// Parameters:	const str &state_name
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetMasterState( const str &state_name )
	{
	if ( !masterstatemap )
		return;

	if ( deadflag )
		return;

	if ( currentMasterState )
		currentMasterState->ProcessExitCommands( this );

	currentMasterState = masterstatemap->FindState( state_name );
	masterstate_time = level.time;
	
	// Masterstates don't have behaviors -- They are for transitioning
	// the regular statemaps that DO have behaviors.
	// Set the behavior
	if ( currentMasterState  )
		{
		InitMasterState();
		currentMasterState->ProcessEntryCommands( this );
		}
	else
		{
		gi.WDPrintf( "Master State %s not found\n", state_name.c_str() );
		}

	if ( actortype == IS_TEAMMATE )
		{
		const int slot = hz_sim::SquadCommandManager::Get().FindSlotByEntNum( entnum );
		if ( slot >= 0 )
			hz_sim::SquadCommandManager::Get().SetMemberScripted( slot, IsScriptedPriorityLocked() );
		}
	}

//
// Name:        InitState()
// Parameters:  None
// Description: Initializes a state
//
void Actor::InitState( void )
	{
	float min_time;
	float max_time;

	if ( !currentState )
		return;

	min_time = currentState->getMinTime();
	max_time = currentState->getMaxTime();

	if ( ( min_time != -1.0f ) && ( max_time != -1.0f ) )
		{
		SetActorFlag( ACTOR_FLAG_STATE_DONE_TIME_VALID, true );

		state_done_time = level.time + min_time + G_Random( max_time - min_time );
		}
	else
		{
		SetActorFlag( ACTOR_FLAG_STATE_DONE_TIME_VALID, false );
		}

	state_time = level.time;
	times_done = 0;

	ClearStateFlags();	
	command = "";

	SetActorFlag( ACTOR_FLAG_ANIM_DONE, false );
	SetActorFlag( ACTOR_FLAG_NOISE_HEARD, false );

	}

//--------------------------------------------------------------
// Name:		InitMasterState()
// Class:		Actor
//
// Description:	Initializes a master state
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::InitMasterState( void )
	{
	float min_time;
	float max_time;

	if ( !currentMasterState )
		return;

	min_time = currentMasterState->getMinTime();
	max_time = currentMasterState->getMaxTime();

	if ( ( min_time != -1.0f ) && ( max_time != -1.0f ) )
		{
		SetActorFlag( ACTOR_FLAG_MASTER_STATE_DONE_TIME_VALID, true );

		masterstate_done_time = level.time + min_time + G_Random( max_time - min_time );
		}
	else
		{
		SetActorFlag( ACTOR_FLAG_MASTER_STATE_DONE_TIME_VALID, false );
		}

	masterstate_time = level.time;
	masterstate_times_done = 0;	
	}

//
// Name:        RegisterBehaviorPackage()
// Parameters:  Event *ev
// Description: Registers a BehaviorPackage with the packageManager
//
void Actor::RegisterBehaviorPackage( Event *ev )
	{
	packageManager->RegisterPackage(ev->GetString( 1 ) );
	}

//
// Name:        UnRegisterBehaviorPackage()
// Parameters:  Event *ev
// Description: UnRegisters a BehaviorPackage with the packageManager
//
void Actor::UnRegisterBehaviorPackage( Event *ev )
	{
   packageManager->UnregisterPackage(ev->GetString( 1 ) );
	}

void Actor::SetPackageTendency( Event *ev )
   {
   str packageName = ev->GetString( 1 );
   float tendency  = ev->GetFloat( 2 );

   personality->SetBehaviorTendency( packageName, tendency );
   }

//
// Name:        LoadFuzzyEngine()
// Parameters:  Event *ev
// Description: Loads a Fuzzy Engine into memory
//
void Actor::LoadFuzzyEngine( Event *ev	)
	{
	// Load the new fuzzy engine

	fuzzyengine_name = ev->GetString( 1 );
   //fuzzy_conditionals.FreeObjectList();
	freeConditionals( fuzzy_conditionals );
	fuzzyEngine = GetFuzzyEngine( fuzzyengine_name, ( Condition<Class> * )Conditions, &fuzzy_conditionals, false );
   fuzzyEngine_active = true;

	}

//--------------------------------------------------------------
// Name:		ProcessActorStateMachine()
// Class:		Actor
//
// Description:	Evaluates our state map file
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ProcessActorStateMachine( void )
{
	int count;
	str behavior_arg;
	str behavior_name;
	str headBehavior_name;
	str eyeBehavior_name;
	str torsoBehavior_name;
	str currentTorsoAnim;
	str currentanim;
	str stateLegAnim;
	str stateTorsoAnim;
	ClassDef *cls = NULL;
	State *laststate = NULL;

	stateLegAnim = animname;
	stateTorsoAnim = TorsoAnimName;

	count = 0;

	if ( deadflag || !currentState || _downedState || _stunnedUnconscious )
		return;

	if ( !IsScriptedPriorityLocked() && mode != ACTOR_MODE_SCRIPT &&
		 hz_sim::UnifiedAiSystem::Get().IsTurretHackedFriendly( entnum, level.time ) )
		{
		hz_sim::UnifiedAiSystem::Get().ApplyHackedTurretStateToActor( entnum, true );
		if ( enemyManager )
			{
			Entity* cur = enemyManager->GetCurrentEnemy();
			const bool curFriendly = !cur || cur->deadflag || cur->isSubclassOf( Player ) ||
				( cur->isSubclassOf( Actor ) && static_cast<Actor*>( cur )->actortype == IS_TEAMMATE );
			if ( curFriendly )
				{
				if ( Entity* hostile = FindNearestHostileActorForHacked( *this ) )
					enemyManager->SetCurrentEnemy( hostile );
				else
					enemyManager->ClearCurrentEnemy();
				}
			}
		}

	if ( actortype == IS_TEAMMATE && !IsScriptedPriorityLocked() )
		{
		auto& sq = hz_sim::SquadCommandManager::Get();
		const int slot = sq.FindSlotByEntNum( entnum );
		const hz_sim::SquadMemberRuntime* rt = ( slot >= 0 ) ? sq.GetMemberRuntime( slot ) : nullptr;
		const auto stance = rt ? rt->activeStance : sq.GetStance();
		const auto ctx = rt ? rt->activeContext : hz_sim::SquadContextKind::None;

		if ( stance == hz_sim::SquadStance::FormUp || stance == hz_sim::SquadStance::Recall )
			{
			if ( Player *pl = GetPlayer( 0 ) )
				followTarget.specifiedFollowTarget = pl;
			if ( stance == hz_sim::SquadStance::Recall )
				enemyManager->ClearCurrentEnemy();
			}
		else
			{
			followTarget.specifiedFollowTarget = NULL;
			}

		if ( rt && ctx != hz_sim::SquadContextKind::None )
			{
			Vector targetPos( rt->orderPos[0], rt->orderPos[1], rt->orderPos[2] );
			Entity* ctxEnt = ( rt->orderTargetEntNum >= 0 && rt->orderTargetEntNum < MAX_GENTITIES )
				? g_entities[rt->orderTargetEntNum].entity
				: nullptr;
			if ( ctxEnt && ctxEnt != world && !ctxEnt->deadflag )
				targetPos = ctxEnt->origin;

			if ( ctx == hz_sim::SquadContextKind::EngageTarget && ctxEnt && !ctxEnt->deadflag )
				{
				enemyManager->SetCurrentEnemy( ctxEnt );
				}
			else if ( ctx != hz_sim::SquadContextKind::EngageTarget )
				{
				const Vector delta = targetPos - origin;
				const float distSq = delta.lengthSquared();
				if ( ctx == hz_sim::SquadContextKind::SealBreach && distSq <= 96.0f * 96.0f )
					{
					const float repairPos[3] = { targetPos.x, targetPos.y, targetPos.z };
					hz_sim::HullBreachManager::Get().ForceSeal( rt->orderTargetEntNum );
					hz_sim::HullBreachManager::Get().TryFieldRepairAt( repairPos, 100.0f, 128.0f );
					hz_sim::ZeroGSystem::Get().TryFieldRepairAt( repairPos, 100.0f, 128.0f );
					}
				else if ( ctx == hz_sim::SquadContextKind::ReviveAlly && ctxEnt && ctxEnt->isSubclassOf( Actor ) && distSq <= 96.0f * 96.0f )
					{
					static_cast<Actor*>( ctxEnt )->ReviveActorFromDowned();
					}
				else if ( distSq > 72.0f * 72.0f && velocity.lengthSquared() < 120.0f * 120.0f )
					{
					Vector dir = delta;
					dir.z = 0.0f;
					if ( dir.lengthSquared() > 1.0f )
						{
						dir.normalize();
						if ( CanActorStepSafely( *this, dir, 36.0f ) )
							{
							velocity = dir * 210.0f;
							}
						}
					}
				}
			}
		}

	if ( !IsScriptedPriorityLocked() && !level.cinematic &&
		 ( mode == ACTOR_MODE_AI || mode == ACTOR_MODE_IDLE ) )
		{
		const float actorPos[3] = { origin.x, origin.y, origin.z };
		const float cryoMult = hz_sim::ShipDeckGraph::Get().GetCryoSlowMultAtPoint( actorPos );
		auto& unifiedAi = hz_sim::UnifiedAiSystem::Get();

		if ( unifiedAi.ShouldEvaluateActorTick( entnum, level.time ) )
			{
			hz_sim::AiDecisionContext aiCtx;
			aiCtx.entNum = entnum;
			aiCtx.groupId = ( actortype == IS_TEAMMATE )
				? hz_sim::UnifiedAiSystem::kPlayerSquadGroupId
				: GetGroupID();
			aiCtx.faction = inheritsFrom( "AmbientCrew" )
				? hz_sim::AiFaction::AmbientCrew
				: hz_sim::UnifiedAiSystem::InferFactionForActor(
					targetname.c_str(), getArchetype().c_str(), model.c_str(), actortype == IS_TEAMMATE );
			aiCtx.origin[0] = origin.x;
			aiCtx.origin[1] = origin.y;
			aiCtx.origin[2] = origin.z;
			Vector fwdVec;
			angles.AngleVectors( &fwdVec );
			aiCtx.forward[0] = fwdVec.x;
			aiCtx.forward[1] = fwdVec.y;
			aiCtx.forward[2] = fwdVec.z;
			aiCtx.healthPct = ( max_health > 0.0f ) ? ( health * 100.0f / max_health ) : 100.0f;
			aiCtx.shieldPct = aiCtx.healthPct;
			aiCtx.isPlayerAlly = ( actortype == IS_TEAMMATE );
			aiCtx.nowSec = level.time;
			if ( Entity* curEnemy = enemyManager ? enemyManager->GetCurrentEnemy() : nullptr )
				{
				aiCtx.inCombat = true;
				aiCtx.hasThreat = true;
				aiCtx.threatEntNum = curEnemy->entnum;
				aiCtx.threatPos[0] = curEnemy->origin.x;
				aiCtx.threatPos[1] = curEnemy->origin.y;
				aiCtx.threatPos[2] = curEnemy->origin.z;
				}
			if ( actortype == IS_TEAMMATE )
				{
				if ( Player* pl = GetPlayer( 0 ) )
					{
					Vector fwd;
					pl->GetVAngles().AngleVectors( &fwd );
					aiCtx.hasPlayerPos = true;
					aiCtx.playerPos[0] = pl->origin.x;
					aiCtx.playerPos[1] = pl->origin.y;
					aiCtx.playerPos[2] = pl->origin.z;
					aiCtx.playerAimDir[0] = fwd.x;
					aiCtx.playerAimDir[1] = fwd.y;
					aiCtx.playerAimDir[2] = fwd.z;
					float stepOut[3]{};
					aiCtx.playerAimingThroughMe = hz_sim::UnifiedAiSystem::ComputeLineOfFireSidestep(
						aiCtx.playerPos, aiCtx.playerAimDir, aiCtx.origin, stepOut );
					}
				}
			const hz_sim::AiActorIntent intent = unifiedAi.EvaluateActorIntent( aiCtx );
			if ( intent.actingPose != hz_sim::ActingPoseKind::None )
				{
				hz_sim::ActorActingManager::Get().SetActingPose( entnum, intent.actingPose );
				}
			if ( intent.emotionTag != 0 )
				{
				hz_sim::ActorActingManager::Get().SetEmotion( entnum, intent.emotionTag, 0.75f );
				}
			if ( actortype == IS_ENEMY )
				{
				auto& cloak = hz_sim::CloakSystemManager::Get();
				if ( intent.requestCloak && !cloak.IsCloakCapable( entnum ) )
					{
					cloak.SetCloaked( entnum, true );
					cloak.SyncEntityFlags( entnum, edict->s.eFlags, edict->s.renderfx, edict->s.alpha );
					}
				else if ( !intent.requestCloak && cloak.IsCloakCapable( entnum ) )
					{
					cloak.SyncEntityFlags( entnum, edict->s.eFlags, edict->s.renderfx, edict->s.alpha );
					}
				}

			if ( intent.hasMoveTarget && intent.action != hz_sim::AiActionKind::ScriptedOverride )
				{
				const float hVelSq = velocity.x * velocity.x + velocity.y * velocity.y;
				const bool urgentMove = ( intent.action == hz_sim::AiActionKind::ReactHazard ) ||
					intent.avoidingLineOfFire;
				if ( urgentMove || hVelSq < 140.0f * 140.0f )
					{
					const float minDist = ( intent.action == hz_sim::AiActionKind::ReactHazard ) ? 24.0f
						: ( intent.avoidingLineOfFire ? 16.0f : 40.0f );
					const float moveSpeed = intent.avoidingLineOfFire
						? std::min( intent.moveSpeed, 220.0f )
						: intent.moveSpeed;
					SteerActorTowardPoint( *this, intent.moveTarget, moveSpeed, cryoMult, minDist );
					}
				if ( intent.action == hz_sim::AiActionKind::UseCover )
					{
					const float dx = intent.moveTarget[0] - origin.x;
					const float dy = intent.moveTarget[1] - origin.y;
					SetActorFlag( ACTOR_FLAG_AT_COVER_NODE, ( dx * dx + dy * dy ) <= 64.0f * 64.0f );
					}
				}

			bool divertedToDecoy = false;
			if ( actortype == IS_ENEMY && !unifiedAi.IsTurretHackedFriendly( entnum, level.time ) &&
				 unifiedAi.IsHoloDecoyActive() )
				{
				const hz_sim::ActiveHoloDecoy& dec = unifiedAi.GetActiveHoloDecoy();
				const float dx = dec.pos[0] - origin.x;
				const float dy = dec.pos[1] - origin.y;
				const float dz = dec.pos[2] - origin.z;
				if ( ( dx * dx + dy * dy + dz * dz ) <= 768.0f * 768.0f )
					{
					FaceActorTowardPoint( *this, dec.pos );
					divertedToDecoy = true;
					}
				}
			if ( !divertedToDecoy && intent.hasLookTarget &&
				 intent.action != hz_sim::AiActionKind::None &&
				 intent.action != hz_sim::AiActionKind::ScriptedOverride )
				{
				FaceActorTowardPoint( *this, intent.lookTarget );
				}

			if ( !intent.fireWeapon && combatSubsystem &&
				 ( intent.action == hz_sim::AiActionKind::ReactHazard ||
				   intent.action == hz_sim::AiActionKind::AvoidLineOfFire ) )
				{
				combatSubsystem->StopFireWeapon();
				}
			}

		if ( cryoMult < 0.999f )
			{
			const float maxCryoSpeed = std::max( 60.0f, 180.0f * cryoMult );
			const float hSq = velocity.x * velocity.x + velocity.y * velocity.y;
			if ( hSq > maxCryoSpeed * maxCryoSpeed )
				{
				const float scale = maxCryoSpeed / std::sqrt( hSq );
				velocity.x *= scale;
				velocity.y *= scale;
				}
			}
		}

	if ( ( mode != ACTOR_MODE_AI ) && ( mode != ACTOR_MODE_IDLE ) )
		return;
	
	do
		{
		// Since we could get into an infinite loop here, do a check to make sure we don't.
		count++;
		if ( count > 10 )
			{
			gi.WDPrintf( "Possible infinite loop in state '%s'\n", currentState->getName() );
			if ( count > 50 )
				{
				gi.Error( ERR_DROP, "Stopping due to possible infinite state loop\n" );
				break;
				}
			}

		// Determine the next state to go to
		laststate = currentState;

		//Attempt to evaluate our global state.
		if ( !currentState->IgnoreGlobalStates() && globalState )
			{
			currentState = globalState->Evaluate( *this , &conditionals );

			//If, after the evaluation, our state is still the global state, 
			//that means nothing in the global state required a transition, 
			//so we can safely evaluate our main state
			if ( currentState == globalState )
				{
				currentState = laststate;
				}
			else
				{
				ClearStateFlags();

				// Process exit commands of the last state
				laststate->ProcessExitCommands( this );
				// Process entry commands of the new state
				currentState->ProcessEntryCommands( this );
				}
			}
		
		//Evaluate our current state
		currentState = currentState->Evaluate( *this, &conditionals );

		if ( !currentState )
			return;

		// Change the behavior if the state has changed
		if ( laststate != currentState )
			{
			// Clear our _checkedChance flag
			_checkedChance = false;

			// Process exit commands of the last state
			laststate->ProcessExitCommands( this );
			lastState = laststate;

			// Process entry commands of the new state
			currentState->ProcessEntryCommands( this );

			// End Old Behaviors
			if ( behavior )
				{
				EndBehavior();
				//behavior->End(*this);
				//behavior = NULL;
				}

			if ( torsoBehavior )
			   {
				EndTorsoBehavior();
				//torsoBehavior->End(*this);
				//torsoBehavior = NULL;
			   }

			// Setup the new behavior
			behavior_name = currentState->getBehaviorName();
			
			// Check if our behavior is set up in the GPD
			if ( !behavior_name.length() )
				{
				GameplayManager *gpm = GameplayManager::getTheGameplayManager();
				str stateName = currentState->getName();
				str objname = getArchetype();

				stateName = objname + "." + stateName;
				if ( gpm->hasObject( stateName ) )
					{
					if ( gpm->hasProperty( stateName , "behavior" ) )
						{
						behavior_name = gpm->getStringValue( stateName , "behavior" );
						}
					}
	
				}

			if ( behavior_name.length() )
				{
				cls = getClass( currentState->getBehaviorName() );
				}
			//else if ( behavior )
			//	{
			//	behavior->End(*this);
			//	behavior = NULL;
			//	}
            

			if ( cls )
				{
				if ( currentState->numBehaviorParms() )
					{
					int i;
					Event *e = new Event( EV_Behavior_Args );

					for ( i = 1 ; i <= currentState->numBehaviorParms() ; i++ )
						e->AddString( currentState->getBehaviorParm( i ) );

					SetBehavior( ( Behavior * )cls->newInstance(), e );
					}
				else
					{
					SetBehavior( ( Behavior * )cls->newInstance() );
					}
				}
			else if ( behavior_name.length() )
				{
				gi.WDPrintf( "Invalid behavior name %s\n", behavior_name.c_str() );
				}

			// Setup the new torso behavior
			torsoBehavior_name = currentState->getTorsoBehaviorName();
			cls = 0;

			if ( torsoBehavior_name.length() )
				cls = getClass( currentState->getTorsoBehaviorName() );
         //else if ( torsoBehavior )
         //   {
         //  torsoBehavior->End(*this);
         //   torsoBehavior = NULL;
         //   }

			if ( cls )
				{
				if ( currentState->numTorsoBehaviorParms() )
					{
					int i;
					Event *e = new Event( EV_Behavior_Args );

					for ( i = 1 ; i <= currentState->numTorsoBehaviorParms() ; i++ )
						e->AddString( currentState->getTorsoBehaviorParm( i ) );

					SetTorsoBehavior( ( Behavior * )cls->newInstance(), e );
					}
				else
					{
					SetTorsoBehavior( ( Behavior * )cls->newInstance() );
					}
					
				}
			else if ( torsoBehavior_name.length() )
				{
				gi.WDPrintf( "Invalid torso behavior name %s\n", torsoBehavior_name.c_str() );
				}
			// Initialize some stuff for changing states

			InitState();
			}

		// See if we've SOMEHOW managed to get in a state with no behavior,
		// yet we're still playing a behavior. WTF.  Break out of the behavior
		// immediately if this is the case.
		behavior_name = currentState->getBehaviorName();
		if ( !behavior_name.length() )
			{
			GameplayManager *gpm = GameplayManager::getTheGameplayManager();
			str stateName = currentState->getName();
			str objname = getArchetype();

			stateName = objname + "." + stateName;
			if ( gpm->hasObject( stateName ) )
				{
				if ( gpm->hasProperty( stateName , "behavior" ) )
					{
					behavior_name = gpm->getStringValue( stateName , "behavior" );
					}
				}
			}

		if ( behavior && !behavior_name.length() )
			{
			EndBehavior();
			//behavior->End(*this);
			//behavior = NULL;
			}
            

		// Change the animation if it has changed
		currentanim = currentState->getLegAnim( *this, &conditionals );
		currentTorsoAnim = currentState->getTorsoAnim( *this, &conditionals );		

		// We need to store the stateAnimation in local variables because we won't actually change
		// the animation until the next frame update.  If we don't store them here, we'll reset them
		// every time we loop -- I tried moving this section outside of the while loop, but that didn't
		// work well either. 
		if ( deadflag ) return;

		if ( !GetActorFlag(ACTOR_FLAG_PLAYING_DIALOG_ANIM) )
			{
			if ( currentanim.length() && ( strcmp( stateLegAnim , currentanim.c_str() ) != 0 ) )
				{
				SetAnim( currentanim, EV_Anim_Done, legs );
				stateLegAnim = currentanim;
				}

			if ( currentTorsoAnim.length() && ( strcmp( stateTorsoAnim , currentTorsoAnim.c_str() ) != 0 ) )
				{
				SetAnim( currentTorsoAnim, EV_Torso_Anim_Done, torso );
				stateTorsoAnim = currentTorsoAnim;
				}
			}
			
		/*
		if ( (laststate != currentState) && !currentTorsoAnim.length() )
			{
			TorsoAnimName = "";
			animate->ClearTorsoAnim();
			}
		*/

		if ( showStates != DEBUG_NONE && laststate != currentState )
			_printDebugInfo(laststate->getName() , currentState->getName() , currentanim , currentTorsoAnim );

      }
 	while( laststate != currentState );
}

//--------------------------------------------------------------
// Name:		ProcessMasterStateMachine()
// Class:		Actor
//
// Description:	Processes our Master State Machine.  This file
//				is used to specify which state machine we will
//				actually run.  It CANNOT run behaviors or set
//				animations... It is only in place to set which
//				main state machine will run
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ProcessMasterStateMachine( void )
	{
	int count;
	State	*laststate = NULL;

	if ( !masterstatemap )
		return;

	if ( deadflag || !currentMasterState )
		return;

	if ( ( mode != ACTOR_MODE_AI ) && ( mode != ACTOR_MODE_IDLE ) )
		return;
	

	count = 0;
	do
		{
		// Since we could get into an infinite loop here, do a check to make sure we don't.

		count++;
		if ( count > 10 )
			{
			gi.WDPrintf( "Possible infinite loop in Master State '%s'\n", currentMasterState->getName() );
			if ( count > 50 )
				{
				gi.Error( ERR_DROP, "Stopping due to possible infinite state loop\n" );
				break;
				}
			}

		// Determine the next state to go to
		laststate = currentMasterState;

		
		currentMasterState = currentMasterState->Evaluate( *this, &master_conditionals );			
		if ( !currentMasterState )
			return;
			

		if ( laststate != currentMasterState )
			{
			laststate->ProcessExitCommands( this );
			lastMasterState = laststate;

			// Process entry commands of the new state
			currentMasterState->ProcessEntryCommands( this );
			InitMasterState();
			}
		
		} while( laststate != currentMasterState );

	}

//
// Name:        EndBehavior()
// Parameters:  None
// Description: Ends the current behavior
//
void Actor::EndBehavior( void	)
	{
	Event *event;
	if ( behavior )
		{
		behavior->End( *this );
		// If we are controlled, notify our controller of the behavior's ending.
		if ( _controller && (_controller == behavior->GetController()) )
		{
			event = new Event ( EV_Actor_BehaviorFinished );
			event->AddInteger( behaviorCode );
			event->AddString( behaviorFailureReason );
			_controller->ProcessEvent( event );
		}

		delete behavior;
		behavior = NULL;
		}

   // Required so that script threads will get the waitfor notification
	if ( scriptthread )
		{
			CThread *t = scriptthread;
			scriptthread = NULL;

         if ( t )
            {
			   event = new Event( EV_MoveDone );
			   event->AddEntity( this );
			   t->ProcessEvent( event );
            }
         }

   // Prevent previous behaviors from stopping the next behavior
   CancelEventsOfType( EV_Actor_EndBehavior );
	}

//
// Name:        EndHeadBehavior()
// Parameters:  None
// Description: Ends the current head behavior
//
void Actor::EndHeadBehavior( void )
	{

	if ( headBehavior )
		{
		headBehavior->End( *this );
		delete headBehavior;
		headBehavior = NULL;
		}

   // Prevent previous behaviors from stopping the next behavior
   CancelEventsOfType( EV_Actor_EndHeadBehavior );	
	}

//
// Name:        EndEyeBehavior()
// Parameters:  None
// Description: Ends the current eye behavior
//
void Actor::EndEyeBehavior( void	)
	{
	if ( eyeBehavior )
		{
		eyeBehavior->End( *this );
		delete eyeBehavior;
		eyeBehavior = NULL;
		}

   // Prevent previous behaviors from stopping the next behavior
   CancelEventsOfType( EV_Actor_EndEyeBehavior );	
	}

//
// Name:        EndTorsoBehavior()
// Parameters:  None
// Description: Ends the current torso behavior
//
void Actor::EndTorsoBehavior( void )
	{
	if ( torsoBehavior )
		{
		torsoBehavior->End( *this );
		delete torsoBehavior;
		torsoBehavior = NULL;
		}

   // Prevent previous behaviors from stopping the next behavior
   CancelEventsOfType( EV_Actor_EndTorsoBehavior );	
	}

//
// Name:        EndAllBehaviors()
// Parameters:  None
// Description: Ends all current behaviors
//
void Actor::EndAllBehaviors( void )
	{
	EndBehavior();
	EndHeadBehavior();
	EndEyeBehavior();
	EndTorsoBehavior();
	}

//
// Name:        SetBehavior()
// Parameters:  Behavior *newbehavior
//              Event    *startevent
//              CThread  *newthread
// Description: Sets the current behavior
//
void Actor::SetBehavior ( Behavior *newbehavior, Event *startevent, CThread *newthread	)
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		// Delete the unused stuff

		if ( newbehavior )
			delete newbehavior;
		if ( startevent )
			delete startevent;

		return;
		}

	// End any previous behavior, but don't call EV_MoveDone if we're using the same thread,
	// or we'll end THIS behavior
	if ( scriptthread == newthread )
		{
		scriptthread = NULL;
		}
	EndBehavior();

	behavior = newbehavior;
   behaviorCode = BEHAVIOR_EVALUATING;
	if ( behavior )
		{
		Wakeup();

		if ( startevent )
			{
			behavior->ProcessEvent( startevent );
			}
		currentBehavior = behavior->getClassname();
		if ( _controller ) behavior->SetController( _controller );
		behavior->SetSelf( this );
		behavior->Begin( *this );
		scriptthread = newthread;
		}
	}

//
// Name:        SetHeadBehavior()
// Parameters:  Behavior *newbehavior
//              Event    *startevent
//              CThread  *newthread
// Description: Sets the current head behavior
//
void Actor::SetHeadBehavior( Behavior *newHeadBehavior, Event *startevent, CThread *newthread )
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		// Delete the unused stuff

		if ( newHeadBehavior )
			delete newHeadBehavior;
		if ( startevent )
			delete startevent;

		return;
		}

	// End any previous behavior, but don't call EV_MoveDone if we're using the same thread,
	// or we'll end THIS behavior
	if ( scriptthread == newthread )
		{
		scriptthread = NULL;
		}

	if ( headBehavior )
		{
		currentHeadBehavior = headBehavior->getClassname();
		str newHeadBehaviorName = newHeadBehavior->getClassname();

		if ( currentHeadBehavior == newHeadBehaviorName )
			{
			if ( startevent )
				{
				headBehavior->ProcessEvent( startevent );
				}

			return;
			}
		}

	EndHeadBehavior();

	headBehavior = newHeadBehavior;
	if ( headBehavior )
		{
		Wakeup();

		if ( startevent )
			{
			headBehavior->ProcessEvent( startevent );
			}
		currentHeadBehavior = headBehavior->getClassname();
		headBehavior->Begin( *this );
		scriptthread = newthread;
		}
	}

//
// Name:        SetEyeBehavior()
// Parameters:  Behavior *newbehavior
//              Event    *startevent
//              CThread  *newthread
// Description: Sets the current eye behavior
//
void Actor::SetEyeBehavior ( Behavior *newEyeBehavior, Event *startevent, CThread *newthread	)   
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		// Delete the unused stuff

		if ( newEyeBehavior )
			delete newEyeBehavior;
		if ( startevent )
			delete startevent;

		return;
		}

	// End any previous behavior, but don't call EV_MoveDone if we're using the same thread,
	// or we'll end THIS behavior
	if ( scriptthread == newthread )
		{
		scriptthread = NULL;
		}
	EndEyeBehavior();

	eyeBehavior = newEyeBehavior;
	if ( eyeBehavior )
		{
		Wakeup();

		if ( startevent )
			{
			eyeBehavior->ProcessEvent( startevent );
			}
		currentEyeBehavior = eyeBehavior->getClassname();
		eyeBehavior->Begin( *this );
		scriptthread = newthread;
		}
	}

//
// Name:        SetTorsoBehavior()
// Parameters:  Behavior *newbehavior
//              Event    *startevent
//              CThread  *newthread
// Description: Sets the current torso behavior
//
void Actor::SetTorsoBehavior(	Behavior *newTorsoBehavior, Event *startevent, CThread *newthread	)   
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		// Delete the unused stuff

		if ( newTorsoBehavior )
			delete newTorsoBehavior;
		if ( startevent )
			delete startevent;

		return;
		}

	// End any previous behavior, but don't call EV_MoveDone if we're using the same thread,
	// or we'll end THIS behavior
	if ( scriptthread == newthread )
		{
		scriptthread = NULL;
		}
	EndTorsoBehavior();

	torsoBehavior = newTorsoBehavior;
	torsoBehaviorCode = BEHAVIOR_EVALUATING;
	if ( torsoBehavior )
		{
		//turnThinkOn();
		Wakeup();

		if ( startevent )
			{
			torsoBehavior->ProcessEvent( startevent );
			}
		currentTorsoBehavior = torsoBehavior->getClassname();
		torsoBehavior->Begin( *this );
		scriptthread = newthread;
		}
	}

//
// Name:        EndBehaviorEvent
// Parameters:  Event *ev
// Description: Calls EndBehavior
//
void Actor::EndBehaviorEvent( Event * )
	{
	EndBehavior();
	}

//
// Name:        EndHeadBehaviorEvent
// Parameters:  Event *ev
// Description: Calls EndHeadBehavior
//
void Actor::EndHeadBehaviorEvent( Event * )
	{
	EndHeadBehavior();
	}

//
// Name:        EndEyeBehaviorEvent
// Parameters:  Event *ev
// Description: Calls EndEyeBehavior
//
void Actor::EndEyeBehaviorEvent( Event * )
	{
   EndEyeBehavior();
	}

//
// Name:        EndTorsoBehaviorEvent
// Parameters:  Event *ev
// Description: Calls EndTorsoBehavior
//
void Actor::EndTorsoBehaviorEvent( Event *	)
	{
   EndTorsoBehavior();
	}

//
// Name:        NotifyBehavior()
// Parameters:  Event *ev
// Description: Tells the current behavior that the anim is done
//
void Actor::NotifyBehavior( Event * )
	{
	if ( behavior )
		{
		behavior->ProcessEvent( EV_Behavior_AnimDone );
		SetActorFlag( ACTOR_FLAG_ANIM_DONE, true );
		}
	}

//
// Name:        NotifyHeadBehavior()
// Parameters:  Event *ev
// Description: Tells the current head behavior that the anim is done
//
void Actor::NotifyHeadBehavior( Event *	)	
	{
	if ( headBehavior )
		{
		headBehavior->ProcessEvent( EV_Behavior_AnimDone );
		SetActorFlag( ACTOR_FLAG_ANIM_DONE, true );
		}
	}

//
// Name:        NotifyEyeBehavior()
// Parameters:  Event *ev
// Description: Tells the current eye behavior that the anim is done
//
void Actor::NotifyEyeBehavior( Event * )
	{
	if ( eyeBehavior )
		{
		eyeBehavior->ProcessEvent( EV_Behavior_AnimDone );
		SetActorFlag( ACTOR_FLAG_ANIM_DONE, true );
		}
	}

//
// Name:        NotifyTorsoBehavior()
// Parameters:  Event *ev
// Description: Tells the current torso behavior that the anim is done
//
void Actor::NotifyTorsoBehavior( Event * )
	{
	if ( torsoBehavior )
		{
		torsoBehavior->ProcessEvent( EV_Behavior_AnimDone );
		SetActorFlag( ACTOR_FLAG_TORSO_ANIM_DONE, true );
		}
	}

// Description: Initalizes the actor's ThinkStrategy
//
void Actor::InitThinkStrategy()
	{
	thinkStrategy = std::make_unique<DefaultThink>();
	}

void Actor::InitStrategos()
	{
	strategos = std::make_unique<DefaultStrategos>( this );
	}

void Actor::InitEnemyManager()
	{
	enemyManager = std::make_unique<EnemyManager>( this );
	}

void Actor::InitPackageManager()
	{
	packageManager = std::make_unique<PackageManager>( this );
	}

void Actor::InitMovementSubsystem()
	{
	movementSubsystem = std::make_unique<MovementSubsystem>( this );
	}

void Actor::InitPersonality()
	{
	personality = std::make_unique<Personality>( this );
	}

void Actor::InitCombatSubsystem()
	{
	combatSubsystem = std::make_unique<CombatSubsystem>( this );
	}

void Actor::InitHeadWatcher()
   {
   headWatcher = std::make_unique<HeadWatcher>( this );
   }

void Actor::InitPostureController()
{
	postureController = std::make_unique<PostureController>( this );
}

void Actor::_notifyGroupOfDamage()
   {
	_notifyGroupOfEnemy();
   }

void Actor::_notifyGroupOfKilled()
   {
	_notifyGroupOfEnemy();
   }

void Actor::_notifyGroupSpottedEnemy()
	{
	_notifyGroupOfEnemy();
	}

void Actor::_notifyGroupOfEnemy()
{
   Actor *act;
   Entity *currentEnemy;
   int i;

   enemyManager->FindHighestHateEnemy();
   currentEnemy = enemyManager->GetCurrentEnemy();

   if ( !currentEnemy )
      return;

   for( i = 1; i <= ActiveList.NumObjects(); i++ )
      {
      act = ActiveList.ObjectAt( i );
		
		if ( act->GetGroupID() == GetGroupID() )
         {
         act->sensoryPerception->Stimuli(STIMULI_ALL);
         act->enemyManager->TryToAddToHateList( currentEnemy );
         act->enemyManager->SetCurrentEnemy( currentEnemy );
         act->personality->SetAggressiveness( 1.0f);
         }
		}
   
   for ( i = 1; i <= SleepList.NumObjects(); i++ )
      {
      act = SleepList.ObjectAt( i );
		
		if ( act->GetGroupID() == GetGroupID() )
         {
			act->sensoryPerception->Stimuli(STIMULI_ALL);
         act->enemyManager->TryToAddToHateList( currentEnemy );
         act->enemyManager->SetCurrentEnemy( currentEnemy );
         act->personality->SetAggressiveness( 1.0f);
         }      
      }   
}

void Actor::SetFuzzyEngineActive( Event *ev )
   {
   qboolean active = ev->GetBoolean( 1 );
   fuzzyEngine_active = active;
   }

//--------------------------------------------------------------
// Name:		SetBehaviorPackage()
// Class:		Actor
//
// Description:	Calls SetBehaviorPackage()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetBehaviorPackage( Event *ev )
{
	SetBehaviorPackage(ev->GetString( 1 ) );	
}

//--------------------------------------------------------------
// Name:		SetBehaviorPackage()
// Class:		Actor
//
// Description:	Attempts to set the requested behavior package
//
// Parameters:	const str &packageName
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetBehaviorPackage( const str &packageName )
{
	if ( !masterstatemap )
	{
	assert ( masterstatemap );
	gi.WDPrintf( "You cannot set a behavior package on actor %s because it does not have a masterstatemap, please report this to the AI Programmer\n" , targetname.c_str() );
	return;
	}

	if ( !stricmp( packageName.c_str() , "auto" ) )
		{
		SetMasterState( "START" );
		}
	else
		{
		SetMasterState( "SCRIPTED" );
		strategos->SetBehaviorPackage( packageName );
		}
	
}

//--------------------------------------------------------------
// Name:		UseBehaviorPackage()
// Class:		Actor
//
// Description:	Calls UseBehaviorPackage()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::UseBehaviorPackage( Event *ev )
{
	UseBehaviorPackage(ev->GetString( 1 ) );
}

//--------------------------------------------------------------
// Name:		UseBehaviorPackage()
// Class:		Actor
//
// Description:	Tells the Strategos to set the requested
//				behavior packaged
//
// Parameters:	const str &packageName
//
// Returns:		None
//--------------------------------------------------------------
void Actor::UseBehaviorPackage( const str &packageName )
{
	strategos->SetBehaviorPackage( packageName );
}

//--------------------------------------------------------------
// Name:		ChildUseBehaviorPackage()
// Class:		Actor
//
// Description:	Calls UseBehaviorPackage()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildUseBehaviorPackage( Event *ev )
{
	ChildUseBehaviorPackage(ev->GetString( 1 ) , ev->GetString( 2 ) );
}

//--------------------------------------------------------------
//
// Name:			GetAttachedChildActor
// Class:			Actor
//
// Description:		Gets an attached child actor by name
//
// Parameters:		const str& childName -- Child actor to find
//
// Returns:			Actor* -- The child or NULL if not found.
//
//--------------------------------------------------------------
Actor* Actor::GetAttachedChildActor( const str& childName )
{
	Entity *child = 0;
	Actor *childActor = 0;

	if ( !bind_info )
		return NULL;

	child		= NULL;
	childActor	= NULL;

	for ( int i=0; i < MAX_MODEL_CHILDREN; i++ )
		{
		if ( bind_info->children[i] == ENTITYNUM_NONE )
			continue;

		child = ( Entity * )G_GetEntity( bind_info->children[i] );

		if ( !stricmp(child->TargetName() , childName.c_str() ) )
			{
			if ( child->isSubclassOf(Actor) )
				childActor = (Actor*)child;

			if ( childActor )
				return childActor;
			}
		}

	return NULL;
}

//--------------------------------------------------------------
// Name:		ChildUseBehaviorPackage()
// Class:		Actor
//
// Description:	Tells the Strategos to set the requested
//				behavior packaged
//
// Parameters:	const str &packageName
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildUseBehaviorPackage( const str &childName , const str &packageName )
{
	Actor *childActor = 0;
	
	childActor = GetAttachedChildActor(childName);
	if ( childActor )
		childActor->SetBehaviorPackage( packageName );
}

//--------------------------------------------------------------
// Name:		ChildSetAnim()
// Class:		Actor
//
// Description:	Calls ChildSetAnim()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildSetAnim( Event *ev )
{
	ChildSetAnim(ev->GetString( 1 ) , ev->GetString( 2 ) );
}

//--------------------------------------------------------------
// Name:		ChildSuicide()
// Class:		Actor
//
// Description:	Calls ChildSetAnim()
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildSuicide( Event *ev )
{
	Actor *childActor = 0;
	str childName = ev->GetString( 1 );
	
	childActor = GetAttachedChildActor(childName);
	if ( childActor )
		childActor->ProcessEvent(EV_Actor_Suicide);

}

//--------------------------------------------------------------
// Name:		ChildSetAnim()
// Class:		Actor
//
// Description:	Tells the Strategos to set the requested
//				anim
//
// Parameters:	const str &childName -- Child to find
//				const str &animName -- Name of anim to set
//
// Returns:		None
//--------------------------------------------------------------
void Actor::ChildSetAnim( const str &childName , const str &animName )
{
	Actor *childActor = 0;
	
	childActor = GetAttachedChildActor(childName);
	if ( childActor )
		childActor->SetAnim(animName);
}

//--------------------------------------------------------------
// Name:		WhatsWrong()
// Class:		Actor
//
// Description:	Reports the failure condition for the current behavior
//				to the console
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::WhatsWrong( Event * )
{
	gi.Printf( "\n------------------------------------------" );

	
	if ( !behaviorFailureReason.length() )
		gi.Printf( "\nNo Failure Reason given for behavior %s\n", currentBehavior.c_str() );			
	else
		gi.Printf( "\nReason: %s" , behaviorFailureReason.c_str() );		

	
	gi.Printf( "\n------------------------------------------" );

}

//--------------------------------------------------------------
// Name:		WhatAreYouDoing()
// Class:		Actor
//
// Description:	Debug Function that can be called from the console
//				to give us state information on this actor
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::WhatAreYouDoing( Event * )
{
	str tName;
	tName = targetname;
	if ( !tName.length() )
		tName = "None";

	gi.Printf( "\n-----------------------------------------------" );
	gi.Printf( "\nTargetName : %s\n" , tName.c_str()               );
	gi.Printf( "\n-----------------------------------------------" );
	
	if ( masterstatemap )
		{
		PrintMasterStateInfo();
		PrintBehaviorPackageInfo();
		}
	else
		{
		gi.Printf( "\nNo Master State" );
		gi.Printf( "\n" );
		
		if ( statemap )
			PrintStateMapInfo();
		else
			gi.Printf( "\nNo State Map\n" );
		}

	gi.Printf( "\n-----------------------------------------------" );
}

//--------------------------------------------------------------
// Name:		PrintMasterStateInfo()
// Class:		Actor
//	
// Description:	Prints information about the MasterState in the console
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::PrintMasterStateInfo()
{
	gi.Printf( "\nMasterState Information:"                                      );
	gi.Printf( "\nMasterState File: %s"          , masterstatemap->Filename()    );
	gi.Printf( "\nMasterState Current State: %s" , currentMasterState->getName() );
	gi.Printf( "\nMasterState Last State: %s"    , lastMasterState->getName()    );
	gi.Printf( " \n" );	
	gi.Printf( " \n" );	

}

//--------------------------------------------------------------
// Name:		PrintBehaviorPackageInfo()
// Class:		Actor
//
// Description:	Prints information about the BehaviorPackage in the console
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::PrintBehaviorPackageInfo()
{
	gi.Printf( "\nBehaviorPackage Information:"                                                 );
	gi.Printf( "\nCurrent Behavior Package Name: %s"  , packageManager->GetCurrentPackageName().c_str() );

	if ( currentState )
		gi.Printf( "\nCurrent Behavior Package State: %s" , currentState->getName()                 );
	else
		gi.Printf( "\nCurrent Behavior Package State: !!!!!NULL!!!!!");

	gi.Printf( "\nLast Behavior Package State: %s"    , lastState->getName()                    );
	gi.Printf( " \n" );	
	gi.Printf( " \n" );	
}

//--------------------------------------------------------------
// Name:		PrintStateMapInfo()
// Class:		Actor
//
// Description:	Prints information about the state map in the console
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
void Actor::PrintStateMapInfo()
{
	gi.Printf( "\nState Map Information: "                      );
	gi.Printf( "\nState Map File: %s" , statemap->Filename()    );
	gi.Printf( "\nCurrent State: %s"  , currentState->getName() );
	gi.Printf( "\nLast State: %s"     , lastState->getName()    );
	gi.Printf( " \n" );	
	gi.Printf( " \n" );	
}

//--------------------------------------------------------------
// Name:		GroupMemberInjured()
// Class:		Actor
//
// Description:	Appropriately sets the ACTOR_FLAG_GROUPMEMBER_INJURED flag
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::GroupMemberInjured( Event *ev )
{
	bool injured = ev->GetBoolean( 1 );

	if ( injured )
		SetActorFlag( ACTOR_FLAG_GROUPMEMBER_INJURED , true );
	else
		SetActorFlag( ACTOR_FLAG_GROUPMEMBER_INJURED , false );
}

void Actor::EvaluateEnemies( Event * )
{
	if ( !enemyManager->IsLockedOnCurrentEnemy() )		
		enemyManager->FindHighestHateEnemy();		
}

void Actor::ForgetEnemies( Event* )
{
	if( enemyManager )
	{
		enemyManager->ClearCurrentEnemy();
		enemyManager->ClearHateList();
	}
}

//==============================================================
// Controller functions
//==============================================================

//===============================================================
// Name:		RequestControl
// Class:		Actor
//
// Description:	Requests control of the actor from a listener.  If
//				the actor is not under control, the request is granted.
//				If the actor is under control, but the previous 
//				request was not exclusive, then the previous controller
//				loses control, is notified of this, and the new
//				controller takes over.
//
//				If the previous controller did take exclusive control,
//				this request is denied.
//
//				I considered adding ACTOR_CONTROL_SHARED, but decided
//				I'll wait on that until its needed.
// 
// Parameters:	Listener*			-- the controller
//				ActorControlType	-- one of:
//								Actor::ACTOR_CONTROL_AUTO_RELEASE
//								Actor::ACTOR_CONTROL_LOCKED
//
// Returns:		bool		-- true if the request was granted.
// 
//===============================================================
bool Actor::RequestControl
(
	Listener			*controller,
	ActorControlType	 controlType
)
{
	if ( !_controller )
	{
		_controller		= controller ;
		_controlType	= controlType ;
		return true ;
	}

	if ( _controlType != ACTOR_CONTROL_LOCKED )
	{
		Event *ev = new Event( EV_Actor_ControlLost );
		_controller->ProcessEvent( ev );
		_controller = controller ;
		return true ;
	}

	return false ;
}

//===============================================================
// Name:		ReleaseControl
// Class:		Actor
//
// Description: Releases control of an actor by a controller.  This
//				request is only denied if the requester is not the
//				controller.
// 
// Parameters:	Listener*	-- the controller releasing control.
//
// Returns:		bool		-- true unless requester is not controller,
//							   or actor isn't under control. 
// 
//===============================================================
bool Actor::ReleaseControl
(
	Listener	*controller
)
{
	if ( !_controller )					return false ;
	if ( _controller != controller )	return false ;

	_controller		= 0 ;
	_controlType	= ACTOR_CONTROL_NONE ;
	return true ;
}

//--------------------------------------------------------------
// Name:		LoadPostureStateMachine()
// Class:		Actor
//
// Description:	Creates a new Posture State Machine
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::LoadPostureStateMachine( Event *ev )
{
	bool loading;
	if ( ev->NumArgs() > 1 )
		loading = ev->GetBoolean( 2 );
	else
		loading = false;

	postureController->setPostureStateMap( ev->GetString( 1 ) , loading );
}

//--------------------------------------------------------------
// Name:		PostureAnimDone()
// Class:		Actor
//
// Description:	Event Handler for the completion of a posture animation
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::PostureAnimDone( Event * )
{
	SetActorFlag(ACTOR_FLAG_POSTURE_ANIM_DONE , true );
}

//--------------------------------------------------------------
// Name:		SendEventToGroup()
// Class:		Actor
//
// Description:	Sends an event to the Actor's group
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SendEventToGroup( Event *ev )
{
	int parmCount = ev->NumArgs();
	str eventToSend = ev->GetString( 1 );

	Event *event = new Event( eventToSend.c_str() );

	for ( int i = 2 ; i <= parmCount ; i++ )
		{
		event->AddToken( ev->GetToken( i ) );
		}

	groupcoordinator->SendEventToGroup( event , GetGroupID() );
}

//--------------------------------------------------------------
// Name:		GroupAttack()
// Class:		Actor
//
// Description: Sends an attack event to the Actor's group
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::GroupAttack( Event *ev )
{
	Event *attackEvent;
	Entity *enemy;
	bool force = false;

	enemy = enemyManager->GetCurrentEnemy();
	if ( !enemy )
		return;

	if ( ev->NumArgs() > 0 )
		force = ev->GetBoolean( 1 );

	attackEvent = new Event(EV_Actor_Attack);
	attackEvent->AddEntity( enemy );
	attackEvent->AddInteger( force );

	groupcoordinator->SendEventToGroup( attackEvent, GetGroupID() ); 

}

//--------------------------------------------------------------
// Name:		GroupAttack()
// Class:		Actor
//
// Description: Sends an attack event to the Actor's group
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::GroupActorType( Event *ev )
{
	Event *typeEvent;
	str type;

	typeEvent = new Event(EV_Actor_SetActorType);
	typeEvent->AddString( ev->GetString( 1 ) );
	
	groupcoordinator->SendEventToGroup( typeEvent, GetGroupID() ); 

}

void Actor::SelectNextEnemy( Event* )
{
	enemyManager->FindNextEnemy();
}

void Actor::SelectClosestEnemy( Event * )
{
	enemyManager->FindClosestEnemy();
}

const str Actor::GetStateVar( const str& varName )
{
	for ( const auto& checkVar : stateVarList )
		{
		if( checkVar->varName == varName )
			{
				return checkVar->varValue;
			}
		}
	
	return "";
}

void Actor::SetPostureState( Event *ev )
{
	postureController->setPostureState( ev->GetString( 1 ) , ev->GetString( 2 ) );
}

void Actor::AddStateFlag( unsigned int flag )
	{
	int current_other_part;
	part_t *other_part;
	Entity *other_ent;
	Actor *other_act;
	int current_part;
	part_t *part;

	// Update my state flags

	state_flags |= flag;

	// Update all the other parts of my state flags

	for ( current_other_part = 1 ; current_other_part <= parts.NumObjects() ; current_other_part++ )
		{
		other_part = &parts.ObjectAt( current_other_part );

		other_ent = other_part->ent;
		other_act = (Actor *)other_ent;

		// Look for ourselves in this part's part list

		for ( current_part = 1 ; current_part <= other_act->parts.NumObjects() ; current_part++ )
			{
			part = &other_act->parts.ObjectAt( current_part );

			if ( part->ent == this )
				{
				// Found ourselves, update state flags

				part->state_flags |= flag;
				}
			}
		}
	}

void Actor::ClearStateFlags( void )
	{
	int current_part;
	part_t *part;

	// Clear my state flags

	state_flags = 0;

	// Clear all the other parts state flags

	for ( current_part = 1 ; current_part <= parts.NumObjects() ; current_part++ )
		{
		part = &parts.ObjectAt( current_part );

		part->state_flags = 0;
		}

	movementSubsystem->clearBlockingEntity();
	}

void Actor::SetFlagOnEnemy( Event *ev )
	{
	str flag_name;
	int flag;
	qboolean flag_bool;
	Actor* act = 0;

	flag_name = ev->GetString(1);
	flag_bool = ev->GetBoolean(2);

	flag = ActorFlag_string_to_int( flag_name );
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !currentEnemy->isSubclassOf( Actor ) )
		return;

	act = (Actor*)(Entity*)currentEnemy;
	
	if ( act )
		act->SetActorFlag( flag, flag_bool );	
	}

void Actor::TurnOnEnemyAI(	Event * )
	{
	Actor* act = 0;
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !currentEnemy->isSubclassOf( Actor ) )
		return;

	act = (Actor*)(Entity*)currentEnemy;
	
	if ( act )
		act->TurnAIOn();
	}

void Actor::TurnOffEnemyAI( Event * )
	{
	Actor* act = 0;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !currentEnemy->isSubclassOf( Actor ) )
		return;

	act = (Actor*)(Entity*)currentEnemy;
	
	if ( act )
		act->TurnAIOff();
	}

void Actor::ClearCurrentEnemy( Event * )
	{
	enemyManager->ClearCurrentEnemy();
	}

//===================================================================================
// Init Functions For Helper Classes
//===================================================================================

//
// Name:        InitGameComponent()
// Parameters:  None
// Description: Initalizes the actor's GameComponent
//
void Actor::InitGameComponent()
   {
	gameComponent = std::make_unique<EFGameComponent>( this );
	}

void Actor::InitSensoryPerception()
	{
	sensoryPerception = std::make_unique<SensoryPerception>( this );
	}
