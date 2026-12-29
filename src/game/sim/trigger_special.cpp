// GAME-11: Decomposed from trigger.cpp
#include "_pch_cpp.h"
#include "entity.h"
#include "trigger.h"
#include "scriptmaster.h"
#include "worldspawn.h"
#include "misc.h"
#include "specialfx.h"
#include "sentient.h"
#include "item.h"
#include "player.h"
#include "camera.h"
#include "actor.h"
#include "sim_utils.h"
#include "weaputils.h"
#include "gameplaymanager.h"
#include "spawners.h"

#define VISIBLE             1
#define TRIGGER_PLAYERS     4
#define TRIGGER_MONSTERS    8
#define TRIGGER_PROJECTILES 16
#define TRIGGER_SCRIPTSLAVE 32

Event EV_TriggerExit_TurnExitOff
(
	"_turnexitoff",
	EV_CODEONLY,
	NULL,
	NULL,
	"Internal event that turns the exit sign off."
);

CLASS_DECLARATION( Trigger, TriggerExit, "trigger_exit" )
{
	{ &EV_Trigger_Effect,					&TriggerExit::DisplayExitSign },
	{ &EV_TriggerExit_TurnExitOff,			&TriggerExit::TurnExitSignOff },

	{ NULL, NULL }
};

TriggerExit::TriggerExit()
{
	wait = 1;
	respondto = TRIGGER_PLAYERS;
}

void TriggerExit::TurnExitSignOff( Event * )
{
	level.near_exit = false;
}

void TriggerExit::DisplayExitSign( Event * )
{
	level.near_exit = true;
	
	CancelEventsOfType( EV_TriggerExit_TurnExitOff );
	PostEvent( EV_TriggerExit_TurnExitOff, 1.1f );
}

/*****************************************************************************/
/*QUAKED trigger_worktrigger (1 0 0) ?

Trigger will be used to tell the AI how to do "work".  When the AI activates
trigger, the thread you specifiy will execute.  The AI will also play the 
Animation you set in the trigger.

"triggerable" turn trigger on
"nottriggerable" turn trigger off
"setworkanim" Sets the animation the Actor will use when "working"

******************************************************************************/

Event EV_TriggerSetWorkAnimation
(
	"setworkanim",
	EV_SCRIPTONLY,
	"s",
	"work_anim",
	"Tells the actor to play this specified animation when using the trigger"
);
Event EV_TriggerSetWorkTime
(
	"setworktime",
	EV_SCRIPTONLY,
	"f",
	"work_time",
	"sets how long to work at node ( -1 ) is infinite"
);
Event EV_TriggerAddWorker
(
	"addworker",
	EV_SCRIPTONLY,
	"s",
	"worker_name",
	"adds a valid worker to the trigger"
);

CLASS_DECLARATION( Trigger, WorkTrigger, "trigger_worktrigger" )
{
	{ &EV_Use,									&WorkTrigger::TriggerStuff },
	{ &EV_TriggerSetWorkAnimation,				&WorkTrigger::SetAnimation },
	{ &EV_TriggerSetWorkTime,					&WorkTrigger::SetTime      },
	{ &EV_TriggerAddWorker,						&WorkTrigger::AddWorker    },

	{ NULL, NULL }
};

WorkTrigger::WorkTrigger()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	_time = 0.0f;
	_reserved = false;
	_currentEnt = 0;
	
	respondto = spawnflags ^ ( TRIGGER_MONSTERS );
}

void WorkTrigger::SetAnimation( Event *ev )
{
	_animation = ev->GetString( 1 );
}

str WorkTrigger::GetAnimation()
{
	return _animation;
}

void WorkTrigger::SetTime( Event *ev )
{
	_time = ev->GetFloat( 1 );
}

float WorkTrigger::GetTime()
{
	return _time;
}

void WorkTrigger::AddWorker( Event *ev )
{
	str workerName;
	str name;
	
	workerName = ev->GetString( 1 );
	
	for ( int i = 1 ; i <= _allowedWorkers.NumObjects() ; i++ )
	{
		name = _allowedWorkers.ObjectAt( i );
		if ( !Q_stricmp( name.c_str() , workerName.c_str() ) )
			return;
	}
	
	_allowedWorkers.AddObject( workerName );
}

qboolean WorkTrigger::isAllowedToWork( const str &name , int entNum )
{
	str workerName;
	
	if ( _reserved && entNum != _currentEnt )
		return false;
	
	if ( _allowedWorkers.NumObjects() < 1 )
		return true;
	
	
	for ( int i = 1 ; i <= _allowedWorkers.NumObjects() ; i++ )
	{
		workerName = _allowedWorkers.ObjectAt( i );
		if ( !Q_stricmp( name.c_str() , workerName.c_str() ) )
			return true;
	}
	
	return false;
}

qboolean WorkTrigger::isReserved()
{
	return _reserved;
}

void WorkTrigger::Reserve(int entNum)
{
	_reserved = true;
	_currentEnt = entNum;
}

void WorkTrigger::Release()
{
	_reserved = false;
	_currentEnt = 0;
}

