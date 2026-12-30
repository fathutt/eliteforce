//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/trigger.cpp                                   $
// $Revision:: 74                                                             $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 9:11a                                                 $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Environment based triggers.
//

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

Event EV_Trigger_ActivateTargets
(
	"activatetrigger",
	EV_SCRIPTONLY,
	"e",
	"triggering_entity",
	"Activates all of the targets for this trigger."
);
Event EV_Trigger_SetWait
(
	"wait",
	EV_SCRIPTONLY,
	"f",
	"wait_time",
	"Set the wait time (time bewteen triggerings) for this trigger"
);
Event EV_Trigger_SetDelay
(
	"delay",
	EV_SCRIPTONLY,
	"f",
	"delay_time",
	"Set the delay time (time between triggering and firing) for this trigger"
);
Event EV_Trigger_SetCount
(
	"cnt",
	EV_SCRIPTONLY,
	"i",
	"count",
	"Set the amount of times this trigger can be triggered"
);
Event EV_Trigger_SetMessage
(
	"message",
	EV_SCRIPTONLY,
	"s",
	"message",
	"Set a message to be displayed when this trigger is activated"
);
Event EV_Trigger_SetNoise
(
	"noise",
	EV_SCRIPTONLY,
	"s",
	"sound",
	"Set the sound to play when this trigger is activated"
);
Event EV_Trigger_SetSound
(
	"sound",
	EV_SCRIPTONLY,
	"s",
	"sound",
	"Set the sound to play when this trigger is activated"
);
Event EV_Trigger_SetThread
(
	"thread",
	EV_SCRIPTONLY,
	"s",
	"thread",
	"Set the thread to execute when this trigger is activated"
);
Event EV_Trigger_Effect
(
	"triggereffect",
	EV_CODEONLY,
	"e",
	"triggering_entity",
	"Send event to owner of trigger."
);
Event EV_Trigger_Effect_Alt
(
	"triggereffectalt",
	EV_CODEONLY,
	"e",
	"triggering_entity",
	"Send event to owner of trigger.  This event is only triggered when using a trigger\n"
	"as a multi-faceted edge trigger."
);
Event EV_Trigger_StartThread
(
	"triggerthread",
	EV_CODEONLY,
	NULL,
	NULL,
	"Start the trigger thread."
);
Event EV_Trigger_SetKey
(
	"key",
	EV_SCRIPTONLY,
	"s",
	"key",
	"Set the object needed by the sentient to activate this trigger"
);
Event EV_Trigger_SetTriggerable
(
	"triggerable",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Turn this trigger back on"
);
Event EV_Trigger_SetNotTriggerable
(
	"nottriggerable",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Turn this trigger off"
);
Event EV_Trigger_SetMultiFaceted
(
	"multifaceted",
	EV_SCRIPTONLY,
	"i",
	"facetDirection",
	"Make this trigger multifaceted.  If facet is 1, than trigger is North/South oriented.\n"
	"If facet is 2 than trigger is East/West oriented. If facet is 3 than trigger is Up/Down oriented."
);
Event EV_Trigger_SetEdgeTriggered
(
	"edgetriggered",
	EV_SCRIPTONLY,
	"b",
	"newEdgeTriggered",
	"If true, trigger will only trigger when object enters trigger, not when it is inside it."
);
Event EV_Trigger_SetTriggerCone
(
	"cone",
	EV_SCRIPTONLY,
	"f",
	"newTriggerCone",
	"Sets the cone in which directed triggers will trigger."
);
Event EV_Trigger_CheckEntList
(
	"checkEntList",
	EV_CODEONLY,
	"f",
	"check_the_list",
	"Checks the ent list to see if everyone is still in the bounding box"
);
Event EV_Trigger_TriggerExit
(
	"triggerexit",
	EV_CODEONLY,
	"f",
	"trigger_exit",
	"called when an entity has left the trigger bounding box"
);
Event EV_Trigger_SetPassEvent
(
	"setpassevent",
	EV_SCRIPTONLY,
	"sSSSSSSSS",
	"eventName string1 string2 string3 string4 string5 string6 string7 string8",
	"Sets up the event to be passed on to the group"
);
Event EV_Trigger_SetGroupNumber
(
	"setgroupnumber",
	EV_SCRIPTONLY,
	"i",
	"groupNumber",
	"Sets up the group number the event will be passed to"
);
Event EV_Trigger_SetRequiredEntity
(
	"requiredentity",
	EV_SCRIPTONLY,
	"s",
	"targetname",
	"sets this entity to be required for a trigger to work"
);

