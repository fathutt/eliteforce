// GAME-11: Decomposed from misc.cpp
#include "_pch_cpp.h"
#include "entity.h"
#include "trigger.h"
#include "explosion.h"
#include "misc.h"
#include "navigate.h"
#include "specialfx.h"
#include "player.h"
#include "g_utils.h"
#include "weaputils.h"
#include <qcommon/gameplaymanager.h>

Event EV_UseAnim_Reset
(
	"_reset",
	EV_CODEONLY,
	NULL,
	NULL,
	"Reset's the Use Anim after it has no longer been touched."
);
Event EV_UseAnim_Thread
(
	"thread",
	EV_SCRIPTONLY,
	"s",
	"label",
	"Sets which thread to use when this UseAnim is triggered."
);
Event EV_UseAnim_Count
(
	"count",
	EV_DEFAULT,
	"i",
	"newCount",
	"Sets how many times the UseAnim can be triggered."
);
Event EV_UseAnim_TriggerTarget
(
	"triggertarget",
	EV_SCRIPTONLY,
	"s",
	"targetname",
	"Sets what should be triggered, when this UseAnim is triggered."
);
Event EV_UseAnim_SetAnim
(
	"anim",
	EV_DEFAULT,
	"s",
	"animName",
	"set the animation to use for player."
);
Event EV_UseAnim_SetKey
(
	"key",
	EV_SCRIPTONLY,
	"s",
	"keyName",
	"set the key needed to make this UseAnim function."
);
Event EV_UseAnim_SetState
(
	"state",
	EV_CHEAT,
	"s",
	"stateName",
	"set the state to use for the player."
);
Event EV_UseAnim_SetCamera
(
	"camera",
	EV_SCRIPTONLY,
	"s",
	"cameraPosition",
	"set the camera to use when in this animation.\n"
	"topdown, behind, front, side, behind_fixed, side_left, side_right"
);
Event EV_UseAnim_SetNumLoops
(
	"num_loops",
	EV_DEFAULT,
	"i",
	"loopCount",
	"set the number of times to loop an animation per use."
);

Event EV_UseAnim_SetDelay
(
	"delay",
	EV_DEFAULT,
	"f",
	"delayTime",
	"how long it takes for the UseAnim to be retriggered once you leave it."
);
Event EV_UseAnim_SetActionType
(
	"action_type",
	EV_DEFAULT,
	"S",
	"actionType",
	"Action type (kick, ignite, etc)"
);

CLASS_DECLARATION( Entity, UseAnim, "func_useanim" )
{
	{ &EV_Use,								NULL },
	{ &EV_Touch,							&UseAnim::Touched },
	{ &EV_UseAnim_Reset,					&UseAnim::Reset },
	{ &EV_UseAnim_Thread,					&UseAnim::SetThread },
	{ &EV_UseAnim_TriggerTarget,			&UseAnim::SetTriggerTarget },
	{ &EV_UseAnim_Count,					&UseAnim::SetCount },
	{ &EV_UseAnim_SetAnim,					&UseAnim::SetAnim },
	{ &EV_UseAnim_SetState,					&UseAnim::SetState },
	{ &EV_UseAnim_SetKey,					&UseAnim::SetKey },
	{ &EV_UseAnim_SetNumLoops,				&UseAnim::SetNumLoops },
	{ &EV_UseAnim_SetCamera,				&UseAnim::SetCamera },
	{ &EV_UseAnim_SetActionType,			&UseAnim::SetActionType },

	{ NULL, NULL }
};

UseAnim::UseAnim()
{
	if ( LoadingSavegame )
	{
		return;
	}
	
	setMoveType( MOVETYPE_NONE );
	
	anim = "stand_use";
	num_loops = 1;
	hideModel();
	
	//
	// make it not solid unless we want it touchable
	//
	if ( !( spawnflags & 2 ) )
	{
		setSolidType( SOLID_BBOX );
		setContents( CONTENTS_BODY );
	}
	else
	{
		setSolidType( SOLID_TRIGGER );
		edict->svflags |= SVF_NOCLIENT;
	}
	
	// by default this can activated infinitely
	count = -1;
	// clear out the triggertarget
	triggertarget = "";
	// clear out the thread
	thread = "";
	// set the default delay
	delay = 3;
	// initialize the last time the door was triggered
	last_active_time = -delay;
	// initially its not active
	active = 0;
	// set the default camera to be side view
	camera = "behind";
	//
	// only make it visible if so desired
	//
	if ( spawnflags & 1 )
	{
		PostEvent( EV_Show, EV_POSTSPAWN );
	}
}

void UseAnim::Touched( Event *ev )
{
	Entity               *other;
	
	if ( active && ( !( spawnflags & 4 ) ) )
	{
		CancelEventsOfType( EV_UseAnim_Reset );
		PostEvent( EV_UseAnim_Reset, 0.25f );
		return;
	}
	
	// don't retrigger to soon
	if ( level.time < last_active_time )
		return;
	
	other = ev->GetEntity( 1 );
	if ( other->isSubclassOf( Player ) )
	{
		( ( Player * ) other )->TouchedUseAnim( this );
	}
}