/*****************************************************************************/
/*QUAKED trigger_levelinteraction (1 0 0) ?

Trigger that will be damaged by the AI to fire off a "level_interaction" thread
for example, a boss that shoots crates and knocks them over onto players

"triggerable" turn trigger on
"nottriggerable" turn trigger off
"health" should be set so that the trigger can take damage

******************************************************************************/
CLASS_DECLARATION( Trigger, LevelInteractionTrigger, "trigger_levelinteraction" )
{
	{ NULL, NULL }
};

LevelInteractionTrigger::LevelInteractionTrigger()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	respondto = spawnflags ^ ( TRIGGER_MONSTERS | TRIGGER_PROJECTILES );
}

qboolean LevelInteractionTrigger::respondTo( Entity *other )
{
	if (other->isClient()) return false;
	if (other->isSubclassOf( Actor)) return true;
	
	if (other->isSubclassOf( Projectile ) )
	{
		Projectile* proj = (Projectile*)other;
		Entity* ent = G_GetEntity(proj->owner);
		
		if (ent->isSubclassOf( Actor ) ) return true;		  
		
	}
	
	return false;
}

/*****************************************************************************/
/*QUAKED trigger_groupevent (1 0 0) ? x x NOT_PLAYERS MONSTERS PROJECTILES

Variable sized repeatable trigger.  Must be targeted at one or more entities.

If "health" is set, the trigger must be killed to activate each time.
If "delay" is set, the trigger waits some time after activating before firing.

"thread" name of thread to trigger.  This can be in a different script file as well\
by using the '::' notation.

if "angle" is set, the trigger will only fire when someone is facing the
direction of the angle.
"cone" the cone in which a directed trigger can be triggered (default 60 degrees)

"wait" : Seconds between triggerings. (.2 default)
"cnt" how many times it can be triggered (infinite default)

"triggerable" turn trigger on
"nottriggerable" turn trigger off

"setpassevent" Sets the event you wish to pass to the group.  
"setgroupnumber" Sets the number of the group you wish to pass the event to.

If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)

set "message" to text string

******************************************************************************/

CLASS_DECLARATION( Trigger, TriggerGroupEvent, "trigger_groupevent" )
{
	{ &EV_Trigger_SetPassEvent,					&TriggerGroupEvent::SetPassEvent   },
	{ &EV_Trigger_SetGroupNumber,				&TriggerGroupEvent::SetGroupNumber },
	{ &EV_Trigger_ActivateTargets,				&TriggerGroupEvent::PassEvent      },      
	{ &EV_Activate,								&TriggerGroupEvent::TriggerStuff   },

	{ NULL, NULL }
};

TriggerGroupEvent::TriggerGroupEvent()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	groupNumber = 0;
	respondto = spawnflags ^ TRIGGER_PLAYERS;
}

void TriggerGroupEvent::TriggerStuff( Event *ev )
{
	Trigger::TriggerStuff( ev );
}

void TriggerGroupEvent::SetPassEvent( Event *ev )
{
	//Events coming from radiant like this one, seem to
	//come as one string, regardless of how many parameters
	//there are, so we're going to have to parse the string ourselves;
	str eventString;
	str character;
	str parameter;
	int len;
	int i;
	
	eventString = ev->GetString( 1 );
	parameter = "";
	len = eventString.length();
	
	
	for ( i = 0 ; i < len ; i++ )
	{
		character = eventString[i];
		
		if ( character != " " )
			parameter += character;
		else
		{
			passEvent.AddToken( parameter.c_str() );
			parameter = "";
		}
		
	}
	
	//Add The Last Parameter
	if ( parameter.length() )
		passEvent.AddToken( parameter.c_str() );
	
}

void TriggerGroupEvent::SetGroupNumber( Event *ev )
{
	groupNumber = ev->GetInteger( 1 );
}

void TriggerGroupEvent::PassEvent( Event * )
{
	//groupeventmanager->SendEvent( groupNumber, passEvent );
	
	Event *newEvent;
    newEvent = new Event ( passEvent.GetString( 1 ) );
    for ( int j=2; j<= passEvent.NumArgs() ; j++ )
	{
        newEvent->AddToken( passEvent.GetToken( j ) );
	}
	
	groupcoordinator->SendEventToGroup( newEvent, groupNumber );
	
}

/*****************************************************************************/
/*QUAKED trigger_volume_callvolume (1 0 0) ?

Allows you to specify a list of actors that are required to be inside this
volume before the thread fires.  This is a good utility if you need to "herd"
a group of actors into one spot for an event to occur ( Such as Teammates and
Lifts ).  When the player enters this trigger, a flag is set on all the actors
in the required list that notifies them that the player is in the volume.  The AI
for those actors is then responsible for getting them into the volume.  Once
all the required actors that are still in the level ( in case some were killed or
otherwise removed ) the specified thread will fire

******************************************************************************/

//==============================================================================
//                        TriggerCallVolume
//==============================================================================

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------