Event EV_Trigger_CheckReady
(
	"checkready",
	EV_CODEONLY,
	"",
	"",
	"event to check if trigger has all required ents in place and is ready"
);
Event EV_Trigger_SetEntryThread
(
	"entryThread",
	EV_SCRIPTONLY,
	"s",
	"thread_name",
	"thread to call when entity enters the trigger"
);
Event EV_Trigger_SetExitThread
(
	"exitThread",
	EV_SCRIPTONLY,
	"s",
	"thread_name",
	"thread to call when entity exits the trigger"
);
Event EV_Trigger_AltSetEntryThread
(
	"onEntry",
	EV_SCRIPTONLY,
	"s",
	"thread_name",
	"thread to call when entity enters the trigger"
);
Event EV_Trigger_AltSetExitThread
(
	"onExit",
	EV_SCRIPTONLY,
	"s",
	"thread_name",
	"thread to call when entity exits the trigger"
);
// 1ST PLAYABLE HACK
Event EV_Trigger_Hack_SetTriggerParms
(
	"settriggerparms",
	EV_DEFAULT,
	"ff",
	"force_field_number trigger_number",
	"HACK HACK HACK HACK HACK HACK HACK"
);
Event EV_Trigger_Hack_GetForceFieldNumber
(
	"getforcefieldnumber",
	EV_DEFAULT,
	"@f",
	"number",
	"HACK HACK HACK HACK HACK HACK HACK"
);
Event EV_Trigger_Hack_GetTriggerNumber
(
	"gettriggernumber",
	EV_DEFAULT,
	"@f",
	"number",
	"HACK HACK HACK HACK HACK HACK HACK"
);
Event EV_Trigger_SetTriggerOnDamage
(
	"triggerondamage",
	EV_DEFAULT,
	"b",
	"boolean",
	"Forces the thread to trigger when it takes damage"
);
Event EV_Trigger_SetTriggerOnDeath
(
	"triggerondeath",
	EV_DEFAULT,
	"b",
	"boolean",
	"Forces the thread to trigger when it dies"
);
Event EV_Trigger_SetDestructible
(
	"destructible",
	EV_DEFAULT,
	"b",
	"boolean",
	"Makes a trigger destructible.  By default this is false."
);
Event EV_Trigger_SetInstantDeath
(
	"instantdeath",
	EV_DEFAULT,
	"s",
	"damage_type",
	"Sets a damage type that will instantly kill the trigger, such"
	" as impact, sword, gas, bullet, etc."
);
Event EV_Trigger_SetEnter
(
	"triggerenter",
	EV_DEFAULT,
	NULL,
	NULL,
	"Marks the trigger as entered"
);
Event EV_Trigger_EntityExit
(
	"triggerentexit",
	EV_DEFAULT,
	NULL,
	NULL,
	"Marks the trigger as exited"
);
Event EV_Trigger_GetLastActivatingEntity
(
	"getLastActivatingEntity",
	EV_DEFAULT,
	"@e",
	"returned_entity",
	"Returns the activating entity for this object, or 0 if no activating entity."
);

//#define MULTI_ACTIVATE	1
//#define INVISIBLE			2

#define VISIBLE			1

#define TRIGGER_PLAYERS			4
#define TRIGGER_MONSTERS		8
#define TRIGGER_PROJECTILES		16
#define TRIGGER_SCRIPTSLAVE		32

/*****************************************************************************/
/*QUAKED trigger_multiple (1 0 0) ? x x NOT_PLAYERS MONSTERS PROJECTILES SCRIPTSLAVE

Variable sized repeatable trigger.  Must be targeted at one or more entities.

If "delay" is set, the trigger waits some time after activating before firing.

If "destructible" is set, the trigger will take damage and lose health.
If "triggerondamage" is set, trigger will fire when ever it takes damage.
If "triggerondeath" is set, trigger will fire when it dies.  This forces destructible
to be on, since it would otherwise never die.
If "instantdeath" is set, trigger will die when it takes damage of this type.

To make a trigger fire every time it takes damage set triggerondamage to true.  To make a 
trigger fire everytime it takes damage and to eventually die, set triggerondamage
to true, destructible to true, and give it a health.  To make a trigger that
triggers on death only, set triggerondeath to be true.  This will also turn
on destructible.  To make a trigger that triggers everytime it takes damage
and when it dies, set both triggerondamage to be true and triggerondeath to
be true.

"thread" name of thread to trigger.  This can be in a different script file as well\
by using the '::' notation.

if "angle" is set, the trigger will only fire when someone is facing the
direction of the angle.
"cone" the cone in which a directed trigger can be triggered (default 60 degrees)

"wait" : Seconds between triggerings. (.2 default)
"cnt" how many times it can be triggered (infinite default)

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)
if SCRIPTSLAVE is set, the trigger will respond to script slaves

set "message" to text string

******************************************************************************/