bool UseAnim::canBeUsed( Entity * activator )
{
	Entity *dest;
	
	// if this is no longer usable, return false
	if ( !count )
	{
		return false;
	}
	
	// don't retrigger to soon
	if ( level.time < last_active_time )
	{
		return false;
	}
	
	if ( key.length() )
	{
		if ( !activator->isSubclassOf( Sentient ) )
		{
			return false;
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
				return true;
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
			if ( dialog.length() > 0 )
            {
				activator->Sound( dialog );
            }
			else
            {
				gi.centerprintf ( activator->edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$ItemNeeded$$%s", item->getName().c_str() );
            }
			delete item;
			
			// don't retrigger for 5 seconds
			last_active_time = level.time + 5.0f;
			return false;
		}
		else
		{
			return true;
		}
	}
	
	if ( isSubclassOf( TouchAnim ) )
	{
		return true;
	}
	
	dest = G_FindTarget( NULL, Target() );
	if ( !dest || !dest->isSubclassOf( UseAnimDestination ) )
	{
		warning( "UseAnim", "Couldn't find destination\n" );
		return false;
	}
	
	return true;
}

bool UseAnim::GetInformation( const Entity *, Vector *org, Vector *angles, str *animation, int *loopcount,
		str *state, str *camera )
{
	Entity		         *dest;
	UseAnimDestination   *uadest;
	
	// if this is no longer usable, return false
	if ( !count )
	{
		return false;
	}
	
	dest = G_FindTarget( NULL, Target() );
	
	if ( !dest || !dest->isSubclassOf( UseAnimDestination ) )
	{
		// grab the information from this entity instead
		// set the destination origin
		*org = origin;
		// set the destination angles
		*angles = this->angles;
		// set the desination animation
		*animation = anim;
		// set the number of loops
		*loopcount = num_loops;
		// get the state if necessary
		*state = this->state;
		// set the camera
		*camera = this->camera;
	}
	else
	{
		uadest = ( UseAnimDestination * )dest;
		
		// set the destination origin
		*org = uadest->origin;
		// set the destination angles
		*angles = uadest->angles;
		// set the desination animation
		*animation = uadest->GetAnim();
		// set the number of loops
		*loopcount = uadest->GetNumLoops();
		// get the state if necessary
		*state = uadest->GetState();
		// set the camera
		*camera = this->camera;
	}
	
	
	// make this guy active
	active = true;
	
	// if this is a TouchAnim see if it is linked to another TouchAnim
	if ( isSubclassOf( TouchAnim ) )
	{
		dest = NULL;
		do {
			dest = G_FindTarget( dest, Target() );
			if ( dest )
            {
				if ( dest->isSubclassOf( UseAnim ) )
				{
					// make our linked UseAnim's active as well
					( ( UseAnim * )dest )->active = true;
				}
            }
			else
            {
				break;
            }
		}
		while( 1 );
	}
	//
	// decrement the use
	//
	if ( count > 0 )
	{
		count--;
	}
	
	return true;
}

void UseAnim::TriggerTargets( Entity *activator )
{
	//
	// fire off our trigger target if appropriate
	//
	if ( triggertarget.length() )
	{
		Event  *event;
		Entity *ent;
		
		ent = NULL;
		do
		{
			ent = G_FindTarget( ent, triggertarget.c_str() );
			if ( !ent )
			{
				break;
			}
			event = new Event( EV_Activate );
			event->AddEntity( activator );
			ent->PostEvent( event, 0.0f );
		}
		while ( 1 );
	}
	
	//
	// fire off a thread if necessary
	//
	if ( thread.length() )
	{
		if ( !ExecuteThread( thread ) )
		{
			warning( "TriggerTargets", "Null game script" );
		}
	}
}

void UseAnim::Reset( Event * )
{
	//
	// find out if our triggertarget is of type door and only reset if the door is closed
	//
	if ( triggertarget.length() )
	{
		Entity *ent;
		
		ent = NULL;
		do
		{
			ent = G_FindTarget( ent, triggertarget.c_str() );
			if ( !ent )
			{
				break;
			}
			if ( ent->isSubclassOf( Door ) )
            {
				if ( !( ( Door * )ent )->isCompletelyClosed() )
				{
					CancelEventsOfType( EV_UseAnim_Reset );
					PostEvent( EV_UseAnim_Reset, 0.25f );
					//
					// wait for a little bit
					//
					return;
				}
            }
		}
		while ( 1 );
	}
	
	active = false;
	last_active_time = level.time + delay;
	
	// if this is a TouchAnim see if it is linked to another TouchAnim
	if ( isSubclassOf( TouchAnim ) )
	{
		Entity *dest;
		
		dest = NULL;
		do {
			dest = G_FindTarget( dest, Target() );
			if ( dest )
            {
				if ( dest->isSubclassOf( UseAnim ) )
				{
					// make our linked UseAnim's reset as well
					( ( UseAnim * )dest )->active = false;
					( ( UseAnim * )dest )->last_active_time = level.time + delay;
				}
            }
			else
            {
				break;
            }
		}
		while( 1 );
	}
}

void UseAnim::SetThread( Event *ev )
{
	thread = ev->GetString( 1 );
}

void UseAnim::SetActionType( Event *ev )
{
	action_type = ev->GetString( 1 );
}

void UseAnim::SetDelay( Event *ev )
{
	delay = ev->GetFloat( 1 );
}

void UseAnim::SetTriggerTarget( Event *ev )
{
	triggertarget = ev->GetString( 1 );
}

void UseAnim::SetCount( Event *ev )
{
	count = ev->GetInteger( 1 );
}

void UseAnim::SetAnim( Event *ev )
{
	anim = ev->GetString( 1 );
}

void UseAnim::SetState( Event *ev )
{
	state = ev->GetString( 1 );
}

void UseAnim::SetKey( Event *ev )
{
	key = ev->GetString( 1 );
}

void UseAnim::SetCamera( Event *ev )
{
	camera = ev->GetString( 1 );
}

void UseAnim::SetNumLoops( Event *ev )
{
	num_loops = ev->GetInteger( 1 );
}


CLASS_DECLARATION( UseAnim, TouchAnim, "func_touchanim" )
{
	{ NULL, NULL }
};

TouchAnim::TouchAnim()
{
	if ( LoadingSavegame )
	{
		return;
	}
	
	spawnflags |= 2;
	
	if ( spawnflags & 8 )
	{
		setSize( Vector(-32, -32, 0), Vector(32, 32, 96) );
	}
	else
	{
		setSize( Vector(-16, -16, 0), Vector(16, 16, 96) );
	}
	
	setSolidType( SOLID_TRIGGER );
	edict->svflags |= SVF_NOCLIENT;
}

/*****************************************************************************/
/*       func_useanimdest (0 0.25 0.5) (0 0 0) (0 0 0)

Point func_useanim's at these.

The player will be lerped to this position and this orientation
and placed into the specified animation

"anim" specifies the animation that the player should be in.
"state" instead of an animation, sets a state the player should go into
"camera" camera position to use when player is in animation
"num_loops" number of animation loops to play.


******************************************************************************/

CLASS_DECLARATION( Entity, UseAnimDestination, "func_useanimdest" )
{
	{ &EV_UseAnim_SetAnim,						&UseAnimDestination::SetAnim },
	{ &EV_UseAnim_SetState,						&UseAnimDestination::SetState },
	{ &EV_UseAnim_SetNumLoops,					&UseAnimDestination::SetNumLoops },

	{ NULL, NULL }
};

UseAnimDestination::UseAnimDestination()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	//
	// default animation to use
	//
	anim = "stand_use";
	num_loops = 1;
	setSolidType( SOLID_NOT );
	hideModel();
}