CLASS_DECLARATION( Trigger, TriggerCallVolume, "trigger_volume_callvolume" )
{
	{ &EV_Touch,								&TriggerCallVolume::TriggerStuff      },
	{ &EV_Trigger_SetRequiredEntity,			&TriggerCallVolume::AddRequiredEntity },
	{ &EV_Trigger_TriggerExit,					&TriggerCallVolume::EntityLeftVolume  },
	{ &EV_Trigger_SetExitThread,				&TriggerCallVolume::SetExitThread	  },
	{ &EV_Trigger_CheckReady,					&TriggerCallVolume::CheckReady        },
	{ &EV_Trigger_SetTriggerable,				&TriggerCallVolume::SetTriggerable },
	{ &EV_Trigger_SetNotTriggerable,			&TriggerCallVolume::SetNotTriggerable },

	{ NULL, NULL	}
};

//--------------------------------------------------------------
// Name:        TriggerCallVolume()
// Class:       TriggerCallVolume
//
// Description: Constructor
//
// Parameters:  None
//
// Returns:     None
//--------------------------------------------------------------
TriggerCallVolume::TriggerCallVolume()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}   
	
	respondto = spawnflags ^ (TRIGGER_PLAYERS | TRIGGER_MONSTERS );
	_ready = false;
}

//--------------------------------------------------------------
// Name:        ~TriggerCallVolume()
// Class:        TriggerCallVolume
//
// Description:  Destructor
//
// Parameters:   None
//
// Returns:      None
//--------------------------------------------------------------
TriggerCallVolume::~TriggerCallVolume()
{
	_requiredEntities.FreeObjectList();
}

//--------------------------------------------------------------
// Name:        TriggerStuff()
// Class:       TriggerCallVolume
//
// Description: Checks if the trigger is ready ( i.e. all available
//              required entites are within the volume ) then
//              calls the base class TriggerStuff()
//
// Parameters:  Event *ev
//
// Returns:     None
//--------------------------------------------------------------
void TriggerCallVolume::TriggerStuff( Event *ev )
{
	Entity *other;   
	Actor  *actor;
	
	other  = NULL;   
	actor  = NULL;
	
	if (!CanTrigger()) return;
	
	if ((int)*ev == (int)EV_Damage)
	{
		other = ev->GetEntity(3);
	}
	else
	{
		other = ev->GetEntity( 1 );
	}
	
	assert( other != this );
	
	// Always respond to activate messages from the world since they're probably from
	// the "trigger" command
	if ( !respondTo( other ) && !( ( other == world ) && ( ( int )*ev == ( int )EV_Activate ) ) &&
		( !other || !other->isSubclassOf( Camera ) ) )
	{
		return;
	}
	
	if ( _ready )
	{
		Trigger::TriggerStuff( ev );
		_ready = false;
		return;
	}
	
	//If we got here, we're still waiting on additional entities to arrive, so
	//we'll repost our check event so that we can continue to monitor
	Event *checkEvent;
	checkEvent = new Event(EV_Trigger_CheckEntList);
	checkEvent->AddInteger( other->entnum );
	PostEvent( checkEvent , CHECK_TIME );
	
	int testEntNum;
	for ( int i = 1 ; i <= entList.NumObjects() ; i++ )
	{
		testEntNum = entList.ObjectAt( i );

		if ( testEntNum == other->entnum && !_ready )
			return;
	}
	
	AddOtherToEntList( other );
	
	if ( other->isSubclassOf( Player ) )
	{      
		_checkForRequiredEnts();
		_notifyRequiredEnts(true);

		Event* checkEV;
		checkEV = new Event(EV_Trigger_CheckReady);
		PostEvent( checkEV , CHECK_TIME );
	}
	
	
	if ( other->isSubclassOf( Actor ) && _isRequiredEnt( other ) )
	{
		actor = (Actor*)other;
		actor->SetActorFlag( ACTOR_FLAG_IN_CALL_VOLUME , true );
		
		Event* checkEV;
		checkEV = new Event(EV_Trigger_CheckReady);
		PostEvent( checkEV , CHECK_TIME );
	}            
}

//--------------------------------------------------------------
// Name:        AddRequiredEntity() 
// Class:       TriggerCallVolume
//
// Description: Adds the targetname of the entity to the required
//              entity list
//
// Parameters:  Event *ev
//
// Returns:     None
//--------------------------------------------------------------
void TriggerCallVolume::AddRequiredEntity( Event *ev )
{
	str name;
	str entName;
	entName = ev->GetString( 1 );
	
	// Check if name has already been added
	for ( int i = 1; i < _requiredEntities.NumObjects() ; i++ )
	{
		name = _requiredEntities.ObjectAt( i );
		
		if ( !Q_stricmp( name.c_str() , entName.c_str() ) )
			return;
		
	}
	
	_requiredEntities.AddObject ( entName );
}