CLASS_DECLARATION( Entity, Trigger, "trigger_multiple" )
{
	{ &EV_Trigger_SetWait,					&Trigger::EventSetWait },
	{ &EV_Trigger_SetDelay,					&Trigger::EventSetDelay },
	{ &EV_Trigger_SetCount,					&Trigger::EventSetCount },
	{ &EV_Trigger_SetMessage,				&Trigger::EventSetMessage },
	{ &EV_Trigger_SetNoise,					&Trigger::EventSetNoise },
	{ &EV_Trigger_SetSound,					&Trigger::EventSetNoise },
	{ &EV_Trigger_SetThread,				&Trigger::EventSetThread },
	{ &EV_Trigger_SetTriggerOnDeath,		&Trigger::EventSetTriggerOnDeath },
	{ &EV_Trigger_SetTriggerOnDamage,		&Trigger::EventSetTriggerOnDamage },
	{ &EV_Trigger_SetInstantDeath,			&Trigger::EventSetInstantDeath },
	{ &EV_Trigger_SetDestructible,			&Trigger::EventSetDestructible },
	{ &EV_Trigger_GetLastActivatingEntity,	&Trigger::EventGetLastActivatingEntity },
	{ &EV_SetHealth,						&Trigger::EventSetHealth },
	{ &EV_Touch,							&Trigger::TriggerStuff },
	{ &EV_Killed,							&Trigger::HandleKilled },
	{ &EV_Activate,							&Trigger::TriggerStuff },
	{ &EV_Damage,							&Trigger::HandleDamage },
	{ &EV_Trigger_ActivateTargets,			&Trigger::ActivateTargets },
	{ &EV_Trigger_SetKey,					&Trigger::EventSetKey },
	{ &EV_Trigger_StartThread,				&Trigger::StartThread },
	{ &EV_Model,							&Trigger::SetModelEvent },
	{ &EV_SetAngle,							&Trigger::SetTriggerDir },
	{ &EV_Trigger_SetTriggerable,			&Trigger::SetTriggerable },
	{ &EV_Trigger_SetNotTriggerable,		&Trigger::SetNotTriggerable },
	{ &EV_Trigger_SetMultiFaceted,			&Trigger::SetMultiFaceted },
	{ &EV_Trigger_SetEdgeTriggered,			&Trigger::SetEdgeTriggered },
	{ &EV_Trigger_SetTriggerCone,			&Trigger::SetTriggerCone },
	{ &EV_Trigger_CheckEntList,				&Trigger::CheckEntList   },
	{ NULL, NULL }
};

Trigger::Trigger()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	triggerActivated	= false;
	activator			= NULL;
	trigger_time		= (float)0;
	
	setMoveType( MOVETYPE_NONE );
	setSolidType( SOLID_TRIGGER );
	
	setContents( 0 );
	//edict->contents = CONTENTS_TRIGGER;		// replaces the -1 from gi.SetBrushModel
	edict->svflags |= SVF_NOCLIENT;
	
	delay = 0;
	wait  = 0.2;
	health = 0;
	max_health = 0;
	triggerCone = (float)cos( DEG2RAD( 60.0 ) );
	
	useTriggerDir = false;
	triggerDir = G_GetMovedir( 0.0f );
	
	triggerable = true;
	removable = true;
	instantdeath		= -1 ; // all
	triggerondamage		= false ;
	triggerondeath		= false ;
	destructible		= false ;
	
	trigger_time = 0.0f;
	// normal trigger to begin with
	multiFaceted = 0;
	// normally, not edge triggered
	edgeTriggered = false;
	
	count = -1;
	
	//noise = "environment/switch/switch2.wav";
	noise = "";
	
	respondto = spawnflags ^ TRIGGER_PLAYERS;
}

Trigger::~Trigger()
{
}

void Trigger::SetTriggerDir( float angle )
{
	triggerDirYaw = angle;
	triggerDir = G_GetMovedir( angle );
	useTriggerDir = true;
}

Vector Trigger::GetTriggerDir( void )
{
	return triggerDir;
}

void Trigger::SetTriggerCone( Event *ev )
{
	triggerCone = (float)cos( DEG2RAD( ev->GetFloat( 1 ) ) );
}

qboolean Trigger::UsingTriggerDir( void )
{
	return useTriggerDir;
}

void Trigger::SetTriggerDir( Event *ev )
{
	SetTriggerDir( ev->GetFloat( 1 ) );
}

void Trigger::EventSetTriggerOnDamage( Event *ev )
{
	if (!ev)			return ;
	triggerondamage		= ev->GetBoolean(1);
	
	if (triggerondamage) 
	{
		SetTakeDamage(true);
	}
}

void Trigger::EventSetTriggerOnDeath( Event *ev )
{
	if (!ev)			return ;
	triggerondeath	=	ev->GetBoolean(1);
	
	if (triggerondeath)	
	{
		destructible = true ; // force destructibility
		SetTakeDamage(true);
	}
}