void UseAnimDestination::SetAnim( Event *ev )
{
	anim = ev->GetString( 1 );
}

void UseAnimDestination::SetState( Event *ev )
{
	state = ev->GetString( 1 );
}

str UseAnimDestination::GetAnim( void )
{
	return anim;
}

str UseAnimDestination::GetState( void )
{
	return state;
}

void UseAnimDestination::SetNumLoops( Event *ev )
{
	num_loops = ev->GetInteger( 1 );
}

int UseAnimDestination::GetNumLoops( void )
{
	return num_loops;
}

Event EV_UseObject_MoveThread
(
	"move_thread",
	EV_SCRIPTONLY,
	"s",
	"label",
	"Sets which move thread to use when this UseObject has finshed looping."
);
Event EV_UseObject_StopThread
(
	"stop_thread",
	EV_SCRIPTONLY,
	"s",
	"label",
	"Sets which stop thread to use when this UseObject is finished."
);
Event EV_UseObject_ResetThread
(
	"reset_thread",
	EV_SCRIPTONLY,
	"s",
	"label",
	"Sets which thread to call when resetting."
);
Event EV_UseObject_Count
(
	"count",
	EV_DEFAULT,
	"i",
	"newCount",
	"Sets how many times the UseObject can be triggered."
);
Event EV_UseObject_Cone
(
	"cone",
	EV_SCRIPTONLY,
	"f",
	"newCone",
	"Sets the cone in angles of where the Useobject can be used."
);
Event EV_UseObject_Offset
(
	"offset",
	EV_DEFAULT,
	"v",
	"newOffset",
	"Sets the offset to use for this UseObject."
);
Event EV_UseObject_YawOffset
(
	"yaw_offset",
	EV_DEFAULT,
	"f",
	"newYawOffset",
	"Sets the yaw offset to use for this UseObject."
);
Event EV_UseObject_State
(
	"state",
	EV_DEFAULT,
	"s",
	"newState",
	"Sets the state to use for this UseObject."
);
Event EV_UseObject_StateBackwards
(
	"state_backwards",
	EV_DEFAULT,
	"s",
	"newState",
	"Sets the backward state to use for this UseObject."
);
Event EV_UseObject_TriggerTarget
(
	"triggertarget",
	EV_SCRIPTONLY,
	"s",
	"targetname",
	"Sets what should be triggered, when this UseObject is triggered."
);
Event EV_UseObject_ResetTime
(
	"reset_time",
	EV_DEFAULT,
	"f",
	"newResetTime",
	"Sets the time it takes for the UseObject to reset itself."
);
Event EV_UseObject_DamageType
(
	"damage_type",
	EV_DEFAULT,
	"s",
	"newDamageType",
	"Sets what kind of damage is needed to activate the trigger."
);
Event EV_UseObject_Reset
(
	"_useobject_reset",
	EV_CODEONLY,
	NULL,
	NULL,
	"Resets the useobject to the start state after a certain amount of time."
);
Event EV_UseObject_Resetting
(
	"_useobject_resetting",
	EV_CODEONLY,
	NULL,
	NULL,
	"Intermediate function for useobject reset."
);
Event EV_UseObject_DamageTriggered
(
	"_useobject_damagetriggered",
	EV_CODEONLY,
	"e",
	"activator",
	"Intermediate function for when the useobject was triggered by damage."
);
Event EV_UseObject_Activate
(
	"activate",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Allow the useobject to be used."
);
Event EV_UseObject_Deactivate
(
	"deactivate",
	EV_SCRIPTONLY,
	NULL,
	NULL,
	"Do not allow the useobject to be used."
);
Event EV_UseObject_UseMaterial
(
	"usematerial",
	EV_DEFAULT,
	"s",
	"nameOfUseMaterial",
	"the name of the material that glows when active."
);
Event EV_UseObject_SetActiveState
(
	"_setactivestate",
	EV_CODEONLY,
	NULL,
	NULL,
	"event that sets up the proper skin for the useobject."
);
Event EV_UseObject_SetActionType
(
	"action_type",
	EV_DEFAULT,
	"S",
	"actionType",
	"The type of action (kick, ignite, etc)"
);
Event EV_UseObject_MoveThePlayer
(
	"movetheplayer",
	EV_DEFAULT,
	NULL,
	NULL,
	"Attempt to move the player to the UseObject location."
);