//--------------------------------------------------------------
// Name:        _getEntity()
// Class:       TriggerCallVolume
//
// Description: Exchanges the targetname for an Entity Pointer
//
// Parameters:  const str &name -- The targetname
//
// Returns:     Entity* -- The entity with the specified targetname
//--------------------------------------------------------------
Entity* TriggerCallVolume::_getEntity( const str &name )
{
	Entity* ent_in_range;
	gentity_t *ed;
	
	for ( int i = 0; i < MAX_GENTITIES; i++ )
	{
		ed = &g_entities[i];
		
		if ( !ed->inuse || !ed->entity )		
			continue;
		
		
		ent_in_range = g_entities[i].entity;
		
		if (!Q_stricmp(ent_in_range->targetname.c_str() , name.c_str() ))			
			return ent_in_range;			
		
	}
	
	return NULL;
}

//--------------------------------------------------------------
// Name:        EntityLeftVolume()
// Class:       TriggerCallVolume
//
// Description: Clears the ACTOR_FLAG_IN_CALL_VOLUME flag on all
//              the actors in the required list
//
// Parameters:  Event *ev
//
// Returns:     None
//--------------------------------------------------------------
void TriggerCallVolume::EntityLeftVolume( Event *ev )
{
	Entity *other;   
	Actor  *actor;
	Player *player;
	
	other = NULL;
	other = ev->GetEntity( 1 );
	
	if ( !other )
		return;
	
	if ( other->isSubclassOf( Player ) )
	{
		_notifyRequiredEnts(false);
		
		// Null out the currentCallVolume on the Player		
		player = ( Player* )other;
		player->SetCurrentCallVolume( TargetName() );

		if ( _exitThread.length() )
			{
			if ( !ExecuteThread( _exitThread , true , this  ) )
				warning( "StartThread", "Null game script" );
			}
			
			int entNum;
			for ( int i = entList.NumObjects() ; i > 0  ; i-- )
			{
			entNum = entList.ObjectAt( i );
			if ( entNum == other->entnum )
				{
				entList.RemoveObjectAt( i );
				}
				
			}
	}
	
	if ( other->isSubclassOf( Actor ) )
	{
		actor = (Actor*)other;
		actor->SetActorFlag( ACTOR_FLAG_IN_CALL_VOLUME , false );
	}
}

//--------------------------------------------------------------
// Name:        CheckReady()
// Class:       TriggerCallVolume
//
// Description: Checks if all the required entities are within
//              the volume
//
// Parameters:  Event *ev
//
// Returns:     None
//--------------------------------------------------------------
void TriggerCallVolume::CheckReady( Event * )
{
	str name;
	Entity *ent;   
	Player *player;
	
	_ready = true;
	
	player = GetPlayer( 0 );
	
	if ( !player )
	{
		_ready = false;
		return;
	}
	
	if ( !IsEntityInBoundingBox( player ) )
	{
		_ready = false;
		return;
	}
	
	for ( int i = 1; i <= _requiredEntities.NumObjects() ; i++ )
	{
		name = _requiredEntities.ObjectAt( i );
		ent = _getEntity( name );
		
		// If we have an entity and it's not in the bounding box
		// we are false.  If don't have an entity at all we are
		// also false
		if ( ent )
		{
			if ( !IsEntityInBoundingBox( ent ) )
				_ready = false;         
		}
	}   
}

//--------------------------------------------------------------
// Name:        _notifyRequiredEnts()
// Class:       TriggerCallVolume
//
// Description: Sets the ACTOR_FLAG_PLAYER_IN_CALL_VOLUME flag
//              on all the actors in the required list
//
// Parameters:  None
//
// Returns:     None
//--------------------------------------------------------------
void TriggerCallVolume::_notifyRequiredEnts(bool inCallVolume )
{
	str name;
	Entity *ent; 
	Actor  *actor;
	
	// Set the currentCallVolume on the Player
	Player *player;
	player = GetPlayer( 0 );
	player->SetCurrentCallVolume( TargetName() );
	
	for ( int i = 1; i <= _requiredEntities.NumObjects() ; i++ )
	{
		name = _requiredEntities.ObjectAt( i );
		ent = _getEntity( name );
		
		if ( ent && ent->isSubclassOf(Actor ) )
		{
			actor = (Actor*)ent;
			actor->SetActorFlag(ACTOR_FLAG_PLAYER_IN_CALL_VOLUME , inCallVolume );            
		}
	}      
}

//--------------------------------------------------------------
// Name:        _checkForRequiredEnts()
// Class:       TriggerCallVolume
//
// Description: Checks if we have any required actors available
//
// Parameters:  None
//
// Returns:     None
//--------------------------------------------------------------
void TriggerCallVolume::_checkForRequiredEnts()
{
	str name;
	Entity *ent; 
	qboolean haveEnts;
	
	haveEnts = false;
	for ( int i = 1; i <= _requiredEntities.NumObjects() ; i++ )
	{
		name = _requiredEntities.ObjectAt( i );
		ent = _getEntity( name );
		
		if ( ent )
		{
			haveEnts = true;
		}
	}         
	
	if ( !haveEnts )
		_ready = true;
}

