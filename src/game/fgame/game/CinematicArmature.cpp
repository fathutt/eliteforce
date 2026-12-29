//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/CinematicArmature.cpp                      $
// $Revision:: 44                                                             $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 2002 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
// DESCRIPTION:
//		Implementation of Cinematic Armature classes.
//

#include "_pch_cpp.h"
#include "CinematicArmature.h"

bool CinematicArmature::_debug = false ;

//----------------------------------------------------------------
//             C I N E M A T I C   A R M A T U R E
//----------------------------------------------------------------
CinematicArmature	theCinematicArmature ;

Event EV_CinematicArmature_PlayCinematic
(
	"playCinematic",
	EV_CONSOLE | EV_SCRIPTONLY,
	"sS",
	"cinematic originname",
	"Play the current cinematic or the specified one once."
);
Event EV_CinematicArmature_PlayCinematicAt
(
	"playCinematicAt",
	EV_CONSOLE | EV_SCRIPTONLY,
	"sVF",
	"cinematic origin yaw",
	"Play a cinematic at the specified origin with optional yaw rotatioin."
);
Event EV_CinematicArmature_Debug
(
	"debug",
	EV_CONSOLE | EV_SCRIPTONLY,
	NULL,
	NULL,
	"Turns on debugging information for cinematics."
);

CLASS_DECLARATION( Listener, CinematicArmature, NULL )
{
	{ &EV_CinematicArmature_PlayCinematic,		&CinematicArmature::playCinematic },
	{ &EV_CinematicArmature_PlayCinematicAt,	&CinematicArmature::playCinematicAt },
	{ &EV_CinematicArmature_Debug,				&CinematicArmature::debugCinematics },

	{ NULL, NULL }
};


//===============================================================
// Name:		CinematicArmature
// Class:		CinematicArmature
//
// Description: Constructor
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
CinematicArmature::CinematicArmature() :
	_cinematic( NULL )
{
}


//===============================================================
// Name:		~CinematicArmature
// Class:		CinematicArmature
//
// Description: Destructor
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
CinematicArmature::~CinematicArmature( void )
{
	deleteAllCinematics();
	_cinematicList.FreeObjectList();
	_cinematic = NULL ;
}


//===============================================================
// Name:		deleteAllCinematics
// Class:		CinematicArmature
//
// Description: Deletes all the cinematics currently in the
//				list.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicArmature::deleteAllCinematics( void )
{
	int numCinematics = _cinematicList.NumObjects();
	for (int cinematicIdx = 1; cinematicIdx <= numCinematics; cinematicIdx++)
	{
		Cinematic *cinematic = _cinematicList.ObjectAt(cinematicIdx);
		delete cinematic ;
	}
}


//===============================================================
// Name:		clearCinematicsList
// Class:		CinematicArmature
//
// Description: Removes all the outstanding cinematics in the
//				list.  Leaves the mediocre ones.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicArmature::clearCinematicsList( void )
{
	_cinematicList.ClearObjectList();
//	deleteAllCinematics();
}



//===============================================================
// Name:		getCinematic
// Class:		CinematicArmature
//
// Description: Retrieves the cinematic with the specified name.
// 
// Parameters:	const str& -- name of the cinematic to retrieve.
//
// Returns:		Cinematic* -- pointer to the specified cinematic.
//							  Returns 0 (NULL) if not found.
// 
//===============================================================
Cinematic* CinematicArmature::getCinematicByName( const str &cinematicName )
{
	int numCinematics = _cinematicList.NumObjects();
	for (int cinematicIndex = 1; cinematicIndex <= numCinematics; cinematicIndex++)
	{
		Cinematic *cinematic = _cinematicList.ObjectAt(cinematicIndex);
		if (cinematic->targetname == cinematicName)
			return cinematic ;
	}
	return 0 ; // NULL 
}



//===============================================================
// Name:		playCinematic
// Class:		CinematicArmature
//
// Description: Plays (starts) the specified cinematic.  This
//				event also loads the cinematic if it is not already
//				loaded (where as start will give an error).  This
//				event is a shorthand for loading and starting a
//				cinematic.
// 
// Parameters:	Event* -- EV_CinematicArmature_PlayCinematic
//
// Returns:		None
// 
//===============================================================
void CinematicArmature::playCinematic( Event *ev )
{
	if ( ev->NumArgs() >= 1)
	{
		str cinematicName = ev->GetString( 1 );
		_cinematic = getCinematicByName( cinematicName ) ;
		if ( !_cinematic )
		{
			if ( !loadCinematic( cinematicName ))
			{
				ev->Error("playCinematic: Unable to load cinematic %s\n", cinematicName.c_str() );
				return ;
			}
		}
	}
	else if ( !_cinematic )
	{
		ev->Error("startCinematic: No current cinematic to start!" );
		return ;
	}

	assert( _cinematic ) ;

	str originName ;
	if ( ev->NumArgs() == 2 )
	{
		originName = ev->GetString( 2 );
	}

	_cinematic->startAtNamedOrigin( originName );
}