#define MULTI_STATE     ( 1 << 0 )

/*****************************************************************************/
/*QUAKED func_useobject (0 0.5 0) ? MULTI-STATE

Allows you to setup a special object that places the player into a specific state
sequence.  Primarily used for levers and cranks.

Object starts out in the "start" animation, when used the following occurs:

It is determined whether or not the player is in the right position to activate
the object, if it is, the player is moved to the exact offset and angle specified
by "offset" and "yaw_offset".  The right position is determined by a dot product
with "offset" and "yaw_offset".  The "cone" parameter controls the cone in which the
object can be triggered. Once the player is in the right position, the player is placed
into "state" and the "move" animation is played. Once the player animation ends, the
"move_thread" will be called.  If the use button is continued to be held down and count
is not finite, the animation will be continued to be played until the use key is held
down.  Once the use key is let go, the "stop" animation will be played on the lever and
the "stop_thread" will be called.

"activate" - turns the useobject on
"deactivate" - turns the useobject off
"offset" - vector offset of where the player should stand
"state" - state to go into when used
"state_backwards" - what state to use when reversing the object
"yaw_offset" - what direction the player should be facing when using the object
"cone" - the cone in which the object can be used
"count" - how many times this should trigger (default -1, infinite)
"move_thread" - thread that is fired when the object has cycled one animation
"stop_thread" - thread that is fired when the object has finished animating
"reset_thread" - thread that is fired when the object is resetting itself
"reset_time" - the time it takes for the object to reset, (default 0, it doesn't)
"triggertarget" - target to trigger when finished animating, if reset_time is set, target
will be fired again when resetting
"damage_type" - if set, can be triggered by using a weapon to activate it.  If set to "all",
any damage will activate it.
"action_type" - sets the type of action to perform (for icon display).

MULTI-STATE - the object has two different states and must be used each time to set the state
when multi state is active, the reset_thread is called instead of stop_thread.  All UseObjects
have two states on and off.  When reset_time is set, the object will automatically return to the
off state after a preset amount of time.  When multi-state is set this must be done manually.

******************************************************************************/