//--------------------------------------------------------------
// Name:        _isRequiredEnt()
// Class:       TriggerCallVolume
//
// Description: Checks if a entity is in the required list
//
// Parameters:  Entity *other
//
// Returns:     True or False
//--------------------------------------------------------------
bool TriggerCallVolume::_isRequiredEnt(Entity *other )
{
	str name;
	Entity *ent;  
	
	
	for ( int i = 1; i <= _requiredEntities.NumObjects() ; i++ )
	{
		name = _requiredEntities.ObjectAt( i );
		ent = _getEntity( name );
		
		if ( ent )
		{
			if ( !Q_stricmp(ent->targetname.c_str() , other->targetname.c_str() ) )
				return true;
		}
	}         
	
	return false;
}

/*****************************************************************************/
/*QUAKED trigger_EntryAndExit (1 0 0) ? x x NOT_PLAYERS MONSTERS PROJECTILES

Triggers entryThread when entity enters the trigger, calls thread while inside,
and calls exitThread when entity leaves the trigger.

Key Value Pairs:
thread <ThreadName>
entryThread <EntryThreadName>
exitThread <ExitThreadName>

******************************************************************************/

CLASS_DECLARATION( Trigger, TriggerEntryAndExit, "trigger_EntryAndExit" )
{
	{ &EV_Touch,								&TriggerEntryAndExit::TriggerStuff		},
	{ &EV_Trigger_TriggerExit,					&TriggerEntryAndExit::EntityLeftVolume	},
	{ &EV_Trigger_SetEntryThread,				&TriggerEntryAndExit::SetEntryThread		},
	{ &EV_Trigger_SetExitThread,				&TriggerEntryAndExit::SetExitThread		},
	{ &EV_Trigger_AltSetEntryThread,			&TriggerEntryAndExit::SetEntryThread		},
	{ &EV_Trigger_AltSetExitThread,				&TriggerEntryAndExit::SetExitThread		},
	{ &EV_Trigger_SetEnter,						&TriggerEntryAndExit::EnterTrigger		},
	{ &EV_Trigger_EntityExit,					&TriggerEntryAndExit::ExitTrigger			},

	// 1ST PLAYABLE HACK STUFF
	{ &EV_Trigger_Hack_SetTriggerParms,			&TriggerEntryAndExit::HackSetParms				},
	{ &EV_Trigger_Hack_GetForceFieldNumber,		&TriggerEntryAndExit::HackGetForceFieldTrigger	},
	{ &EV_Trigger_Hack_GetTriggerNumber,		&TriggerEntryAndExit::HackGetTriggerNumber		},

	{ NULL, NULL	}
};

//--------------------------------------------------------------
// Name:		TriggerEntryAndExit()
// Class:		TriggerEntryAndExit
//
// Description:	Constructor
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
TriggerEntryAndExit::TriggerEntryAndExit()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	// 1ST PLAYABLE HACK
	_forcefieldtrigger = -1;
	_triggernumber     = -1;
	//========================
	
	respondto = spawnflags ^ TRIGGER_PLAYERS;
	_entered = false;
}

//--------------------------------------------------------------
// Name:		~TriggerEntryAndExit()
// Class:		TriggerEntryAndExit
//
// Description:	Destructor
//
// Parameters:	None
//
// Returns:		None
//--------------------------------------------------------------
TriggerEntryAndExit::~TriggerEntryAndExit()
{
}

//--------------------------------------------------------------
// Name:		TriggerStuff()
// Class:		TriggerEntryAndExit
//
// Description:	Overloaded TriggerStuff Function, handles custom
//				stuff then calls the base class version
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void TriggerEntryAndExit::TriggerStuff( Event *ev )
{
	Entity *other;   
	//Actor  *actor;
	Event *cancelEvent;   
	int	ID;
	
	other  = NULL;   
	//actor  = NULL;
	ID = GetGroupID();
	
	if ((int)*ev == (int)EV_Damage)
	{
		other = ev->GetEntity(3);
	}
	else
	{
		other = ev->GetEntity( 1 );
	}
	assert( other != this );
	
	// Always respond to activate messages from the world since they're probably from
	// the "trigger" command
	if ( !respondTo( other ) && !( ( other == world ) && ( ( int )*ev == ( int )EV_Activate ) ) &&
		( !other || !other->isSubclassOf( Camera ) ) )
	{
		return;
	}	
	
	cancelEvent = new Event ( EV_Trigger_TriggerExit );
	groupcoordinator->GroupCancelEventsOfType( cancelEvent , ID );
	
	if ( !_entered )
	{	  
		Event *enteredEvent;
		enteredEvent = new Event ( EV_Trigger_SetEnter );
		groupcoordinator->SendEventToGroup( enteredEvent , ID );
		if ( _entryThread.length() )
		{
			if ( !ExecuteThread( _entryThread , true, this ) )
			{
				warning( "StartThread", "Null game script" );
			}
		}
		
		_entered = true;
	}
	
	Trigger::TriggerStuff( ev );
	return;
}

//--------------------------------------------------------------	
// Name:		EntityLeftVolume()
// Class:		TriggerEntryAndExit
//
// Description:	Gets called when the trigger detects that an
//				entity has left
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void TriggerEntryAndExit::EntityLeftVolume( Event * )
{
	Event *exitEvent;
	exitEvent = new Event( EV_Trigger_EntityExit );
	groupcoordinator->SendEventToGroup( exitEvent, GetGroupID() );
	
	if ( _exitThread.length() )
	{
		if ( !ExecuteThread( _exitThread , true , this  ) )
		{
			warning( "StartThread", "Null game script" );
		}
	}
	
	_entered = false;
}