//===============================================================
// Name:		playCinematicAt
// Class:		CinematicArmature
//
// Description: Plays a cinematic at a dynamically specified origin
//				and yaw rotation.
// 
// Parameters:	Event* -- EV_CinematicArmature_PlayCinematicAt
//
// Returns:		None
// 
//===============================================================
void CinematicArmature::playCinematicAt( Event *ev )
{
	if ( ev->NumArgs() >= 1)
	{
		str cinematicName = ev->GetString( 1 );
		_cinematic = getCinematicByName( cinematicName ) ;
		if ( !_cinematic )
		{
			if ( !loadCinematic( cinematicName ))
			{
				ev->Error("playCinematicat: Unable to load cinematic %s\n", cinematicName.c_str() );
				return ;
			}
		}
	}
	else if ( !_cinematic )
	{
		ev->Error("playCinematicat: No current cinematic to start!" );
		return ;
	}

	assert( _cinematic ) ;
	Vector	origin( 0.0f, 0.0f, 0.0f ) ;
	float	yaw	= 0.0f ;

	if ( ev->NumArgs() >= 2 )
	{
		origin = ev->GetVector( 2 );
	}

	if ( ev->NumArgs() == 3 )
	{
		yaw = ev->GetFloat( 3 );
	}

	_cinematic->startAtOrigin( origin, yaw );
}


//===============================================================
// Name:		loadCinematic
// Class:		CinematicArmature
//
// Description: Loads a cinematic from disk.  This will always
//				reload the cinematic.
// 
// Parameters:	const str& -- name of the cinematic to load (.cin file)
//
// Returns:		bool -- true if load was successful.
// 
//===============================================================
bool CinematicArmature::loadCinematic( const str &cinematicName )
{
	CinematicPtr	cinematic = 0 ;
	str				filename;

	filename  = "cins/";
	filename += cinematicName ;
	filename += ".dfscript";

	cinematic = new Cinematic ( filename );
	if ( !cinematic->load() )
	{
		return false ;
	}

	_cinematicList.AddObject(cinematic);
	_cinematic = cinematic ; // current cinematic gets set

	return true ;
}

//===============================================================
// Name:		debugCinematics
// Class:		CinematicArmature
//
// Description: Toggles debugging info on cinematics
// 
// Parameters:	Event * -- not used
//
// Returns:		None
// 
//===============================================================
void CinematicArmature::debugCinematics( Event * )
{
	_debug = !_debug ;
}


//===============================================================
// Name:		createCinematic
// Class:		CinematicArmature
//
// Description: Creates a new cinematic and returns it.  The cinematic
//				created is loaded from the .cin file with the same
//				name.
// 
// Parameters:	const str &cinematicName
//
// Returns:		Cinematic* -- the Cinematic created.  If the
//							  cinematic isn't found, returns 0.
// 
//===============================================================
Cinematic* CinematicArmature::createCinematic( const str &cinematicName )
{
	if ( loadCinematic( cinematicName ) )
	{
		return _cinematic ;
	}

	return 0;
}



//---------------------------------------------------------------
//             C I N E M A T I C   A C T O R
//---------------------------------------------------------------
CLASS_DECLARATION( Listener, CinematicActor, NULL )
{
	{ &EV_Actor_ControlLost,				&CinematicActor::actorControlLostEvent		},
	{ &EV_Actor_BehaviorFinished,			&CinematicActor::actorBehaviorFinishedEvent	},

	{ NULL, NULL }
};


//===============================================================
// Name:		CinematicActor
// Class:		CinematicActor
//
// Description: Constructor
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
CinematicActor::CinematicActor( void ) :	
	_name(""),
	_tiki(""),
	_anim(""),
	_moveAnim("walk"),
	_origin(0.0f, 0.0f, 0.0f),
	_actor( 0 ),
	_yaw( 0.0f ),
	_snapToSpot( false ),
	_ignorePain( true ),
	_ignoreSight( true ),
	_ignoreSound( true ),
	_isAtSpot( false ),
	_isAnimDone( false ),
	_hasActorControl( false ),
	_rootActor( false ),
	_removeAfter( false ),
	_afterBehavior( CINEMATIC_ACTOR_AFTER_BEHAVIOR_LEAVE_WITH_AI ),
	_state( CINEMATIC_ACTOR_STATE_INACTIVE )
{
}


//===============================================================
// Name:		reset
// Class:		CinematicActor
//
// Description: Resets the internal state of the actor to what it
//				is before a cinematic begins.  Useful for ensuring
//				that the cinematic can be replayed correctly.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::reset( void )
{
	_state				= CINEMATIC_ACTOR_STATE_INACTIVE ;
	_hasActorControl	= false ;
	_isAtSpot			= false ;
	_isAnimDone			= false ;
}

//===============================================================
// Name:		setAnim
// Class:		CinematicActor
//
// Description: Sets the animation for this actor. Also caches
//				the animation.
// 
// Parameters:	const str& -- the animation name.
//
// Returns:		None
// 
//===============================================================
void CinematicActor::setAnim( const str &anim )
{
	_anim = anim ;
	CacheResource( _anim );
}