void Trigger::EventSetDestructible( Event *ev )
{
	if (!ev) 
		return;
	destructible = ev->GetBoolean(1);
}

void Trigger::EventSetInstantDeath( Event *ev )
{
	if (!ev)	return ;
	instantdeath = MOD_NameToNum( ev->GetString(1) );
}

void Trigger::SetModelEvent( Event *ev )
{
	Entity::SetModelEvent( ev );
	setContents( 0 );
	//edict->contents = CONTENTS_TRIGGER;		// replaces the -1 from gi.SetBrushModel
	edict->svflags |= SVF_NOCLIENT;
	link();
}

void Trigger::StartThread( Event * )
{
	if ( thread.length() )
	{
		if ( !ExecuteThread( thread , true, this ) )
		{
			warning( "StartThread", "Null game script" );
		}
	}
}

qboolean Trigger::respondTo( Entity *other )
{
	return ( ( ( respondto & TRIGGER_PLAYERS ) && other->isClient() ) ||
			 ( ( respondto & TRIGGER_PLAYERS ) && other->isSubclassOf( Vehicle ) ) ||
			 ( ( respondto & TRIGGER_MONSTERS ) && other->isSubclassOf( Actor ) ) ||
			 ( ( respondto & TRIGGER_PROJECTILES ) && other->isSubclassOf( Projectile ) ) ||
			 ( ( respondto & TRIGGER_SCRIPTSLAVE ) && other->isSubclassOf( ScriptSlave )));
}

//===============================================================
// Name:		EventGetLastActivatingEntity
// Class:		Trigger
//
// Description: Retrieves in the event structure the last entity
//				that activated this trigger.
// 
// Parameters:	Event* -- the event.  The return field of this
//						  event will contain the entity that
//						  triggered this entity.
//
// Returns:		None
// 
//===============================================================
void Trigger::EventGetLastActivatingEntity( Event *ev )
{
	ev->ReturnEntity( activator );
}

Entity *Trigger::getActivator( Entity *other )
{
	return other;
}

//===============================================================
// Name:		setActivatingEntity
// Class:		Trigger
//
// Description: Sets the activating entity for a trigger.  Called
//				whenever a trigger is triggered.
// 
// Parameters:	Entity* -- the activating entity.
//
// Returns:		None
// 
//===============================================================
void Trigger::setActivatingEntity( Entity *activatingEntity )
{
	activator = activatingEntity ;
}

bool Trigger::CanTrigger( void )
{
	// if trigger is shut off return immediately
	if ( !triggerable ) return false ;
	
	// Don't bother with testing anything if we can't trigger yet
	if ( ( level.time < trigger_time ) || ( trigger_time == -1.0f ) )
	{
		// if we are edgeTriggered, we reset our time until we leave the trigger
		if ( edgeTriggered && ( trigger_time != -1.0f ) )
		{
			trigger_time = level.time + wait;
		}
		return false ;
	}
	return true ;
}

void Trigger::HandleDamage( Event *ev )
{
	if (!CanTrigger())		return ;
	if (!ev)				return ;
	
	float	damage			= ev->GetFloat(1) ;
	Entity *inflictor		= ev->GetEntity( 2 );
	Entity *attacker		= ev->GetEntity( 3 );
	
	if ( damageModSystem )
		{	
		::Damage modDamage(ev);
		damageModSystem->resolveDamage(modDamage);
		damage = modDamage.damage;
		}
	
	if (destructible)						health -= damage ;
	if (instantdeath == ev->GetInteger(9))	health = 0 ;
	
	if ( (health <= 0.0f))
	{
		Event *event = new Event( EV_Killed );
		event->AddEntity( attacker );
		event->AddFloat( damage );
		event->AddEntity( inflictor );
		ProcessEvent( event );
		return;
	}
	
	if (triggerondamage)	
	{
		TriggerStuff(ev);
	}
}

void Trigger::HandleKilled( Event *ev )
{
	if (!CanTrigger())		return ;
	if (triggerondeath)		TriggerStuff(ev);
}