//=====================================================
// 1ST PLAYABLE HACKES -- REMOVE ME, PLEASE
//=====================================================
void TriggerEntryAndExit::HackSetParms( Event *ev )
{
	_forcefieldtrigger = ev->GetFloat( 1 );
	_triggernumber     = ev->GetFloat( 2 );
}

void TriggerEntryAndExit::HackGetForceFieldTrigger( Event *ev )
{
	ev->ReturnFloat( _forcefieldtrigger );
}

void TriggerEntryAndExit::HackGetTriggerNumber( Event *ev )
{
	ev->ReturnFloat( _triggernumber );
}

/*****************************************************************************/
/*QUAKED trigger_ladder (1 0 0) ? x x NOT_PLAYERS MONSTERS

Tells any entity that touches it that it is on a ladder

Angle/Angles specifies the direction away from the ladder

******************************************************************************/

CLASS_DECLARATION( Trigger, TriggerLadder, "trigger_ladder" )
{
	{ &EV_Touch,						&TriggerLadder::handleTouchEvent	},

	{ NULL, NULL	}
};

void TriggerLadder::handleTouchEvent( Event *ev )
{
	Player *player;
	Entity *entity;

	if( !triggerable )
		return;
	
	entity = ev->GetEntity( 1 );

	if ( !entity || !entity->isSubclassOf( Player ) )
		return;

	player = (Player *)entity;

	player->touchingLadder( this, triggerDir, absmax[2] );
}

/*****************************************************************************/
/*QUAKED sound_randomspeaker (0 0.75 0.75) (-8 -8 -8) (8 8 8) x x x x x x x

play a sound at random times

"mindelay"  minimum delay between sound triggers (default 3)
"maxdelay"  maximum delay between sound triggers (default 10)
"chance"    chance that sound will play when fired (default 1)
"volume"    volume of sound (default 1)
"min_dist"  minimum distance for sound (default 128)
"noise"     sound to play
"channel"   channel on which to play sound
(0 auto, 1 weapon, 2 voice, 3 item, 4 body, 8 don't use PHS) (voice is default)

******************************************************************************/

Event EV_TriggerRandomSpeaker_TriggerSound
(
	"triggersound",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Triggers the sound to play and schedules the next time to play."
);
Event EV_Trigger_SetMinDelay
(
	"mindelay",
	EV_SCRIPTONLY,
	"f",
	"min_delay",
	"Sets the minimum time between playings."
);
Event EV_Trigger_SetMaxDelay
(
	"maxdelay",
	EV_SCRIPTONLY,
	"f",
	"max_delay",
	"Sets the maximum time between playings."
);
Event EV_Trigger_SetChance
(
	"chance",
	EV_DEFAULT,
	"f[0,1]",
	"newChance",
	"Sets the chance that the sound will play when triggered."
);

CLASS_DECLARATION( TriggerSpeaker, RandomSpeaker, "sound_randomspeaker" )
{
	{ &EV_Trigger_Effect,					&RandomSpeaker::TriggerSound },
	{ &EV_Trigger_SetMinDelay,				&RandomSpeaker::SetMinDelay },
	{ &EV_Trigger_SetMaxDelay,				&RandomSpeaker::SetMaxDelay },
	{ &EV_Trigger_SetChance,				&RandomSpeaker::SetChance },
	{ &EV_Touch,							NULL },

	{ NULL, NULL }
};

void RandomSpeaker::TriggerSound( Event *ev )
{
	ScheduleSound();
	if ( G_Random( 1.0f ) <= chance )
		TriggerPlaySound::ToggleSound( ev );
}

void RandomSpeaker::ScheduleSound( void )
{
	CancelEventsOfType( EV_Trigger_Effect );
	PostEvent( EV_Trigger_Effect, mindelay + G_Random( maxdelay - mindelay ) );
}

void RandomSpeaker::SetMinDelay( Event *ev )
{
	mindelay = ev->GetFloat( 1 );
}

void RandomSpeaker::SetMaxDelay( Event *ev )
{
	maxdelay = ev->GetFloat( 1 );
}

void RandomSpeaker::SetChance( Event *ev )
{
	chance = ev->GetFloat( 1 );
}

void RandomSpeaker::SetMinDelay( float newMinDelay )
{
	mindelay = newMinDelay;
}

void RandomSpeaker::SetMaxDelay( float newMaxDelay )
{
	maxdelay = newMaxDelay;
}

void RandomSpeaker::SetChance( float newChance )
{
	chance = newChance;
}

RandomSpeaker::RandomSpeaker()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	ambient = false;
	chance = 1.0f;
	mindelay = 3;
	maxdelay = 10;

	ScheduleSound();
}