//===============================================================
// Name:		setAfterBehavior
// Class:		CinematicActor
//
// Description: Sets the behavior enumeration from the specified
//				string for the actor.  The after behavior controls
//				what the actor does after the cinematic completes.
// 
// Parameters:	const str& -- string description of after behaviors.
//
// Returns:		None
// 
//===============================================================
void CinematicActor::setAfterBehavior( const str &actorBehaviorName )
{
	if ( actorBehaviorName == "REMOVE" )
	{
		_afterBehavior	= CINEMATIC_ACTOR_AFTER_BEHAVIOR_REMOVE_FROM_GAME ;
		_removeAfter	= true ;
	}
	else if ( actorBehaviorName == "LEAVE" || actorBehaviorName == "AI" ) // for legacy reasons, leave means leave with ai
	{
		_afterBehavior	= CINEMATIC_ACTOR_AFTER_BEHAVIOR_LEAVE_WITH_AI ;
	}
	else if ( actorBehaviorName == "NOAI" )
	{
		_afterBehavior = CINEMATIC_ACTOR_AFTER_BEHAVIOR_LEAVE_NO_AI ;
	}
	else if ( actorBehaviorName == "FREEZE" )
	{
		_afterBehavior = CINEMATIC_ACTOR_AFTER_BEHAVIOR_LEAVE_FREEZE ;
	}
	else if ( actorBehaviorName == "KILL" )
	{
		_afterBehavior = CINEMATIC_ACTOR_AFTER_BEHAVIOR_KILL ;
	}
	else // for legacy reasons default is to kill them.
	{
		_afterBehavior = CINEMATIC_ACTOR_AFTER_BEHAVIOR_KILL ;
	}
}




//===============================================================
// Name:		handleControlLostEvent
// Class:		CinematicActor
//
// Description: Handles the EV_Actor_ControlLost event.  
//				This disables the control flag.
// 
// Parameters:	Event* -- the event caught
//
// Returns:		None
// 
//===============================================================
void CinematicActor::actorControlLostEvent( Event * )
{
	_hasActorControl = false ;
}


//===============================================================
// Name:		actorBehaviorFinishedEvent
// Class:		CinematicActor
//
// Description: Handles the EV_Actor_BehaviorFinished event.
//				Snaps the actor to the final origin.
// 
// Parameters:	Event* -- the event that triggered this function.
//
// Returns:		None
// 
//===============================================================
void CinematicActor::actorBehaviorFinishedEvent( Event * )
{
	assert( _actor );

	switch ( _state )
	{
		case CINEMATIC_ACTOR_STATE_MOVING:
			_actor->setOrigin( _origin );
			_turnActor( true );
			break ;
		case CINEMATIC_ACTOR_STATE_TURNING:
			_isAtSpot = true ;
			_state = CINEMATIC_ACTOR_STATE_PLAYING ;
			break ;
		case CINEMATIC_ACTOR_STATE_PLAYING:
			_isAnimDone = true ;
			_state = CINEMATIC_ACTOR_STATE_FINISHED ;
			break ;
		default:
			// if its not one of the above, probably something
			// has gone terribly wrong (actor killed) and we need
			// to mark this CinematicActor as no longer available.
			break ;
	}
}


//===============================================================
// Name:		turnActor
// Class:		CinematicActor
//
// Description: Turns the actor to face the starting orientation.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::_turnActor( bool useAnims )
{
	assert( _actor );

	Event *ev = new Event( EV_Actor_TurnTo );
	ev->AddFloat( _yaw );
	ev->AddInteger( useAnims );
	_actor->PostEvent( ev, 0.0f );
	_state = CINEMATIC_ACTOR_STATE_TURNING ;
}	


//===============================================================
// Name:		locateActor
// Class:		CinematicActor
//
// Description: Locates or spawns the real actor.  If the actor
//				is not already around, spawns a new one.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::_locateActor( void )
{
	if ( !_alwaysSpawn )
	{
		if ( _actor ) return ;
		_actor = Actor::FindActorByName( _name );
	}
	else
	{
		_actor = 0 ;
	}

	if ( !_actor || _actor->checkActorDead() )
	{
		_spawn();
		_isAtSpot = true ;
	}

	assert( _actor );
	if ( !_actor)
	{
		gi.Error( ERR_DROP, "Unable to locate or spawn cinematic actor %s\n", _name.c_str() );
	}
}