CLASS_DECLARATION( Entity, UseObject, "func_useobject" )
{
	{ &EV_Use,										NULL },
	{ &EV_UseObject_MoveThread,   					&UseObject::SetMoveThread },
	{ &EV_UseObject_StopThread,						&UseObject::SetStopThread },
	{ &EV_UseObject_ResetThread,					&UseObject::SetResetThread },
	{ &EV_UseObject_TriggerTarget,					&UseObject::SetTriggerTarget },
	{ &EV_UseObject_Offset,							&UseObject::SetOffset },
	{ &EV_UseObject_YawOffset,						&UseObject::SetYawOffset },
	{ &EV_UseObject_Count,							&UseObject::SetCount },
	{ &EV_UseObject_Cone,							&UseObject::SetCone },
	{ &EV_UseObject_State,							&UseObject::SetState },
	{ &EV_UseObject_StateBackwards,					&UseObject::SetBackwardsState },
	{ &EV_UseObject_ResetTime,						&UseObject::SetResetTime },
	{ &EV_UseObject_Reset,							&UseObject::Reset },
	{ &EV_UseObject_DamageType,						&UseObject::DamageType },
	{ &EV_UseObject_Resetting,						&UseObject::Resetting },
	{ &EV_UseObject_DamageTriggered,				&UseObject::DamageTriggered },
	{ &EV_Damage,									&UseObject::DamageFunc },
	{ &EV_UseObject_Activate,						&UseObject::ActivateEvent },
	{ &EV_UseObject_Deactivate,						&UseObject::DeactivateEvent },
	{ &EV_UseObject_UseMaterial,					&UseObject::UseMaterialEvent },
	{ &EV_UseObject_SetActiveState,					&UseObject::SetActiveState },
	{ &EV_UseObject_SetActionType,					&UseObject::SetActionType },
	{ &EV_UseObject_MoveThePlayer,					&UseObject::MoveThePlayer },

	{ NULL, NULL }
};

UseObject::UseObject()
{
	Event * e;
	
	animate = new Animate( this );
	
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	setMoveType( MOVETYPE_NONE );
	setSolidType( SOLID_BBOX );
	setContents( CONTENTS_BODY );
	
	// make sure the bounds get rotated with the object
	flags |= FL_ROTATEDBOUNDS;
	// by default this can activated infinitely
	count = -1;
	// clear out the triggertarget
	triggertarget = "";
	// clear out the move thread
	move_thread = "";
	// clear out the stop thread
	stop_thread = "";
	// clear out the reset thread
	reset_thread = "";
	// clear out the damage type, by default useobjects do not respond to damage
	damage_type = MOD_NONE;
	// turn on damage taking ability
	takedamage = DAMAGE_YES;
	// give it some health
	health = 100.0f;
	// set the default yaw offset
	yaw_offset = 0.0f;
	// set the cone
	cone = (float)cos( DEG2RAD( 90.0f ) );
	// set the state
	state = "";
	// set the backwards state
	state_backwards = "";
	// clear out the reset_time
	reset_time = 0;
	// clear out the object state
	objectState = 0;
	// the useobject is active by default
	active = true;
	movetheplayer = false;
	
	// start off in the start animation
	e = new Event( EV_Anim );
	e->AddString( "start" );
	PostEvent( e, 0.0f );
	PostEvent( EV_Show, 0.0f );
	// setup our skins once we are spawned
	PostEvent( EV_UseObject_SetActiveState, 0.0f );
	
	look_at_me = true;
}

void UseObject::SetActiveState( Event * )
{
	if ( !useMaterial.length() )
	{
		return;
	}
	
	if ( active && count )
	{
		SurfaceCommand( useMaterial.c_str(), "+skin1" );
	}
	else
	{
		SurfaceCommand( useMaterial.c_str(), "-skin1" );
	}
	if ( objectState )
	{
		SurfaceCommand( useMaterial.c_str(), "+skin2" );
	}
	else
	{
		SurfaceCommand( useMaterial.c_str(), "-skin2" );
	}
}

void UseObject::SetMoveThread( Event *ev )
{
	move_thread = ev->GetString( 1 );
}

void UseObject::MoveThePlayer( Event *)
{
	movetheplayer = true;
}

void UseObject::SetStopThread( Event *ev )
{
	stop_thread = ev->GetString( 1 );
}

void UseObject::SetResetThread( Event *ev )
{
	reset_thread = ev->GetString( 1 );
}

void UseObject::ActivateEvent( Event * )
{
	active = true;
	PostEvent( EV_UseObject_SetActiveState, 0.0f );
}

void UseObject::DeactivateEvent( Event * )
{
	active = false;
	PostEvent( EV_UseObject_SetActiveState, 0.0f );
}

void UseObject::SetTriggerTarget( Event *ev )
{
	triggertarget = ev->GetString( 1 );
}

void UseObject::SetOffset( Event *ev )
{
	offset = ev->GetVector( 1 );
}

void UseObject::SetYawOffset( Event *ev )
{
	yaw_offset = ev->GetFloat( 1 );
}

void UseObject::SetCount( Event *ev )
{
	count = ev->GetInteger( 1 );
}

void UseObject::SetCone( Event *ev )
{
	cone = (float)cos( DEG2RAD( ev->GetFloat( 1 ) ) );
}

void UseObject::SetState( Event *ev )
{
	state = ev->GetString( 1 );
}

void UseObject::SetBackwardsState( Event *ev )
{
	state_backwards = ev->GetString( 1 );
}

void UseObject::UseMaterialEvent( Event *ev )
{
	useMaterial = ev->GetString( 1 );
}

void UseObject::SetResetTime( Event *ev )
{
	reset_time = ev->GetFloat( 1 );
}