/*****************************************************************************/
/*QUAKED trigger_music (1 0 0) ? x x NOT_PLAYERS MONSTERS PROJECTILES

Variable sized repeatable trigger to change the music mood in the game

If "delay" is set, the trigger waits some time after activating before firing.
"current" mood to use when triggered
"fallback" mood to use if current mood is not supported
"altcurrent" alternate mood to use when triggered
"altfallback" alternate mood to use if altcurrent mood is not supported
"edgeTriggerable" trigger only fires when entering a trigger
"multiFaceted" if 1, then trigger is North/South separate triggerable
if 2, then trigger East/West separate triggerable

"thread" name of thread to trigger.  This can be in a different script file as well
by using the '::' notation.
"wait" : Seconds between triggerings. (1.0 default)
"cnt" how many times it can be triggered (infinite default)
"oneshot" make this a one time trigger

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)

NORMAL, ACTION, SUSPENSE, MYSTERY, and SURPRISE are the moods that can be triggered

******************************************************************************/

Event EV_TriggerMusic_CurrentMood
(
	"current",
	EV_SCRIPTONLY,
	"s",
	"current_mood",
	"Sets the current mood to use when triggered."
);
Event EV_TriggerMusic_FallbackMood
(
	"fallback",
	EV_SCRIPTONLY,
	"s",
	"fallback_mood",
	"Sets the fallback mood to use when triggered."
);
Event EV_TriggerMusic_AltCurrentMood
(
	"altcurrent",
	EV_SCRIPTONLY,
	"s",
	"alternate_current_mood",
	"Sets the alternate current mood to use when triggered."
);
Event EV_TriggerMusic_AltFallbackMood
(
	"altfallback",
	EV_SCRIPTONLY,
	"s",
	"alterante_fallback_mood",
	"Sets the alternate fallback mood to use when triggered."
);
Event EV_TriggerMusic_OneShot
(
	"oneshot",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Make this a one time trigger."
);

CLASS_DECLARATION( Trigger, TriggerMusic, "trigger_music" )
{
	{ &EV_TriggerMusic_CurrentMood,				&TriggerMusic::SetCurrentMood },
	{ &EV_TriggerMusic_FallbackMood,			&TriggerMusic::SetFallbackMood },
	{ &EV_TriggerMusic_AltCurrentMood,			&TriggerMusic::SetAltCurrentMood },
	{ &EV_TriggerMusic_AltFallbackMood,			&TriggerMusic::SetAltFallbackMood },
	{ &EV_TriggerMusic_OneShot,					&TriggerMusic::SetOneShot },
	{ &EV_Trigger_Effect,						&TriggerMusic::ChangeMood },
	{ &EV_Trigger_Effect_Alt,					&TriggerMusic::AltChangeMood },

	{ NULL, NULL }
};

TriggerMusic::TriggerMusic()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	removable         = false;
	triggerActivated	= false;
	activator			= NULL;
	trigger_time		= 0.0f;
	edgeTriggered     = true;

	setMoveType( MOVETYPE_NONE );
	setSolidType( SOLID_TRIGGER );

	setContents( 0 );
	edict->svflags |= SVF_NOCLIENT;

	delay = 0;
	wait  = 1.0f;
	health = 0;
	max_health = 0;

	trigger_time = (float)0;

	SetOneShot( false );

	noise = "";
	respondto = spawnflags ^ TRIGGER_PLAYERS;

	current  = "normal";
	fallback = "normal";

	altcurrent  = "normal";
	altfallback = "normal";

	// setup sound based on spawn flags
	if ( spawnflags & 1 )
		current = "normal";
	else if ( spawnflags & 2 )
		current = "action";
	else if ( spawnflags & 32 )
		current = "suspense";
	else if ( spawnflags & 64 )
		current = "mystery";
	else if ( spawnflags & 128 )
		current = "surprise";
}

void TriggerMusic::SetMood( const str &crnt, const str &fback )
{
	current = crnt;
	fallback = fback;
}

void TriggerMusic::SetAltMood( const str &crnt, const str &fback )
{
	altcurrent = crnt;
	altfallback = fback;
}

void TriggerMusic::SetCurrentMood( Event *ev )
{
	current = ev->GetString( 1 );
}

void TriggerMusic::SetFallbackMood( Event *ev )
{
	fallback = ev->GetString( 1 );
}

void TriggerMusic::SetAltCurrentMood( Event *ev )
{
	altcurrent = ev->GetString( 1 );
}

void TriggerMusic::SetAltFallbackMood( Event *ev )
{
	altfallback = ev->GetString( 1 );
}

void TriggerMusic::ChangeMood( Event * )
{
	ChangeMusic( current.c_str(), fallback.c_str(), false );
}

void TriggerMusic::AltChangeMood( Event * )
{
	ChangeMusic( altcurrent.c_str(), altfallback.c_str(), false );
}

void TriggerMusic::SetOneShot( qboolean once )
{
	trigger_time = 0.0f;
	oneshot = once;
	if ( oneshot )
		count = 1;
	else
		count = -1;
}

void TriggerMusic::SetOneShot( Event * )
{
	SetOneShot( true );
}