void Trigger::TriggerStuff( Event *ev )
{
	Entity *other;
	Entity *activator;
	Event *event;
	int    whatToTrigger;
	
	if (!CanTrigger()) return ;
	
	
	if (triggerondamage || triggerondeath)
	{
		// if we're triggered by damage or death, and this is inappropriate event, jump out.
		bool isActiveEvent = ( (int)*ev == (int)EV_Activate)? true : false ;
		bool isDamageEvent = ( (int)*ev == (int)EV_Damage ) ? true : false ;
		bool isKilledEvent = ( (int)*ev == (int)EV_Killed ) ? true : false ;
		if ( !isActiveEvent && !(triggerondamage && isDamageEvent) && !(triggerondeath && isKilledEvent)) return ;
	}
	
	if ((int)*ev == (int)EV_Damage)
	{
		other = ev->GetEntity(3);
	}
	else
	{
		other = ev->GetEntity( 1 );
	}
	if ( !other )
	{
		if ( ( int )*ev == ( int )EV_Activate )
		{
			other = world;
		}
		if ( !other )
		{
			return;
		}
	}
	assert( other != this );
	
	// Always respond to activate messages from the world since they're probably from
	// the "trigger" command
	if ( !respondTo( other ) && !( ( other == world || other->isSubclassOf( SpawnChain ) ) && ( ( int )*ev == ( int )EV_Activate ) ) &&
		!other->isSubclassOf( Camera ) )
	{
		return;
	}
	
	AddOtherToEntList( other );
	Event *checkEvent;
	checkEvent = new Event(EV_Trigger_CheckEntList);
	checkEvent->AddInteger( other->entnum );
	PostEvent( checkEvent , CHECK_TIME );
	
	
	//
	// if we setup an angle for this trigger, only trigger if other is within ~60 degrees of the triggers origin
	// only test for this case if we were touched, activating or killed should never go through this code
	//
	if ( other->isSubclassOf( Player ) && useTriggerDir && ( ( int )*ev == ( int )EV_Touch ) )
	{
		Vector otherFwd( 0, 0, 0 );
		
		// do special case for looking up and down
		// triggerDir.z will be set=0.0 directly, so don't bother with epsilon
		if( triggerDir.z == 0.0f )
		{
			// only consider yaw
			otherFwd[YAW] = other->client->ps.viewangles[YAW];
		}
		else
		{
			// only consider pitch
			otherFwd[PITCH] = other->client->ps.viewangles[PITCH];
		}
		otherFwd.AngleVectors( &otherFwd );
		otherFwd.normalize();
		
		float dot = otherFwd * triggerDir;
		if( dot < triggerCone )
		{
			// don't retrigger for at least a second
			trigger_time = level.time + 0.05f;
			return;
		}
	}
	
	activator = getActivator( other );
	setActivatingEntity( activator );
	
	if ( key.length() )
	{
		if ( !activator->isSubclassOf( Sentient ) )
		{
			return;
		}
		if ( !( ( (Sentient *)activator )->HasItem( key.c_str() ) ) )
		{
			qboolean    setModel;
			Item        *item;
			ClassDef		*cls;
			str         dialog;
			
			cls = FindClass( key.c_str(), &setModel );
			if ( !cls || !checkInheritance( "Item", cls->classname ) )
			{
				gi.WDPrintf( "No item named '%s'\n", key.c_str() );
				return;
			}
			item = ( Item * )cls->newInstance();
			if ( setModel )
            {
				item->setModel( key.c_str() );
            }
			item->CancelEventsOfType( EV_Item_DropToFloor );
			item->CancelEventsOfType( EV_Remove );
			item->ProcessPendingEvents();
			dialog = item->GetDialogNeeded();
			if ( dialog.length() > 1 )
            {
				activator->Sound( dialog );
            }
			else
            {
				gi.centerprintf ( activator->edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$ItemNeeded$$%s", item->getName().c_str() );
            }
			delete item;
			return;
		}
	}
	
	if ( multiFaceted )
	{
		Vector delta;
		
		delta = other->origin - origin;
		switch( multiFaceted )
		{
		case 1:
            if ( delta[ 1 ] > 0.0f )
			{
				whatToTrigger = 0;
			}
            else
			{
				whatToTrigger = 1;
			}
            break;
		case 2:
            if ( delta[ 0 ] > 0.0f )
			{
				whatToTrigger = 0;
			}
            else
			{
				whatToTrigger = 1;
			}
            break;
		case 3:
		default:
            if ( delta[ 2 ] > 0.0f )
			{
				whatToTrigger = 0;
			}
            else
			{
				whatToTrigger = 1;
			}
            break;
		}
	}
	else
	{
		whatToTrigger = 0;
	}
	
	trigger_time = level.time + wait;
	
	if ( !whatToTrigger )
	{
		event = new Event( EV_Trigger_Effect );
		event->AddEntity( activator );
		PostEvent( event, delay );
	}
	else
	{
		event = new Event( EV_Trigger_Effect_Alt );
		event->AddEntity( activator );
		PostEvent( event, delay );
	}
	
	event = new Event( EV_Trigger_ActivateTargets );
	event->AddEntity( activator );
	PostEvent( event, delay );
	
	if ( thread.length() )
	{
		// don't trigger the thread if we were triggered by the world touching us
		if ( ( activator != world ) || ( ev->GetSource() != EV_FROM_CODE ) )
		{
			event = new Event( EV_Trigger_StartThread );
			if ( activator )
            {
				event->AddEntity( activator );
            }
			PostEvent( event, delay );
		}
	}
	
	if ( count > -1 )
	{
		count--;
		if ( count < 1 )
		{
			//
			// Don't allow it to trigger anymore
			//
			trigger_time = -1;
			
			//
			// Make sure we wait until we're done triggering things before removing
			//
			if ( removable )
            {
				PostEvent( EV_Remove, delay + FRAMETIME );
            }
		}
	}
}

//
//==============================
// ActivateTargets
//
// "other" should be set to the entity that initiated the firing.
//
// Centerprints any message to the activator.
//
// Removes all entities with a targetname that match killtarget,
// so some events can remove other triggers.
//
// Search in targetname of all entities that match target
// and send EVENT_ACTIVATE to there event handler
//==============================
//
void Trigger::ActivateTargets( Event *ev )
{
	Entity	*other;
	Entity	*ent;
	Event		*event;
	const char *name;
	
	other = ev->GetEntity( 1 );
	
	if ( !other )
		other = world;
	
	if ( triggerActivated )
	{
		//
		// Entity triggered itself.  Prevent an infinite loop
		//
		ev->Error( "Entity targeting itself--Targetname '%s'", TargetName() );
		return;
	}
	
	triggerActivated = true;
	activator = other;
	
	//
	// print the message
	//
	if ( message.length() && other && ( other->isClient() || other->isSubclassOf( Camera ) ) )
	{
		// HACK HACK HACK
		// if it is a camera, pass in default player
		if ( !other->isClient() )
		{
			gi.centerprintf( &g_entities[ 0 ], CENTERPRINT_IMPORTANCE_NORMAL, message.c_str() );
		}
		else
		{
			gi.centerprintf( other->edict, CENTERPRINT_IMPORTANCE_NORMAL, message.c_str() );
		}
		if ( Noise().length() )
		{
			other->Sound( noise.c_str(), CHAN_VOICE );
		}
	}
	
	//
	// kill the killtargets
	//
	name = KillTarget();
	if ( name && strcmp( name, "" ) )
	{
		ent = NULL;
		do
		{
			ent = G_FindTarget( ent, name );
			if ( !ent )
			{
				break;
			}
			ent->PostEvent( EV_Remove, 0.0f );
		}
		while ( 1 );
	}
	
	//
	// fire targets
	//
	name = Target();
	if ( name && strcmp( name, "" ) )
	{
		ent = NULL;
		do
		{
			ent = G_FindTarget( ent, name );
			if ( !ent )
			{
				break;
			}
			
			event = new Event( EV_Activate );
			event->AddEntity( other );
			ent->ProcessEvent( event );
		}
		while ( 1 );
	}
	
	triggerActivated = false;
}

void Trigger::EventSetWait( Event *ev )
{
	wait = ev->GetFloat( 1 );
}

void Trigger::EventSetDelay( Event *ev )
{
	delay = ev->GetFloat( 1 );
}

void Trigger::EventSetKey( Event *ev )
{
	key = ev->GetString( 1 );
}

void Trigger::EventSetThread( Event *ev )
{
	thread = ev->GetString( 1 );
}

void Trigger::EventSetHealth( Event *ev )
{
	health = ev->GetFloat( 1 );
	max_health = health;
	if ( health )
	{
		takedamage = DAMAGE_YES;
		setSolidType( SOLID_BBOX );
	}
	else
	{
		setMoveType( MOVETYPE_NONE );
		setSolidType( SOLID_TRIGGER );
	}
}

void Trigger::SetTakeDamage( bool cantakedamage )
{
	if (cantakedamage)
	{
		takedamage = DAMAGE_YES ;
		setSolidType( SOLID_BBOX );
	}
	else
	{
		takedamage = DAMAGE_NO ;
		setMoveType( MOVETYPE_NONE ); // no one knows why this is here
		setSolidType( SOLID_TRIGGER );
	}
}

void Trigger::EventSetCount( Event *ev )
{
	count = ev->GetInteger( 1 );
}

void Trigger::EventSetMessage( Event *ev )
{
	SetMessage( ev->GetString( 1 ) );
}

void Trigger::SetMessage( const char *text )
{
	if ( text )
	{
		message = str( text );
	}
	else
	{
		message = "";
	}
}

str &Trigger::Message( void )
{
	return message;
}

void Trigger::EventSetNoise( Event *ev )
{
	SetNoise( ev->GetString( 1 ) );
}

void Trigger::SetNoise( const char *text )
{
	if ( text )
	{
		noise = str( text );
		//
		// cache in the sound
		//
		CacheResource( noise.c_str(), this );
	}
}

str &Trigger::Noise( void )
{
	return noise;
}

void Trigger::SetMultiFaceted( int newFacet )
{
	multiFaceted = newFacet;
}

void Trigger::SetEdgeTriggered( qboolean newEdge )
{
	edgeTriggered = newEdge;
}

int Trigger::GetMultiFaceted( void )
{
	return multiFaceted;
}

qboolean Trigger::GetEdgeTriggered( void )
{
	return edgeTriggered;
}

void Trigger::SetMultiFaceted( Event *ev )
{
	SetMultiFaceted( ev->GetInteger( 1 ) );
}

void Trigger::SetEdgeTriggered( Event *ev )
{
	SetEdgeTriggered( ev->GetBoolean( 1 ) );
}

void Trigger::SetTriggerable( Event * )
{
	triggerable = true;
}

void Trigger::SetNotTriggerable( Event * )
{
	triggerable = false;
}

void Trigger::CheckEntList(Event *ev)
{
	CancelEventsOfType(EV_Trigger_CheckEntList);
	int entNum;
	Entity *other = NULL;
	
	entNum = ev->GetInteger( 1 );   
	other = G_GetEntity(entNum );
	
	if ( !other )
		return;
	
	if (edgeTriggered && entList.NumObjects() > 0 )   
	{
		Event *checkEV;
		checkEV = new Event(EV_Trigger_CheckEntList);
		checkEV->AddInteger( entNum );
		
		PostEvent( checkEV , CHECK_TIME );
	}
		
	Entity *ent;
	Event *exitEvent;
	
	for ( int i = entList.NumObjects() ; i >= 1 ; i-- )
	{
		entNum = entList.ObjectAt( i );
		ent = NULL;
		ent = G_GetEntity( entNum );
		
		if ( ent )
		{
			if ( !IsEntityInBoundingBox( ent ) )
            {
				entList.RemoveObjectAt( i );
				exitEvent = new Event ( EV_Trigger_TriggerExit );
				exitEvent->AddEntity( ent );
				PostEvent(exitEvent, .25);
            }
		}	
	}
}

void Trigger::AddOtherToEntList(Entity *other)
{
	int entNum;
	
	if ( !other )
		return;
	for ( int i = 1 ; i <= entList.NumObjects() ; i++ )
	{
		entNum = entList.ObjectAt( i );
		if ( entNum == other->entnum )
			return;
	}
	
	entList.AddObject( other->entnum );
}

qboolean Trigger::IsEntityInBoundingBox ( Entity *ent )
{
	if ( ( ent->absmin[0] > absmax[0] ) ||
		( ent->absmin[1] > absmax[1] ) ||
		( ent->absmin[2] > absmax[2] ) ||
		( ent->absmax[0] < absmin[0] ) ||
		( ent->absmax[1] < absmin[1] ) ||
		( ent->absmax[2] < absmin[2] ) ) 
	{
		return false;
		  }
	
	return true;
}

CLASS_DECLARATION( Trigger, TouchField, NULL )
{
	{ &EV_Trigger_Effect,				&TouchField::SendEvent },

	{ NULL, NULL }
};

TouchField::TouchField()
{
	ontouch = NULL;
}

TouchField::~TouchField()
{
	delete ontouch;
	ontouch = NULL;
}

void TouchField::Setup( Entity *ownerentity, const Event &touchevent, const Vector &min, const Vector &max, int respondto )
{
	assert( ownerentity );
	if ( !ownerentity )
	{
		error( "Setup", "Null owner" );
	}
	
	owner = ownerentity;
	if ( ontouch )
	{
		delete ontouch;
	}
	ontouch	= new Event( touchevent );
	setSize( min, max );
	
	setContents( 0 );
	setSolidType( SOLID_TRIGGER );
	link();
	
	this->respondto = respondto;
}

void TouchField::SendEvent( Event *ev )
{
	Event *event;
	
	// Check if our owner is still around
	if ( owner )
	{
		event = new Event( ontouch );
		event->AddEntity( ev->GetEntity( 1 ) );
		owner->PostEvent( event, delay );
	}
	else
	{
		// Our owner is gone!  It didn't delete us!
		// Guess we're no longer needed, so remove ourself.
		PostEvent( EV_Remove, 0.0f );
	}
}

/*****************************************************************************/
/*QUAKED trigger_once (1 0 0) ? NOTOUCH x NOT_PLAYERS MONSTERS PROJECTILES SCRIPTSLAVE

Variable sized trigger. Triggers once, then removes itself.
You must set the key "target" to the name of another object in the
level that has a matching

If "health" is set, the trigger must be killed to activate it.
If "delay" is set, the trigger waits some time after activating before firing.

"targetname".  If "health" is set, the trigger must be killed to activate.

"thread" name of thread to trigger.  This can be in a different script file as well\
by using the '::' notation.

if "killtarget" is set, any objects that have a matching "target" will be
removed when the trigger is fired.

if "angle" is set, the trigger will only fire when someone is facing the
direction of the angle.
"cone" the cone in which a directed trigger can be triggered (default 60 degrees)

"key" The item needed to activate this. (default nothing)

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOTOUCH is set, trigger will not respond to touch
If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)
If SCRIPTSLAVE is set, the trigger will respond to script slaves

set "message" to text string

******************************************************************************/

CLASS_DECLARATION( Trigger, TriggerOnce, "trigger_once" )
{
	{ NULL, NULL }
};

TriggerOnce::TriggerOnce()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	//
	// no matter what, we only trigger once
	//
	count = 1;
	respondto = spawnflags ^ TRIGGER_PLAYERS;
	
	//
	// if it's not supposed to be touchable, clear the trigger
	//
	if ( spawnflags & 1 )
	{
		setSolidType( SOLID_NOT );
	}
}