void UseObject::Reset( Event * )
{
	animate->RandomAnimate( "move_backward", EV_UseObject_Resetting );
}

void UseObject::Resetting( Event * )
{
	SetActiveState( NULL );
	animate->RandomAnimate( "start" );
	
	setSolidType( SOLID_BBOX );
	setContents( CONTENTS_BODY );
	
	// reset the count
	count = 1;
	
	//
	// fire off our trigger target if appropriate
	//
	if ( triggertarget.length() )
	{
		Event  *event;
		Entity *ent;
		
		ent = NULL;
		do
		{
			ent = G_FindTarget( ent, triggertarget.c_str() );
			if ( !ent )
			{
				break;
			}
			event = new Event( EV_Activate );
			event->AddEntity( this );
			ent->PostEvent( event, 0.0f );
		}
		while ( 1 );
	}
	
	//
	// fire off a thread if necessary
	//
	if ( reset_thread.length() )
	{
		if ( !ExecuteThread( reset_thread ) )
		{
			warning( "Resetting", "Null game script" );
		}
	}
}

bool UseObject::canBeUsed( const Vector &, const Vector &dir )
{
	float    dot;
	Vector   forward;
	Vector   diff;
	Vector   ang;
	
	// see if it is active
	if ( !active )
	{
		return false;
	}
	
	// if this is no longer usable, return false
	if ( !count )
	{
		return false;
	}
	
	// convert our yawoffset to a vector
	ang = vec_zero;
	ang[ YAW ] = angles[ YAW ] + yaw_offset;
	ang.AngleVectors( &forward );
	dot = forward * dir;
	if ( dot < cone )
	{
		return false;
	}
	
	/*
	// convert our offset to a vector in worldspace
	forward = getLocalVector( offset );
	forward.normalize();
	diff = org - origin;
	//   diff = origin - org;
	diff.normalize();
	dot = forward * dir;
	if ( dot < cone )
	{
		return false;
	}
	*/
	
	return true;
}

void UseObject::DamageFunc( Event *ev )
{
	Event			*e;
	Entity		*attacker;
	int         mod;
	
	// if this is no longer usable, return false
	if ( !count )
	{
		return;
	}
	
	// what kind of damage hit us
	mod = ev->GetInteger( 9 );
	
	// if we don't respond to any kind of damage, and our damage types do not match, return
	if ( !MOD_matches( mod, damage_type ) )
	{
		return;
	}
	
	// get the attacker
	attacker = ev->GetEntity( 3 );
	
	//
	// decrement the use
	//
	if ( count > 0 )
	{
		count--;
		if ( !count )
		{
			setSolidType( SOLID_NOT );
			setContents( 0 );
		}
	}
	// setup our damage triggered event
	e = new Event( EV_UseObject_DamageTriggered );
	// add our attacker
	e->AddEntity( attacker );
	// start up the object with our special event
	Start( e );
}

void UseObject::DamageTriggered( Event * ev )
{
	// grab the attacker from our event
	Stop( ev->GetEntity( 1 ) );
}

void UseObject::Setup( const Entity *, Vector *org, Vector *ang, str *newstate )
{
	if ( ( spawnflags & MULTI_STATE ) && objectState )
	{
		*newstate = state_backwards;
	}
	else
	{
		*newstate = state;
	}
	
	// convert our offset to a vector in worldspace
	MatrixTransformVector( offset, orientation, *org );
	*org += origin;
	
	*ang = angles;
	ang->y += yaw_offset;
	
	//
	// decrement the use
	//
	if ( count > 0 )
	{
		count--;
		if ( !count )
		{
			setSolidType( SOLID_NOT );
			setContents( 0 );
		}
	}
}

void UseObject::Start( Event * ev )
{
	//
	// fire off the move_thread
	//
	if ( move_thread.length() )
	{
		if ( !ExecuteThread( move_thread ) )
		{
			warning( "Start", "Null game script" );
		}
	}
	
	if ( ( spawnflags & MULTI_STATE ) && objectState )
	{
		animate->RandomAnimate( "move_backward", ev );
	}
	else
	{
		animate->RandomAnimate( "move", ev );
	}
	SetActiveState( NULL );
}

bool UseObject::Loop( void )
{
	if ( !count )
		return false;
	
	return true;
}