//===============================================================
// Name:		takeControlOfActor
// Class:		CinematicActor
//
// Description: Takes control of the actor.  Turns off AI.  Sets
//				the stimuli the actor responds to.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::takeControlOfActor( const Vector &origin, float yaw )
{
	Event	*ev = 0 ;

	_origin = origin + _originOffset ;
	_yaw	= yaw + _yawOffset ;

	_locateActor();
	_actor->TurnAIOff();
	_actor->RequestControl( this, Actor::ACTOR_CONTROL_LOCKED );

	ev = new Event( EV_Actor_RespondTo );
	ev->AddString( "pain" );
	ev->AddInteger( doesIgnorePain() ? 0 : 1 );
	_actor->ProcessEvent( ev );

	ev = new Event( EV_Actor_PermanentlyRespondTo );
	ev->AddString( "pain" );
	ev->AddInteger( doesIgnorePain() ? 0 : 1 );
	_actor->ProcessEvent( ev );

	ev = new Event( EV_Actor_RespondTo );
	ev->AddString( "sight" );
	ev->AddInteger( doesIgnoreSight() ? 0 : 1 );
	_actor->ProcessEvent( ev );

	ev = new Event( EV_Actor_PermanentlyRespondTo );
	ev->AddString( "sight" );
	ev->AddInteger( doesIgnoreSight() ? 0 : 1 );
	_actor->ProcessEvent( ev );

	ev = new Event( EV_Actor_RespondTo );
	ev->AddString( "sound" );
	ev->AddInteger( doesIgnoreSound() ? 0 : 1 );
	_actor->ProcessEvent( ev );

	ev = new Event( EV_Actor_PermanentlyRespondTo );
	ev->AddString( "sound" );
	ev->AddInteger( doesIgnoreSound() ? 0 : 1 );
	_actor->ProcessEvent( ev );

	_actor->edict->svflags |= SVF_BROADCAST;
}


//===============================================================
// Name:		releaseControlOfActor
// Class:		CinematicActor
//
// Description: Releases control of the actor and turns AI
//				back on.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::releaseControlOfActor( void )
{
	assert( _actor );
	Event *ev = 0 ;

	_actor->ReleaseControl( this );

	_actor->edict->svflags &= ~SVF_BROADCAST;

	switch ( _afterBehavior )
	{
		case CINEMATIC_ACTOR_AFTER_BEHAVIOR_REMOVE_FROM_GAME:
			_actor->ProcessEvent( EV_Remove );
			_actor = 0 ;
			break ;

		case CINEMATIC_ACTOR_AFTER_BEHAVIOR_LEAVE_FREEZE:
			ev = new Event( EV_Actor_SetStickToGround );
			ev->AddInteger( 1 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetSimplifiedThink ) ;
			ev->AddInteger( 0 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetUseGravity );
			ev->AddInteger( 1 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetMovementMode );
			ev->AddString( "normal" );
			_actor->ProcessEvent( ev );

			// This little magic freeze the current animation on the
			// last frame of the cinematic anim.  This is intended
			// for cinematics which need to appear to pause at
			// the end (like for a dialog choice).

			if ( _actor->edict->s.torso_anim & ANIM_BLEND )
				_actor->animate->StopAnimatingAtEnd( torso );
			
			if ( _actor->edict->s.anim & ANIM_BLEND )
				_actor->animate->StopAnimatingAtEnd( legs );

			break ;

		case CINEMATIC_ACTOR_AFTER_BEHAVIOR_LEAVE_NO_AI:
			ev = new Event( EV_Actor_SetStickToGround );
			ev->AddInteger( 1 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetSimplifiedThink ) ;
			ev->AddInteger( 0 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetUseGravity );
			ev->AddInteger( 1 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetMovementMode );
			ev->AddString( "normal" );
			_actor->ProcessEvent( ev );
			break ;

		case CINEMATIC_ACTOR_AFTER_BEHAVIOR_LEAVE_WITH_AI:
			ev = new Event( EV_Actor_SetStickToGround );
			ev->AddInteger( 1 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetSimplifiedThink ) ;
			ev->AddInteger( 0 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetUseGravity );
			ev->AddInteger( 1 );
			_actor->ProcessEvent( ev );

			ev = new Event( EV_Actor_SetMovementMode );
			ev->AddString( "normal" );
			_actor->ProcessEvent( ev );

			_actor->TurnAIOn();
			break ;

		case CINEMATIC_ACTOR_AFTER_BEHAVIOR_KILL:
			_actor->ProcessEvent( EV_Actor_Dead );
			_actor = 0 ;
			break ;

		default:
			break ;
	}
}



//===============================================================
// Name:		getToPosition
// Class:		CinematicActor
//
// Description: Moves a cinematic actor to their starting spot
//				for a cinematic.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::getToPosition( void )
{
	if ( !doesSnapToSpot() && !isAtSpot() )
	{
		// Move to our starting spot
		Event *ev = new Event( EV_Actor_WalkTo );
		ev->AddVector( _origin );
		ev->AddString( _moveAnim );
		_actor->PostEvent( ev, 0.1f );
		_state = CINEMATIC_ACTOR_STATE_MOVING ;
	}
	else if ( !isAtSpot() )
	{
		_actor->setOrigin( _origin );
		_actor->NoLerpThisFrame();
		_turnActor( !doesSnapToSpot() );
	}
	else
	{
		_turnActor( !doesSnapToSpot() );
	}
}



