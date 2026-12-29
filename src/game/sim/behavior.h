//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/behavior.h                                    $
// $Revision:: 72                                                             $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 8:53a                                                 $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Standard class for creating AI behaviors
//

#ifndef __BEHAVIOR_H__
#define __BEHAVIOR_H__

#include "sim_local.h"
#include "entity.h"
#include "path.h"
#include "steering.h"
#include "beam.h"
#include "sentient.h"
#include "bspline.h"
#include "waypoints.h"
#include "follow_path.h"
#include "follow_path_to_point.h"
#include "follow_path_to_entity.h"

extern Event EV_Behavior_Args;
extern Event EV_Behavior_AnimDone;

class Actor;

typedef enum 
{
	BEHAVIOR_SUCCESS,
	BEHAVIOR_EVALUATING,
	BEHAVIOR_FAILED,   
	BEHAVIOR_FAILED_STEERING_BLOCKED_BY_ENEMY,
	BEHAVIOR_FAILED_STEERING_BLOCKED_BY_CIVILIAN,
	BEHAVIOR_FAILED_STEERING_BLOCKED_BY_FRIEND,
	BEHAVIOR_FAILED_STEERING_BLOCKED_BY_TEAMMATE,
	BEHAVIOR_FAILED_STEERING_BLOCKED_BY_WORLD,
	BEHAVIOR_FAILED_STEERING_BLOCKED_BY_DOOR,
	BEHAVIOR_FAILED_STEERING_CANNOT_GET_TO_PATH,
	BEHAVIOR_FAILED_STEERING_NO_PATH,
	BEHAVIOR_INVALID,
	BEHAVIOR_NUMBER_OF_RETURN_VALUES			
} BehaviorReturnCode_t;

class Behavior : public Listener
	{
	private:
		str						_failureReason;
		str						_internalStateName;
		ListenerPtr				_controller ;
		SafePtr<Actor>			_self;

	protected:
		PathNodePtr				movegoal;

	public:
		CLASS_PROTOTYPE( Behavior );

		Behavior();
		virtual void					ShowInfo( Actor &self );
		virtual void					Begin( Actor &self );
		virtual BehaviorReturnCode_t	Evaluate( Actor &self );
		virtual void					End( Actor &self );
		virtual void					Archive( Archiver &arc );

		void							SetFailureReason( const str &reason )		{ _failureReason = reason; }
		str								GetFailureReason()							{ return _failureReason;   }

		void							SetInternalStateName( const str &reason )	{ _internalStateName = reason; }
		str								GetInternalStateName()						{ return _internalStateName;   }

		Listener*						GetController( )							{ return _controller ; }
		void							SetController( Listener *controller )		{ _controller = controller ; }

		void							SetSelf( Actor* self );
		Actor*							GetSelf();
	};

inline void Behavior::Archive( Archiver &arc )
{
	Listener::Archive( arc );

	arc.ArchiveString		( &_failureReason		);
	arc.ArchiveString		( &_internalStateName	);
	arc.ArchiveSafePointer	( &_controller	);
	arc.ArchiveSafePointer	( &_self		);
	arc.ArchiveSafePointer	( &movegoal		);
}

typedef SafePtr<Behavior> BehaviorPtr;

// Shared helper used across decomposed behavior_*.cpp translation units (GAME-03).
Vector ChooseRandomDirection( Actor &self, const Vector &previousdir, float *time, int dist, qboolean use_z = false );

#endif /* __BEHAVIOR_H__ */