void UseObject::Stop( Entity *activator )
{
	if ( ( spawnflags & MULTI_STATE ) && objectState )
	{
		animate->RandomAnimate( "start" );
	}
	else
	{
		animate->RandomAnimate( "stop" );
	}
	
	//
	// fire off our trigger target if appropriate
	//
	if ( triggertarget.length() )
	{
		Event  *event;
		Entity *ent;
		
		ent = NULL;
		do
		{
			ent = G_FindTarget( ent, triggertarget.c_str() );
			if ( !ent )
			{
				break;
			}
			event = new Event( EV_Activate );
			event->AddEntity( activator );
			ent->PostEvent( event, 0.0f );
		}
		while ( 1 );
	}
	
	//
	// fire off a thread if necessary
	//
	if ( ( spawnflags & MULTI_STATE ) && objectState )
	{
		if ( reset_thread.length() )
		{
			if ( !ExecuteThread( reset_thread ) )
            {
				warning( "Stop", "Null game script" );
            }
		}
	}
	else
	{
		if ( stop_thread.length() )
		{
			if ( !ExecuteThread( stop_thread ) )
            {
				warning( "Stop", "Null game script" );
            }
		}
	}
	
	// toggle the state
	objectState ^= 1;
	
	if ( reset_time )
	{
		count = 0;
		PostEvent( EV_UseObject_Reset, reset_time );
	}
	
	SetActiveState( NULL );
}

void UseObject::SetActionType( Event *ev )
{
	action_type = ev->GetString( 1 );
}

/*****************************************************************************/
/*QUAKED info_waypoint (0 0.5 0) (-8 -8 -8) (8 8 8)

Used as a positioning device for objects

******************************************************************************/

CLASS_DECLARATION( Entity, Waypoint, "info_waypoint" )
{
	{ NULL, NULL }
};


/*****************************************************************************/
// TossObject
/*****************************************************************************/

Event EV_TossObject_SetBounceSound
(
	"bouncesound",
	EV_DEFAULT,
	"s",
	"sound",
	"When bouncing, what sound to play on impact"
);
Event EV_TossObject_SetBounceSoundChance
(
	"bouncesoundchance",
	EV_DEFAULT,
	"f[0,1]",
	"chance",
	"When bouncing, the chance that the bounce sound will be played"
);

CLASS_DECLARATION( Entity, TossObject, "TossObject" )
{
	{ &EV_Touch,									&TossObject::Touch },
	{ &EV_Stop,										&TossObject::Stop },
	{ &EV_TossObject_SetBounceSound,				&TossObject::SetBounceSound },
	{ &EV_TossObject_SetBounceSoundChance,			&TossObject::SetBounceSoundChance },

	{ NULL, NULL }
};

TossObject::TossObject()
{
	animate = new Animate( this );
	
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	setMoveType( MOVETYPE_GIB );
	setSolidType( SOLID_NOT );
	bouncesound        = "";
	bouncesoundchance  = 1.0f;
}

TossObject::TossObject( const str &model )
{
	animate = new Animate( this );
	
	setMoveType( MOVETYPE_GIB );
	setSolidType( SOLID_NOT );
	bouncesound        = "";
	bouncesoundchance  = 1.0f;
	setModel( model );
}

void TossObject::SetBounceSound( const str &bounce )
{
	bouncesound = bounce;
}

void TossObject::SetBounceSound( Event *ev )
{
	bouncesound = ev->GetString( 1 );
}

void TossObject::SetBounceSoundChance( float chance )
{
	bouncesoundchance = chance;
}

void TossObject::SetBounceSoundChance( Event *ev )
{
	bouncesoundchance = ev->GetFloat( 1 );
}

void TossObject::Stop( Event * )
{
	setMoveType( MOVETYPE_NONE );
	setSolidType( SOLID_NOT );
	// cancel the previous fade out command
	CancelEventsOfType( EV_FadeOut );
	PostEvent( EV_FadeOut, 7.0f + G_Random( 5.0f ) );
	setAngles( Vector(0, 0, 0) );
	animate->RandomAnimate( "landed" );
}

void TossObject::Touch( Event *ev )
{
	Entity * ent;
	
	ent = ev->GetEntity( 1 );
	
	// only touch the world
	if ( !ent || ( ent != world ) )
	{
		return;
	}
	//
	// every time we bounce try to go back to our nominal angles
	//
	setAngles( angles * 0.5f );
	
	if ( bouncesound.length() )
	{
		if ( G_Random( 1.0f ) < bouncesoundchance )
		{
			Sound( bouncesound );
		}
	}
}

void TossObject::SetVelocity( float severity )
{
	setSolidType( SOLID_BBOX );
	velocity[0] = 100.0f * crandom();
	velocity[1] = 100.0f * crandom();
	velocity[2] = 200.0f + 100.0f * random();
	
	avelocity = Vector( G_Random( 600.0f ), G_Random( 600.0f ), G_Random( 600.0f ) );
	
	velocity *= severity;
	
	if (velocity[0] < -400.0f)
		velocity[0] = -400.0f;
	else if (velocity[0] > 400.0f)
		velocity[0] = 400.0f;
	if (velocity[1] < -400.0f)
		velocity[1] = -400.0f;
	else if (velocity[1] > 400.0f)
		velocity[1] = 400.0f;
	if (velocity[2] < 200.0f)
		velocity[2] = 200.0f;	// always some upwards
	else if (velocity[2] > 600.0f)
		velocity[2] = 600.0f;
	animate->RandomAnimate( "idle" );
	// we give it 8 seconds to fall, if not it will get faded out
	PostEvent( EV_FadeOut, 8.0f );
}