//===============================================================
// Name:		spawn
// Class:		CinematicActor
//
// Description: Spawns an actor with the specified tiki.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::_spawn( void )
{
	ClassDef	*cls;
	Event		*ev;
	SpawnArgs	 args;

	if ( !strstr( _tiki.c_str(), ".tik" ) )
	{
		_tiki += ".tik";
	}

	args.setArg( "model", _tiki.c_str() );
	cls = args.getClassDef();

	if ( !cls || !checkInheritance( &Actor::ClassInfo, cls ) )
	{
		gi.Error(ERR_DROP, "%s is not a valid Actor", _tiki.c_str() );
		return;
	}

	_actor = ( Actor* )cls->newInstance();

	ev = new Event( EV_Model );
	ev->AddString( _tiki.c_str() );
	_actor->ProcessEvent( ev ); //, EV_SPAWNARG );

	ev = new Event( EV_SetOrigin );
	ev->AddVector( _origin );
	_actor->ProcessEvent( ev ); //, EV_SPAWNARG );

	ev = new Event( EV_SetAngles );
	ev->AddVector( Vector( 0.0f, _yaw, 0.0f ) );
	_actor->ProcessEvent( ev ); //, EV_SPAWNARG );

	ev = new Event( EV_Actor_SetUseGravity );
	ev->AddInteger( 0 );
	_actor->ProcessEvent( ev );

	_actor->SetTargetName( _name.c_str() );
}



//===============================================================
// Name:		playAnimation
// Class:		CinematicActor
//
// Description: Kicks off this actor's cinematic animation as
//				specified in the cinematic file.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::playAnimation( void )
{
	Event *ev ;
	_actor->velocity = Vector::Identity();

	ev = new Event( EV_Actor_SetUseGravity );
	ev->AddInteger( 0 );
	_actor->ProcessEvent( ev );


	ev = new Event( EV_Actor_SetSimplifiedThink ) ;
	ev->AddInteger( 1 );
	_actor->ProcessEvent( ev );

	ev = new Event( EV_Actor_SetStickToGround );
	ev->AddInteger( 0 );
	_actor->ProcessEvent( ev );

	ev = new Event( EV_Actor_SetMovementMode );
	ev->AddString( "anim" );
	_actor->ProcessEvent( ev );

	ev = new Event( EV_Actor_Anim );
	ev->AddString( _anim );
	_actor->ProcessEvent( ev );
}


//===============================================================
// Name:		debug
// Class:		CinematicActor
//
// Description: Draws a debug box around the actor's origin.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicActor::debug( void )
{
	G_DrawXYBox( _origin, 8.0f, 0.8f, 0.6f, 0.3f, 1.0f );
}


//===============================================================
// Name:		parse
// Class:		CinematicActor
//
// Description: Parses the data for an actor out of the specified
//				Cinematic file.
// 
// Parameters:	Script& -- the cinematic file being parsed.  We
//						   depend on being at the start of the
//						   actor data (after the opening).
//
// Returns:		bool -- true upon success
// 
//===============================================================
bool CinematicActor::parse( Script &cinematicFile )
{
	const char *token = cinematicFile.GetToken( false );
	Vector		origin;

	while ( token )
	{
		if ( stricmp( token, "name" )==0 )
		{
			setName( cinematicFile.GetString( false ) );
		}
		else if ( stricmp( token, "tiki" )==0 )
		{
			setTiki( cinematicFile.GetString( false ) );
		}
		else if ( stricmp( token, "anim" )==0 )
		{
			setAnim( cinematicFile.GetString( false ) );
		}
		else if ( stricmp( token, "origin")==0 )
		{
			setOriginOffset( cinematicFile.GetVector( false ) );
		}
		else if ( stricmp( token, "yaw" )==0 )
		{
			setYawOffset( cinematicFile.GetFloat( false ) );
		}
		else if ( stricmp( token, "moveanim" )==0 )
		{
			setMoveAnim( cinematicFile.GetString( false ) );
		}
		else if ( stricmp( token, "snap" )==0 )
		{
			setSnapToSpot( cinematicFile.GetBoolean( false ) ? true : false );
		}
		else if ( stricmp( token, "nopain" )==0 )
		{
			setIgnorePain( cinematicFile.GetBoolean( false ) ? true : false );
		}
		else if ( stricmp( token, "nosight")==0 )
		{
			setIgnoreSight( cinematicFile.GetBoolean( false ) ? true : false );
		}
		else if ( stricmp( token, "nosound")== 0 )
		{
			setIgnoreSound( cinematicFile.GetBoolean( false ) ? true : false );
		}
		else if ( stricmp( token, "removeAfter") == 0 )
		{
			setRemoveAfter( cinematicFile.GetBoolean( false ) ? true : false );
		}
		else if ( stricmp( token, "rootActor" ) == 0 )
		{
			setRootActor( cinematicFile.GetBoolean( false ) ? true : false );
		}
		else if ( stricmp( token, "afterBehavior") == 0 )
		{
			setAfterBehavior( cinematicFile.GetToken( false ) );
		}
		else if ( stricmp( token, "alwaysSpawn" ) == 0 )
		{
			setAlwaysSpawn( cinematicFile.GetBoolean( false ) ? true : false );
		}
		else if (stricmp( token, "}")==0 )
		{
			break ;
		}

		token = cinematicFile.GetToken( true );
	}

	return true ;
}