/*****************************************************************************/
/*QUAKED trigger_relay (1 0 0) (-8 -8 -8) (8 8 8) x x NOT_PLAYERS MONSTERS PROJECTILES

This fixed size trigger cannot be touched, it can only be fired by other events.
It can contain killtargets, targets, delays, and messages.

If NOT_PLAYERS is set, the trigger does not respond to events triggered by players
If MONSTERS is set, the trigger will respond to events triggered by monsters
If PROJECTILES is set, the trigger will respond to events triggered by projectiles (rockets, grenades, etc.)

******************************************************************************/

CLASS_DECLARATION( Trigger, TriggerRelay, "trigger_relay" )
{
	{ &EV_Touch,   NULL },
	{ NULL,        NULL }
};

TriggerRelay::TriggerRelay()
{
	setSolidType( SOLID_NOT );
}

/*****************************************************************************/
/*QUAKED trigger_secret (1 0 0) ? NOTOUCH x NOT_PLAYERS MONSTERS PROJECTILES
Secret counter trigger.  Automatically sets and increments script variables \
level.total_secrets and level.found_secrets.

set "message" to text string

"key" The item needed to activate this. (default nothing)

if "angle" is set, the trigger will only fire when someone is facing the
direction of the angle.
"cone" the cone in which a directed trigger can be triggered (default 60 degrees)

"thread" name of thread to trigger.  This can be in a different script file as well \
by using the '::' notation.  (defaults to "global/universal_script.scr::secret")

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOTOUCH is set, trigger will not respond to touch
If NOT_PLAYERS is set, the trigger does not respond to players
If MONSTERS is set, the trigger will respond to monsters
If PROJECTILES is set, the trigger will respond to projectiles (rockets, grenades, etc.)

******************************************************************************/