/*****************************************************************************/
/*QUAKED trigger_reverb (1 0 0) ? x x NOT_PLAYERS MONSTERS PROJECTILES

Variable sized repeatable trigger to change the reverb level in the game

If "delay" is set, the trigger waits some time after activating before firing.
"reverbtype" what kind of reverb should be used
"reverblevel" how much of the reverb effect should be applied
"altreverbtype" what kind of reverb should be used
"altreverblevel" how much of the reverb effect should be applied
"edgeTriggerable" trigger only fires when entering a trigger
"multiFaceted" if 1, then trigger is North/South separate triggerable
if 2, then trigger East/West separate triggerable

"thread" name of thread to trigger.  This can be in a different script file as well
by using the '::' notation.
"wait" : Seconds between triggerings. (1.0 default)
"cnt" how many times it can be triggered (infinite default)
"oneshot" make this a one time trigger

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)

******************************************************************************/

Event EV_TriggerReverb_ReverbType
(
	"reverbtype",
	EV_SCRIPTONLY,
	"i",
	"reverbType",
	"Sets the reverb type."
);
Event EV_TriggerReverb_ReverbLevel
(
	"reverblevel",
	EV_SCRIPTONLY,
	"f",
	"reverbLevel",
	"Sets the reverb level to be used when triggered."
);
Event EV_TriggerReverb_AltReverbType
(
	"altreverbtype",
	EV_SCRIPTONLY,
	"i",
	"reverbType",
	"Sets the reverb type."
);
Event EV_TriggerReverb_AltReverbLevel
(
	"altreverblevel",
	EV_SCRIPTONLY,
	"f",
	"reverbLevel",
	"Sets the reverb level to be used when triggered."
);
Event EV_TriggerReverb_OneShot
(
	"oneshot",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Make this a one time trigger."
);

CLASS_DECLARATION( Trigger, TriggerReverb, "trigger_music" )
{
	{ &EV_TriggerReverb_ReverbType,				&TriggerReverb::SetReverbType },
	{ &EV_TriggerReverb_ReverbLevel,			&TriggerReverb::SetReverbLevel },
	{ &EV_TriggerReverb_AltReverbType,			&TriggerReverb::SetAltReverbType },
	{ &EV_TriggerReverb_AltReverbLevel,			&TriggerReverb::SetAltReverbLevel },
	{ &EV_TriggerReverb_OneShot,				&TriggerReverb::SetOneShot },
	{ &EV_Trigger_Effect,						&TriggerReverb::ChangeReverb },
	{ &EV_Trigger_Effect_Alt,					&TriggerReverb::AltChangeReverb },

	{ NULL, NULL }
};

TriggerReverb::TriggerReverb()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	removable         = false;
	triggerActivated	= false;
	activator			= NULL;
	trigger_time		= (float)0;
	edgeTriggered     = true;

	setMoveType( MOVETYPE_NONE );
	setSolidType( SOLID_TRIGGER );

	setContents( 0 );
	edict->svflags |= SVF_NOCLIENT;

	delay = 0;
	wait  = 1.0f;
	health = 0;
	max_health = 0;

	trigger_time = (float)0;

	SetOneShot( false );

	noise = "";
	respondto = spawnflags ^ TRIGGER_PLAYERS;

	reverbtype = 0;
	altreverbtype = 0;
	reverblevel = 0.5f;
	altreverblevel = 0.5f;
}

void TriggerReverb::SetReverb( int type, float level )
{
	reverbtype = type;
	reverblevel = level;
}

void TriggerReverb::SetAltReverb( int type, float level )
{
	altreverbtype = type;
	altreverblevel = level;
}

void TriggerReverb::SetReverbType( Event *ev )
{
	reverbtype = ev->GetInteger( 1 );
}

void TriggerReverb::SetReverbLevel( Event *ev )
{
	reverblevel = ev->GetFloat( 1 );
}

void TriggerReverb::SetAltReverbType( Event *ev )
{
	altreverbtype = ev->GetInteger( 1 );
}

void TriggerReverb::SetAltReverbLevel( Event *ev )
{
	altreverblevel = ev->GetFloat( 1 );
}

void TriggerReverb::ChangeReverb( Event *ev )
{
	Entity * other;

	other = ev->GetEntity( 1 );
	if ( other && other->isClient() )
	{
		Player *client;

		client = ( Player * )other;
		client->SetReverb( reverbtype, reverblevel );
		gi.DPrintf( "reverb set to %s at level %.2f\n", EAXMode_NumToName( reverbtype ), reverblevel );
	}
}

void TriggerReverb::AltChangeReverb( Event *ev )
{
	Entity * other;

	other = ev->GetEntity( 1 );
	if ( other && other->isClient() )
	{
		Player *client;

		client = ( Player * )other;
		client->SetReverb( altreverbtype, altreverblevel );
		gi.DPrintf( "reverb set to %s at level %.2f\n", EAXMode_NumToName( altreverbtype ), altreverblevel );
	}
}

void TriggerReverb::SetOneShot( qboolean once )
{
	trigger_time = 0.0f;
	oneshot = once;
	if ( oneshot )
		count = 1;
	else
		count = -1;
}

void TriggerReverb::SetOneShot( Event * )
{
	SetOneShot( true );
}