//---------------------------------------------------------------
//             C I N E M A T I C   C A M E R A
//---------------------------------------------------------------
Event EV_CinematicCamera_StopPlaying
(
	"cinematicCameraStopPlaying",
	EV_CODEONLY,
	NULL,
	NULL,
	"Stops a cinematic camera."
);


CLASS_DECLARATION( Listener, CinematicCamera, NULL )
{
	{ &EV_CinematicCamera_StopPlaying,		&CinematicCamera::_handleStopPlayingEvent },

	{ NULL, NULL }
};


//===============================================================
// Name:		CinematicCamera
// Class:		CinematicCamera
//
// Description: Constructor
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
CinematicCamera::CinematicCamera( void ) :
	_moveType( CAMERA_MOVE_TYPE_FOLLOW_ANIM ),
	_lookType( CAMERA_LOOK_TYPE_WATCH_ANIM ),
	_camera( 0 ),
	_originOffset( 0.0f, 0.0f, 0.0f ),
	_yawOffset( 0.0f ),
	_playing( false ),
	_selfRemoving( true ),
	_name( "" ),
	_camFile( "" ),
	_moveActor( "" ),
	_lookActor( "" )
{
}

//===============================================================
// Name:		setMoveType
// Class:		CinematicCamera
//
// Description: Sets the movement type of a cinematic camera.
//				Sets it by string value.  The movement type
//				determines how this camera moves during the 
//				cinematic.
// 
// Parameters:	const str& -- the string version of a movement type.
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::setMoveType( const str &moveType )
{
	if ( moveType == "STATIC" )
	{
		_moveType = CAMERA_MOVE_TYPE_STATIC ;
	}
	else if ( moveType == "ANIM" )
	{
		_moveType = CAMERA_MOVE_TYPE_FOLLOW_ANIM ;
	}
	else if ( moveType == "PLAYER" )
	{
		_moveType = CAMERA_MOVE_TYPE_FOLLOW_PLAYER ;
	}
	else if ( moveType == "ACTOR" )
	{
		_moveType = CAMERA_MOVE_TYPE_FOLLOW_ACTOR ;
	}
}


//===============================================================
// Name:		setLookType
// Class:		CinematicCamera
//
// Description: Sets the look type of a cinematic camera.
//				Sets it by string value.  The look type
//				determines how this camera watches during the 
//				cinematic.
// 
// Parameters:	const str& -- the string version of a look type.
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::setLookType( const str &lookType )
{
	if ( lookType == "ANIM" )
	{
		_lookType = CAMERA_LOOK_TYPE_WATCH_ANIM ;
	}
	else if ( lookType == "PLAYER" )
	{
		_lookType = CAMERA_LOOK_TYPE_WATCH_PLAYER ;
	}
	else if ( lookType == "ACTOR" )
	{
		_lookType = CAMERA_LOOK_TYPE_WATCH_ACTOR ;
	}
}



//===============================================================
// Name:		startMoving
// Class:		CinematicCamera
//
// Description: Starts the camera moving along its path
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::start( void )
{
	_playing = true ;
	_camera->PostEvent( EV_Camera_CameraThink, FRAMETIME );
}


//===============================================================
// Name:		cut
// Class:		CinematicCamera
//
// Description: Cues this camera for playing.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::cut( void )
{
	_camera->Cut( NULL );
	SetCamera( _camera, 0.0f ); // switch time
}


//===============================================================
// Name:		reset
// Class:		CinematicCamera
//
// Description: Resets the internal state of the camera back to
//				the start.  Currently this doesn't do much.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::reset( void )
{
	_playing = false ;
}



//===============================================================
// Name:		takeControlOfCamera
// Class:		CinematicCamera
//
// Description: Takes control of the camera.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::takeControlOfCamera( const Vector &origin, float yaw )
{
	_locateCamera();
	_camera->SetPlaybackOffsets( _yawOffset + yaw, _originOffset + origin );
}

//===============================================================
// Name:		releaseControlOfCamera
// Class:		CinematicCamera
//
// Description: Release the camera
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::releaseControlOfCamera( void )
{
	if ( !_camera) return ;

	CancelPendingEvents();
	if ( isSelfRemoving() )
	{
		_camera->PostEvent( EV_Remove, 0.0f );
	}
	_camera = 0 ;
	_playing = 0 ;
}


//===============================================================
// Name:		_locateCamera
// Class:		CinematicCamera
//
// Description: Locates or spawns the real camera.  If the camera
//				is not already around, spawns a new one.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::_locateCamera( void )
{
	if ( _camera ) return ;

	if ( !_camera )
	{
		_spawn();
	}

	return ;
}