/*****************************************************************************/
/*QUAKED func_pushobject (0.75 0.75 0.75) ?

Pushable object

"dmg" how much damage to cause when blocked.  (default 2)
"pushsound" Sound to play when object is pushed (default is none)

******************************************************************************/

Event EV_PushObject_Start
(
	"start",
	EV_DEFAULT,
	NULL,
	NULL,
	"Sets up the pushobject."
);
Event EV_PushObject_SetDamage
(
	"dmg",
	EV_DEFAULT,
	"i",
	"damage",
	"Set the damage."
);
Event EV_PushObject_SetPushSound
(
	"pushsound",
	EV_DEFAULT,
	"s",
	"sound",
	"Set the pushing sound"
);

CLASS_DECLARATION( Entity, PushObject, "func_pushobject" )
{
	{ &EV_PushObject_Start,							&PushObject::Start },
	{ &EV_Blocked,									&PushObject::BlockFunc },
	{ &EV_PushObject_SetDamage,						&PushObject::SetDamage },
	{ &EV_PushObject_SetPushSound,					&PushObject::SetPushSound },
	{ &EV_SetGameplayDamage,						&PushObject::setDamage },

	{ NULL, NULL }
};

PushObject::PushObject()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	dmg					= 2;
	attack_finished   = 0;
	
	pushsound = "object_slide";
	
	PostEvent( EV_PushObject_Start, EV_POSTSPAWN );
}

//--------------------------------------------------------------
//
// Name:			setDamage
// Class:			PushObject
//
// Description:		This function acts as a filter to the real function.
//					It gets data from the database, and then passes it
//					along to the original event.  This is here as an attempt
//					to sway people into using the database standard instead of
//					hardcoded numbers.
//
// Parameters:		Event *ev
//						str -- The value keyword from the database (low, medium, high, etc).
//
// Returns:			None
//
//--------------------------------------------------------------
void PushObject::setDamage( Event *ev )
{
	if ( ev->NumArgs() < 1 )
		return;

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();	
	if ( !gpm->hasFormula("OffensiveDamage") )
		return;

	str damagestr = ev->GetString( 1 );
	float damagemod = 1.0f;
	if ( gpm->getDefine(damagestr) != "" )
		damagemod = Q_atof(gpm->getDefine(damagestr));
	GameplayFormulaData fd(this, 0, 0, "");
	float finaldamage = gpm->calculate("OffensiveDamage", fd, damagemod);
	Event *newev = new Event(EV_PushObject_SetDamage);
	newev->AddInteger((int)finaldamage);
	ProcessEvent(newev);
}

void PushObject::SetPushSound( Event *ev )
{
	pushsound = ev->GetString( 1 );
}

void PushObject::Start( Event * )
{
	// make sure that this touches triggers
	flags |= FL_TOUCH_TRIGGERS;
	edict->clipmask = MASK_SOLID;
	setSolidType( SOLID_BSP );
	setMoveType( MOVETYPE_PUSH );
	
	// fix the bounding box so that the object isn't stuck in the ground
	setSize( mins + Vector( 1.0f, 1.0f, 2.0f ), maxs - Vector( 1.0f, 1.0f, 1.0f ) );
}

qboolean PushObject::canPush( const Vector &dir )
{
	trace_t trace;
	
	Vector end( origin.x + dir.x, origin.y + dir.y, origin.z );
	
	trace = G_Trace( origin, mins, maxs, end, this, MASK_DEADSOLID, false, "PushObject::Push" );
	return ( !trace.startsolid && ( trace.fraction == 1.0f ) );
}

qboolean PushObject::Push( Entity *pusher, const Vector &move )
{
	trace_t trace;
	
	if ( pushsound.length() )
	{
		if ( !edict->s.loopSound )
		{
			LoopSound( pushsound );
			PostEvent( EV_StopLoopSound, level.frametime * 5.0f );
		}
	}
	
	Vector end( origin.x + move.x, origin.y + move.y, origin.z );
	
	trace = G_Trace( origin, mins, maxs, end, this, MASK_DEADSOLID, false, "PushObject::Push" );
	if ( !trace.startsolid && ( trace.fraction > 0.0f ) )
	{
		owner = pusher;
		
		G_PushMove( this, trace.endpos - origin, vec_zero );
		
		if ( edict->s.loopSound )
			PostponeEvent( EV_StopLoopSound, level.frametime );
		
		return true;
	}
	
	return false;
}

Entity *PushObject::getOwner( void )
{
	return ( Entity * )owner;
}

void PushObject::BlockFunc( Event *ev )
{
	Entity *other;
	
	if ( ( dmg != 0 ) && ( level.time >= attack_finished ) )
	{
		attack_finished = level.time + 0.5f;
		other = ev->GetEntity( 1 );
		if ( other != owner )
		{
			other->Damage( this, this, dmg, origin, vec_zero, vec_zero, 0, 0, MOD_CRUSH );
		}
	}
}

void PushObject::SetDamage( Event *ev )
{
	dmg = ev->GetInteger( 1 );
}