CLASS_DECLARATION( TriggerOnce, TriggerSecret, "trigger_secret" )
{
	{ &EV_Trigger_Effect,		&TriggerSecret::FoundSecret },
	{ NULL, NULL }
};

TriggerSecret::TriggerSecret()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	level.total_secrets++;
	levelVars.SetVariable( "total_secrets", level.total_secrets );
	respondto = spawnflags ^ TRIGGER_PLAYERS;
	
	// set the thread to trigger when secrets are found
	thread = "global/universal_script.dfscript::secret";
}

void TriggerSecret::FoundSecret( Event * )
{
	//
	// anything that causes the trigger to fire increments the number
	// of secrets found.  This way, if the level designer triggers the
	// secret from the script, the player still gets credit for finding
	// it.  This is to prevent a secret from becoming undiscoverable.
	//
	level.found_secrets++;
	levelVars.SetVariable( "found_secrets", level.found_secrets );

	gi.centerprintf ( &g_entities[0], CENTERPRINT_IMPORTANCE_NORMAL, "$$FoundSecretArea$$" );
}

/*****************************************************************************/
/*QUAKED trigger_push (1 0 0) ? x x NOT_PLAYERS NOT_MONSTERS NOT_PROJECTILES

Pushes entities as if they were caught in a heavy wind.

"speed" indicates the rate that entities are pushed (default 1000).

"angle" indicates the direction the wind is blowing (-1 is up, -2 is down)

"key" The item needed to activate this. (default nothing)

"target" if target is set, then a velocity will be calculated based on speed

"triggerable" turn trigger on
"nottriggerable" turn trigger off

If NOT_PLAYERS is set, the trigger does not push players
If NOT_MONSTERS is set, the trigger will not push monsters
If NOT_PROJECTILES is set, the trigger will not push projectiles (rockets, grenades, etc.)

******************************************************************************/

Event EV_TriggerPush_SetPushSpeed
(
	"speed",
	EV_DEFAULT,
	"f",
	"speed",
	"Set the push speed of the TriggerPush"
);