//===============================================================
// Name:		_spawn
// Class:		CinematicCamera
//
// Description: Spawns a camera with the specified tiki.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::_spawn( void )
{
	_camera = new Camera ;
	assert( _camera );
        
	str cameraName( _name );
	cameraName += "Camera" ;

	_camera->SetTargetName( cameraName.c_str() );
    _camera->ProcessPendingEvents();
	if ( _moveType == CAMERA_MOVE_TYPE_FOLLOW_ANIM )
	{
		Event *event = new Event( EV_Camera_LoadKFC );
		event->AddString( _camFile );
		_camera->ProcessEvent( event );

		float pathLengthInSeconds = _camera->GetPathLengthInSeconds();
		event = new Event( EV_CinematicCamera_StopPlaying );
		PostEvent( event, pathLengthInSeconds );
	}
}


//===============================================================
// Name:		_handleStopPlayingEvent
// Class:		CinematicCamera
//
// Description: Handles the stop playing event.  This event tells
//				the camara that it is done playing its cinematic
//				sequence.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCamera::_handleStopPlayingEvent( Event * )
{
	_playing = false ;
}



//===============================================================
// Name:		parse
// Class:		CinematicCamera
//
// Description: Parses the data for a camera out of the specified
//				Cinematic file.
// 
// Parameters:	Script& -- the cinematic file being parsed.  We
//						   depend on being at the start of the
//						   camera data (after the opening).
//
// Returns:		bool -- true upon success
// 
//===============================================================
bool CinematicCamera::parse( Script &cinematicFile )
{
	const char *token = cinematicFile.GetToken( false );

	while ( token )
	{
		if ( stricmp( token, "name" )==0 )
		{
			token = cinematicFile.GetString( false );
			setName( token );
		}
		else if ( stricmp( token, "camfile" )==0 )
		{
			token = cinematicFile.GetString( false );
			setCamFile( token );
		}
		else if ( stricmp( token, "movetype" ) == 0 )
		{
			token = cinematicFile.GetString( false );
			setMoveType( token );
		}
		else if ( stricmp( token, "looktype" ) == 0 )
		{
			token = cinematicFile.GetString( false );
			setLookType( token );
		}
		else if ( stricmp( token, "moveactor" ) == 0 )
		{
			token = cinematicFile.GetString( false );
			setMoveActor( token );
		}
		else if ( stricmp( token, "lookactor" ) == 0 )
		{
			token = cinematicFile.GetString( false );
			setLookActor( token );
		}
		else if ( stricmp( token, "origin" ) == 0 )
		{
			setOriginOffset( cinematicFile.GetVector( false ) );
		}
		else if ( stricmp( token, "yaw" ) == 0 )
		{
			setYawOffset( cinematicFile.GetFloat( false ) ) ;
		}
		else if ( stricmp( token, "selfRemoving" ) == 0 )
		{
			setSelfRemovingFlag( cinematicFile.GetBoolean( false ) ? true : false );
		}
		else if (stricmp( token, "}")==0 )
		{
			break ;
		}

		token = cinematicFile.GetToken( true );
	}

	return true ;
}



//---------------------------------------------------------------
//             C I N E M A T I C   C U T
//---------------------------------------------------------------
Event EV_CinematicCut_FadeOut
(
	"cinematiccutfadeout",
	EV_CODEONLY,
	"",
	"",
	"Fades out leading to a cinematic camera cut."
);
Event EV_CinematicCut_Cut
(
	"cinematiccut",
	EV_CODEONLY,
	"",
	"",
	"Makes a cinematic camera cut."
);

CLASS_DECLARATION( Listener, CinematicCut, NULL )
{
	{ &EV_CinematicCut_FadeOut,			&CinematicCut::_handleFadeOutEvent },
	{ &EV_CinematicCut_Cut,				&CinematicCut::_handleCutEvent },

	{ NULL, NULL }
};


//===============================================================
// Name:		CinematicCut
// Class:		CinematicCut
//
// Description: Constructor
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
CinematicCut::CinematicCut( void ) :
	_cinematicCamera( 0 ),
	_frame( 0 ),
	_fadeOut( 0 ),
	_fadeIn( 0 ),
	_cameraName( "" )
{
}



//===============================================================
// Name:		cut
// Class:		CinematicCut
//
// Description: Invokes this camera cut
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCut::postEvents( void )
{
	Event	*ev = 0 ;
	
	if ( _fadeOut )
	{
		ev = new Event( EV_CinematicCut_FadeOut );
		int	fadeOutFrame = _frame - _fadeOut ;
		PostEvent( ev, fadeOutFrame * 0.05 );
	}

	ev = new Event( EV_CinematicCut_Cut );
	PostEvent( ev, _frame * 0.05 );
}



//===============================================================
// Name:		stop
// Class:		CinematicCut
//
// Description: Cancels all outstanding events.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicCut::stop( void )
{
	CancelPendingEvents();
}



//===============================================================
// Name:		parse
// Class:		CinematicCut
//
// Description: Parses the data for a cut out of the specified
//				Cinematic file.
// 
// Parameters:	Script& -- the cinematic file being parsed.  We
//						   depend on being at the start of the
//						   cut block (after the opening).
//
// Returns:		bool -- true upon success
// 
//===============================================================
bool CinematicCut::parse( Script &cinematicFile )
{
	const char *token	= cinematicFile.GetToken( false );
	bool		lerp	= false ;
	int			value	= 0 ;

	while ( token )
	{
		if ( stricmp( token, "toCamera" )==0 )
		{
			token = cinematicFile.GetString( false );
			setCameraName( token );
		}
		else if ( stricmp( token, "fadeOut" )==0 )
		{
			value = cinematicFile.GetInteger( false );
			setFadeOut( value );
		}
		else if ( stricmp( token, "fadeIn" ) == 0 )
		{
			value = cinematicFile.GetInteger( false );
			setFadeIn( value );
		}
		else if ( stricmp( token, "frame" ) == 0 )
		{
			value = cinematicFile.GetInteger( false );
			setFrame( value );
		}
		else if ( stricmp( token, "lerp" ) == 0 )
		{
			lerp = cinematicFile.GetBoolean( false ) ?  true : false ;
			setLerpFlag( lerp );
		}
		else if (stricmp( token, "}")==0 )
		{
			break ;
		}

		token = cinematicFile.GetToken( true );
	}

	return true ;
}


//---------------------------------------------------------------
//          P R O T E C T E D   M E T H O D S 
//---------------------------------------------------------------


//===============================================================
// Name:		handleFadeOutEvent
// Class:		CinematicCut
//
// Description: Handles the EV_CinematicCut_FadeOut event.  This
//				triggers the fade out on the current camera, leading
//				up to this camera cut.
// 
// Parameters:	Event* -- the event that triggered this call.
//
// Returns:		
// 
//===============================================================
void CinematicCut::_handleFadeOutEvent( Event * )
{
	level.m_fade_color		= Vector( 0.0f, 0.0f, 0.0f );
	level.m_fade_time_start	= _fadeOut * 0.05 ;
	level.m_fade_time		= _fadeOut * 0.05 ;
	level.m_fade_alpha      = 1.0f ;
	level.m_fade_type       = fadeout;
	level.m_fade_style      = alphablend;
}


//===============================================================
// Name:		handleCutEvent
// Class:		CinematicCut
//
// Description: Handles the EV_CinematicCut_Cut event.  This
//				triggers the actual camera cut, plus does the
//				fade in if any specified.
// 
// Parameters:	Event* -- the event that triggered this call.
//
// Returns:		None
// 
//===============================================================
void CinematicCut::_handleCutEvent( Event * )
{
	if ( _cinematicCamera )
	{
		_cinematicCamera->cut();
	}
	else
	{
		SetCamera( NULL, 0.0f );
	}

	if ( _fadeIn )
	{
		level.m_fade_color		= Vector( 0.0f, 0.0f, 0.0f );
		level.m_fade_time_start	= _fadeIn * 0.05 ;
		level.m_fade_time		= _fadeIn * 0.05 ;
		level.m_fade_alpha      = 1.0f ;
		level.m_fade_type       = fadein ;
		level.m_fade_style      = alphablend ;
	}
}



//---------------------------------------------------------------
//             C I N E M A T I C   O R I G I N
//---------------------------------------------------------------
CLASS_DECLARATION( Listener, CinematicOrigin, NULL )
{
	{ NULL, NULL }
};


//===============================================================
// Name:		CinematicOrigin
// Class:		CinematicOrigin
//
// Description: Constructor
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
CinematicOrigin::CinematicOrigin( void ) :
	_origin( 0.0f, 0.0f, 0.0f ),
	_name( "" ),
	_yaw( 0.0f )
{
}


//===============================================================
// Name:		debug
// Class:		CinematicOrigin
//
// Description: Draws a debug box around this origin.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void CinematicOrigin::debug( void )
{
	G_DrawXYBox( _origin, 8.0f, 0.8f, 0.6f, 0.8f, 1.0f );
}



//===============================================================
// Name:		parse
// Class:		CinematicOrigin
//
// Description: Parses the data for an origin out of the specified
//				Cinematic file.
// 
// Parameters:	Script& -- the cinematic file being parsed.  We
//						   depend on being at the start of the
//						   origin block (after the opening).
//
// Returns:		bool -- true upon success
// 
//===============================================================
bool CinematicOrigin::parse( Script &cinematicFile )
{
	const char *token	= cinematicFile.GetToken( false );

	while ( token )
	{
		if ( stricmp( token, "name" )==0 )
		{
			setName( cinematicFile.GetString( false ) );
		}
		else if ( stricmp( token, "origin" )==0 )
		{
			setOrigin( cinematicFile.GetVector( false ) );
		}
		else if ( stricmp( token, "yaw" ) == 0 )
		{
			setYaw( cinematicFile.GetFloat( false ) );
		}
		else if (stricmp( token, "}")==0 )
		{
			break ;
		}

		token = cinematicFile.GetToken( true );
	}

	return true ;
}


//-----------------------------------------------------------
//                C I N E M A T I C
//-----------------------------------------------------------
