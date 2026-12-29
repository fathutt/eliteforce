// GAME-11: Decomposed from behaviors_general.cpp
#include "_pch_cpp.h"
#include "behavior.h"
#include "actor.h"
#include "doors.h"
#include "object.h"
#include "explosion.h"
#include "weaputils.h"
#include "player.h"
#include "behaviors_movement.h"
#include "behaviors_follow.h"

extern Container<HelperNode*> HelperNodes;
extern Event EV_Contents;
extern Event EV_HelperNodeCommand;




//==============================================================================
// Define
//==============================================================================
#define YAW_MAXIMUM                100.0f
#define TURN_THRESHOLD_MAJOR        12.0f
#define TURN_THRESHOLD_MINOR         3.0f
#define CONE_OF_FIRE                14.0f
#define MAJOR_YAW_CHANGE            10.0f
#define MAJOR_PITCH_CHANGE           8.0f



#define WORK_NODE_OCCUPIED_TIME     16.5f

#define DUCK_DISTANCE              350.0f
#define RUN_DISTANCE               90.0f

#define POINT_BLANK                 50.0f

#define MIN_POSITION_NODE_DIST      50.0f
#define MAX_POSITION_NODE_DIST     256.0f


//==============================================================================
// Helper Node Specific Defines
//==============================================================================
#define WORK_HELPER_NODE_STATE_TURN_TO_WORK       1
#define WORK_HELPER_NODE_STATE_START_ANIM         2
#define WORK_HELPER_NODE_STATE_PLAY_ANIM          3
#define WORK_HELPER_NODE_STATE_WAITING_FOR_ANIM   4
#define WORK_HELPER_NODE_STATE_FINISH             5

#define PATROL_HELPER_NODE_STATE_GET_NEXT_NODE    1
#define PATROL_HELPER_NODE_STATE_MOVING           2
#define PATROL_HELPER_NODE_STATE_AT_NODE          3
#define PATROL_HELPER_NODE_STATE_WAITING          4
#define PATROL_HELPER_NODE_STATE_WAITING_FOR_ANIM 5
#define PATROL_HELPER_NODE_STATE_FINISHED         6


//                            WarpToPosition
//==============================================================================


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, WarpToPosition, NULL )
	{
		{ &EV_Behavior_Args,			&WarpToPosition::SetArgs		},
		{ NULL,							NULL		}
	};


//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        WarpToPosition
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void WarpToPosition::SetArgs ( Event *ev)
	{
	_position = ev->GetVector( 1 );
	}


//--------------------------------------------------------------
// Name:        Begin()
// Class:       WarpToPosition
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void WarpToPosition::Begin( Actor & )
	{	
	_state = WARP_TO_POSITION_CHECK_POSITION;	
	}


//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       WarpToPosition
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t WarpToPosition::Evaluate ( Actor &self )
	{	
	switch ( _state )
		{
		case WARP_TO_POSITION_CHECK_POSITION:
			checkPosition( self );
		break;

		case WARP_TO_POSITION_WARP:
			warpToPosition( self );
		break;

		case WARP_TO_POSITION_FAILED:
			return BEHAVIOR_FAILED;
		break;

		case WARP_TO_POSITION_SUCCESS:
			return BEHAVIOR_SUCCESS;
		break;
		}

	return BEHAVIOR_EVALUATING;	
	}


//--------------------------------------------------------------
// Name:         End()
// Class:        WarpToPosition
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void WarpToPosition::End ( Actor &	)
	{
	}

//--------------------------------------------------------------
// Name:		checkPosition()
// Class:		WarpToPosition
//	
// Description:	Checks if the actor will fit in the position requested
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void WarpToPosition::checkPosition( Actor &self )
{
	trace_t trace;
	trace = G_Trace( _position + Vector( "0 0 64" ), self.mins, self.maxs, _position - Vector( "0 0 128" ), &self, self.edict->clipmask, false, "WarpToPosition" );
	_position = trace.endpos;

	if ( trace.allsolid )
		checkPositionFailed( self );		
	else
		_state = WARP_TO_POSITION_WARP;
}

//--------------------------------------------------------------
// Name:		checkPositionFailed
// Class:		WarpToPosition
//
// Description:	Failure Handler for CheckPosition -- Sets our animation
//              to idle and sets our state to FAILED
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void WarpToPosition::checkPositionFailed( Actor &self )
{
	self.SetAnim( "idle" );
	_state = WARP_TO_POSITION_FAILED;
}

//--------------------------------------------------------------
// Name:		warpToPosition()
// Class:		WarpToPosition
//
// Description:	Sets our Origin to the specified location
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void WarpToPosition::warpToPosition( Actor &self )
{
	self.setOrigin( _position );
	self.NoLerpThisFrame();
	_state = WARP_TO_POSITION_SUCCESS;
}





//==============================================================================
//                            WarpToEntity
//==============================================================================

//--------------------------------------------------------------
//
// Init Static Vars
//
//--------------------------------------------------------------
const float WarpToEntity::DIST_TO_ENTITY = 64.0f;

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, WarpToEntity, NULL )
	{
		{ &EV_Behavior_Args,			&WarpToEntity::SetArgs		},
		{ NULL,							NULL		}
	};


//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        WarpToEntity
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void WarpToEntity::SetArgs ( Event *ev)
{
	_entity = ev->GetEntity( 1 );
}


//--------------------------------------------------------------
// Name:        Begin()
// Class:       WarpToEntity
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void WarpToEntity::Begin( Actor & )
{	
	_state = WARP_TO_ENTITY_SELECT_POSITION;
	_position = POSITION_REAR;
}


//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       WarpToEntity
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t WarpToEntity::Evaluate ( Actor &self )
{	
	switch ( _state )
	{
	case WARP_TO_ENTITY_SELECT_POSITION:
		selectPosition( self );
	break;

	case WARP_TO_ENTITY_WARP:
		warpToPosition( self );
	break;

	case WARP_TO_ENTITY_FAILED:
		return BEHAVIOR_FAILED;
	break;

	case WARP_TO_ENTITY_SUCCESS:
		return BEHAVIOR_SUCCESS;
	break;
	}

	return BEHAVIOR_EVALUATING;	
}


//--------------------------------------------------------------
// Name:         End()
// Class:        WarpToEntity
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void WarpToEntity::End ( Actor &	)
{
}

//--------------------------------------------------------------
// Name:		selectPosition()
// Class:		WarpToEntity
//	
// Description:	Checks what position we should try and gets a vector
//              to pass to the WarpToPosition Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void WarpToEntity::selectPosition( Actor &self )
{
	Vector entAngles;
	Vector f,l,u;

	entAngles = _entity->angles;
	entAngles.AngleVectors( &f, &l, &u );			

	switch ( _position )
	{
	case POSITION_REAR:
		_destination = ( f * -1 ) * 64.0f;		
	break;

	case POSITION_LEFT:
		_destination = l * 64.0f;		
	break;

	case POSITION_RIGHT:
		_destination = ( l * -1 ) * 64.0f;
	break;

	case POSITION_FRONT:
		_destination = f * 64.0f;
	break;
	}

	_destination += _entity->origin;

	setupWarp( self );
	_state = WARP_TO_ENTITY_WARP;
	
}

//--------------------------------------------------------------
// Name:		setupWarp()
// Class:		WarpToEntity
//
// Description:	Sets up our Warp Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void WarpToEntity::setupWarp( Actor &self )
{
	_warp.SetPosition( _destination );
	_warp.Begin( self );
}

//--------------------------------------------------------------
// Name:		warpToPosition()
// Class:		WarpToEntity
//
// Description:	Sets our Origin to the specified location
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void WarpToEntity::warpToPosition( Actor &self )
{
	BehaviorReturnCode_t result;
	result = _warp.Evaluate( self );

	if ( result == BEHAVIOR_SUCCESS )
		{
		_state = WARP_TO_ENTITY_SUCCESS;
		return;
		}

	if ( result != BEHAVIOR_EVALUATING )
		{
		warpToPositionFailed( self );
		return;
		}
}


//--------------------------------------------------------------
// Name:		warpToPositionFailed
// Class:		WarpToEntity
//
// Description:	Failure Handler for warpToPosition -- Increments
//              us to our next position to check, or fails
//              us out right if we've exhausted all our possibilities
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void WarpToEntity::warpToPositionFailed( Actor & )
{
	_position++;

	//See if we checked all of our options
	if ( _position >= POSITION_NUMBER_OF_POSITIONS )
		{
		_state = WARP_TO_ENTITY_FAILED;
		return;
		}

	_state = WARP_TO_ENTITY_SELECT_POSITION;
}

//
//==============================================================================
//                             GotoEntity
//==============================================================================
//


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, GotoEntity, NULL )
	{
		{ &EV_Behavior_Args,			&GotoEntity::SetArgs },      
      { NULL, NULL }
	};



GotoEntity::GotoEntity()
{
	_dist = 96.0f;
}

//--------------------------------------------------------------
//
// Name:        SetArgs()
// Class:       GotoEntity
//
// Description: 
//
// Parameters:  Event *ev -- Event containing the string
//
// Returns:     None
//
//--------------------------------------------------------------
void GotoEntity::SetArgs( Event *ev )
   {
   // Set some default values here
   _dist = 96.0f;
   
   // We have to have an anim
   _anim = ev->GetString( 1 );

   if ( ev->NumArgs() > 1 )
      _dist = ev->GetFloat( 2 );
   
   }



//--------------------------------------------------------------
//
// Name:        Begin()
// Class:       GotoEntity
//
// Description: Initializes the behavior
//
// Parameters:  Actor &self -- The actor executing this behavior
//
// Returns:     None
//
//--------------------------------------------------------------
void GotoEntity::Begin( Actor &self )
	{       
    if ( _entity )
		{
		_chase.SetGoal( _entity, _dist,  self );
		_chase.Begin( self );
		}

	self.SetAnim( _anim );
	}



//--------------------------------------------------------------
//
// Name:        Evaluate()
// Class:       GotoEntity
//
// Description: Update for this behavior -- called every server frame
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     BehaviorReturnCode_t
//
//--------------------------------------------------------------
BehaviorReturnCode_t	GotoEntity::Evaluate( Actor &self )
	{  
   unsigned int chaseResult;

   if ( !_entity )
      return BEHAVIOR_FAILED;

   //self.SetAnim( _anim );
   
   chaseResult = _chase.Evaluate( self );


   // Return the appropriate code
   switch ( chaseResult )
      {
      case Steering::SUCCESS: 
         return BEHAVIOR_SUCCESS;
      break;

      case Steering::EVALUATING: 
         return BEHAVIOR_EVALUATING;
      break;

      case Steering::FAILED: 
		 self.SetAnim( "idle" );
		 SetFailureReason( "Steering returned FAILED" );
		 self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 		 
         return BEHAVIOR_FAILED;
      break;

      case Steering::FAILED_BLOCKED_BY_ENEMY: 
		  self.SetAnim( "idle" );
		  SetFailureReason( "Steering returned BLOCKED_BY_ENEMY" );
		  self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_ENEMY;
      break;

      case Steering::FAILED_BLOCKED_BY_CIVILIAN:         
		  self.SetAnim( "idle" );
		  SetFailureReason( "Steering returned BLOCKED_BY_CIVILIAN" );
		  self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_CIVILIAN;
      break;

      case Steering::FAILED_BLOCKED_BY_FRIEND: 		  
		  self.SetAnim( "idle" );
		  SetFailureReason( "Steering returned BLOCKED_BY_FRIEND" );
		  self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_FRIEND;
      break;

      case Steering::FAILED_BLOCKED_BY_TEAMMATE: 
		  self.SetAnim( "idle" );
		  SetFailureReason( "Steering returned BLOCKED_BY_TEAMMATE" );
		  self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_TEAMMATE;
      break;

      case Steering::FAILED_BLOCKED_BY_WORLD:
		  self.SetAnim( "idle" );
		  SetFailureReason( "Steering returned BLOCKED_BY_WORLD" );
		  self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_WORLD;
      break;

      case Steering::FAILED_BLOCKED_BY_DOOR: 
		  self.SetAnim( "idle" );
		  SetFailureReason( "Steering returned BLOCKED_BY_DOOR" );
		  self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_DOOR;
      break;

      case Steering::FAILED_CANNOT_GET_TO_PATH: 
		  self.AddStateFlag( STATE_FLAG_NO_PATH );
		  self.SetAnim( "idle" );
		  SetFailureReason( "Steering returned CANNOT_GET_TO_PATH" );
		  self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 
         return BEHAVIOR_FAILED_STEERING_CANNOT_GET_TO_PATH;
      break;

      case Steering::FAILED_NO_PATH: 
		  self.AddStateFlag( STATE_FLAG_NO_PATH );
			/*
		  	if ( !self.GetActorFlag(ACTOR_FLAG_DISPLAYING_FAILURE_FX) )
				{
				Event* event;
				event = new Event( EV_DisplayEffect );
				event->AddString( "electric" );
				self.ProcessEvent( event );
				self.SetActorFlag( ACTOR_FLAG_DISPLAYING_FAILURE_FX , true );				
				}
			*/

		  self.SetAnim( "idle" );
		  SetFailureReason( "Steering returned NO_PATH" );
		  self.AddStateFlag( STATE_FLAG_STEERING_FAILED );		 
         return BEHAVIOR_FAILED_STEERING_NO_PATH;
      break;

      case Steering::ERROR: 
		  self.SetAnim( "idle" );
         gi.Error( ERR_DROP, "Steering Error");         
      break;

      }

   return BEHAVIOR_EVALUATING;   
   }



//--------------------------------------------------------------
//
// Name:        End()
// Class:       GotoEntity
//
// Description: Ends this behavior -- cleans things up
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//
//--------------------------------------------------------------
void GotoEntity::End(Actor &self)
	{   
   _chase.End( self );
	}







//
//==============================================================================
//                             GotoPoint
//==============================================================================
//


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, GotoPoint, NULL )
	{
		{ &EV_Behavior_Args,			&GotoPoint::SetArgs },      
      { NULL, NULL }
	};



//--------------------------------------------------------------
//
// Name:        SetArgs()
// Class:       GotoPoint
//
// Description: 
//
// Parameters:  Event *ev -- Event containing the string
//
// Returns:     None
//
//--------------------------------------------------------------
void GotoPoint::SetArgs( Event *ev )
   {
   // Set some default values here
   dist = 96.0f;
   
   // We have to have an anim
   anim = ev->GetString( 1 );

   if ( ev->NumArgs() > 1 )
      dist = ev->GetFloat( 2 );
   
   }



//--------------------------------------------------------------
//
// Name:        Begin()
// Class:       GotoPoint
//
// Description: Initializes the behavior
//
// Parameters:  Actor &self -- The actor executing this behavior
//
// Returns:     None
//
//--------------------------------------------------------------
void GotoPoint::Begin( Actor &self )
	{       
	_chaseFailed = false;
   _chase.SetGoal( point, dist,  self );

   unsigned int testResult;
   testResult = _chase.Evaluate( self );

   if ( testResult == Steering::EVALUATING )
		self.SetAnim( anim );
   else
		{
		self.SetAnim ( "idle" );
		_chaseFailed = true;
		}
	}



//--------------------------------------------------------------
//
// Name:        Evaluate()
// Class:       GotoPoint
//
// Description: Update for this behavior -- called every server frame
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     BehaviorReturnCode_t
//
//--------------------------------------------------------------
BehaviorReturnCode_t	GotoPoint::Evaluate( Actor &self )
	{   
    unsigned int chaseResult;

   	//E3 2002 HACK LOVIN'
	if ( self.state_flags & STATE_FLAG_STUCK )
		{
		 self.SetAnim( "idle" );
		 SetFailureReason( "I'm stuck!!!!!!" );
         return BEHAVIOR_FAILED;
		}

   chaseResult = _chase.Evaluate( self );


   // Return the appropriate code
   switch ( chaseResult )
      {
      case Steering::SUCCESS: 
         return BEHAVIOR_SUCCESS;
      break;

      case Steering::EVALUATING: 
		  if ( _chaseFailed )
			{
			self.SetAnim( anim );
			_chaseFailed = false;
			}	

         return BEHAVIOR_EVALUATING;
      break;

      case Steering::FAILED: 
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED;
      break;

      case Steering::FAILED_BLOCKED_BY_ENEMY: 
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_ENEMY;
      break;

      case Steering::FAILED_BLOCKED_BY_CIVILIAN:         
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_CIVILIAN;
      break;

      case Steering::FAILED_BLOCKED_BY_FRIEND: 
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_FRIEND;
      break;

      case Steering::FAILED_BLOCKED_BY_TEAMMATE: 
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_TEAMMATE;
      break;

      case Steering::FAILED_BLOCKED_BY_WORLD:
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_WORLD;
      break;

      case Steering::FAILED_BLOCKED_BY_DOOR: 
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED_STEERING_BLOCKED_BY_DOOR;
      break;

      case Steering::FAILED_CANNOT_GET_TO_PATH: 
		  self.AddStateFlag( STATE_FLAG_NO_PATH );
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED_STEERING_CANNOT_GET_TO_PATH;
      break;

      case Steering::FAILED_NO_PATH: 
		  self.AddStateFlag( STATE_FLAG_NO_PATH );
		  self.SetAnim( "idle" );
         return BEHAVIOR_FAILED_STEERING_NO_PATH;
      break;

      case Steering::ERROR: 
		  self.SetAnim( "idle" );
         gi.Error( ERR_DROP, "Steering Error");         
      break;

      }


   return BEHAVIOR_EVALUATING;   
   }



//--------------------------------------------------------------
//
// Name:        End()
// Class:       GotoPoint
//
// Description: Ends this behavior -- cleans things up
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//
//--------------------------------------------------------------
void GotoPoint::End(Actor &self)
	{   
   _chase.End( self );
	}



//--------------------------------------------------------------
// Name:        SetEntity()
// Class:       GotoPoint
//
// Description: Mutator
//
// Parameters:  Entity *ent
//
// Returns:     None
//--------------------------------------------------------------
void GotoPoint::SetPoint( const Vector &position )
   {
   point = position;
   }



//--------------------------------------------------------------
// Name:        SetAnim()
// Class:       GotoPoint
//
// Description: Mutator
//
// Parameters:  const str &animName 
//
// Returns:     None
//--------------------------------------------------------------
void GotoPoint::SetAnim( const str &animName )
   {
   anim = animName;   
   }



//--------------------------------------------------------------
// Name:        SetDistance()
// Class:       GotoPoint
//
// Description: Mutator
//
// Parameters:  float distance
//
// Returns:     None
//--------------------------------------------------------------
void GotoPoint::SetDistance( float distance )
   {
   dist = distance;
   }


//
//==============================================================================
//                             MoveDirectlyToPoint
//==============================================================================
//


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, MoveDirectlyToPoint, NULL )
{
	{ &EV_Behavior_Args,			&MoveDirectlyToPoint::SetArgs },      
	{ NULL, NULL }
};

//--------------------------------------------------------------
//
// Name:        SetArgs()
// Class:       MoveDirectlyToPoint
//
// Description: 
//
// Parameters:  Event *ev -- Event containing the string
//
// Returns:     None
//
//--------------------------------------------------------------
void MoveDirectlyToPoint::SetArgs( Event *ev )
{
	// Set some default values here
	_dist = 96.0f;
	
	// We have to have an anim
	_anim = ev->GetString( 1 );
	
	if ( ev->NumArgs() > 1 )
		_dist = ev->GetFloat( 2 );
}

//--------------------------------------------------------------
//
// Name:        Begin()
// Class:       MoveDirectlyToPoint
//
// Description: Initializes the behavior
//
// Parameters:  Actor &self -- The actor executing this behavior
//
// Returns:     None
//
//--------------------------------------------------------------
void MoveDirectlyToPoint::Begin( Actor & )
{       
	_dist = 16.0f;
	_motion.SetRadius( _dist );
}

//--------------------------------------------------------------
//
// Name:        Evaluate()
// Class:       MoveDirectlyToPoint
//
// Description: Update for this behavior -- called every server frame
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     BehaviorReturnCode_t
//
//--------------------------------------------------------------
BehaviorReturnCode_t	MoveDirectlyToPoint::Evaluate( Actor &self )
{   
	self.SetAnim( _anim );
	
	unsigned int motionResult = _motion.Evaluate( self );
	
	
	// Return the appropriate code
	switch ( motionResult )
	{
	case Steering::SUCCESS: 
		return BEHAVIOR_SUCCESS;
		break;
		
	case Steering::EVALUATING: 
		return BEHAVIOR_EVALUATING;
		break;
	}
	
	
	return BEHAVIOR_EVALUATING;   
}

//--------------------------------------------------------------
//
// Name:        End()
// Class:       MoveDirectlyToPoint
//
// Description: Ends this behavior -- cleans things up
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//
//--------------------------------------------------------------
void MoveDirectlyToPoint::End( Actor &self )
{   
	_motion.End( self );
}

//--------------------------------------------------------------
// Name:        SetAnim()
// Class:       MoveDirectlyToPoint
//
// Description: Mutator
//
// Parameters:  const str &animName 
//
// Returns:     None
//--------------------------------------------------------------
void MoveDirectlyToPoint::SetAnim( const str &animName )
{
	_anim = animName;   
}

//--------------------------------------------------------------
// Name:        SetEntity()
// Class:       MoveDirectlyToPoint
//
// Description: Mutator
//
// Parameters:  Entity *ent
//
// Returns:     None
//--------------------------------------------------------------
void MoveDirectlyToPoint::SetPoint( const Vector &position )
{
	_motion.SetDestination( position );
}

//--------------------------------------------------------------
// Name:        SetDistance()
// Class:       MoveDirectlyToPoint
//
// Description: Mutator
//
// Parameters:  float distance
//
// Returns:     None
//--------------------------------------------------------------
void MoveDirectlyToPoint::SetDistance( const float distance )
{
	_dist = distance;
}

//==============================================================================
//                            GotoSpecified
//==============================================================================


//--------------------------------------------------------------
//
// Init Static Vars
//
//--------------------------------------------------------------
const float GotoSpecified::DIST_TO_TARGET_POSITION = 16.0f;
const float GotoSpecified::DIST_TO_TARGET_ENTITY   = 64.0f;


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, GotoSpecified, NULL )
	{
		{ &EV_Behavior_Args,			&GotoSpecified::SetArgs		},
		{ &EV_Behavior_AnimDone,		&GotoSpecified::AnimDone	},
		{ NULL,							NULL		}
	};


//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        GotoSpecified
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void GotoSpecified::SetArgs ( Event *ev)
{
	TargetList *tlist;
	PathNode   *node;
	str        parm;

	_state = GOTO_SPEC_FAILED;
	_turnAtEnd = false ;
	_maxFailures = 5;

	// Get our Animation
	_anim = ev->GetString( 1 );

	
	// Check if we were given a specific position to go to
	if ( ev->IsVectorAt( 2 ) )
		{
		_targetPosition = ev->GetVector( 2 );
		_state = GOTO_SPEC_CHASE_TARGET;
		_mode = GOTO_SPEC_CHASE_POSITION;
		}	
	// Check if we were given an entity to go to
	else if ( ev->IsEntityAt( 2 ) )
		{		
		_targetEntity = ev->GetEntity( 2 );
		_state = GOTO_SPEC_CHASE_TARGET;
		_mode = GOTO_SPEC_CHASE_ENTITY;
		}	
	else 
		{	
		// First see if we were given the target name of a pathnode
		parm = ev->GetString( 2 );
		node = thePathManager.FindNode( parm.c_str() );

		if ( node )
			{
			_targetPosition = node->origin;
			_endAngles = node->angles;
			_state = GOTO_SPEC_CHASE_TARGET;
			_mode = GOTO_SPEC_CHASE_POSITION;
			_turnAtEnd = true ;
			}
		// Now see if we were given the target name of another entity
		else
			{
			tlist = world->GetTargetList( parm );
			if (tlist->list.NumObjects() > 0 )
				{
				_targetEntity = tlist->list.ObjectAt( 1 );
				_state = GOTO_SPEC_CHASE_TARGET;
				_mode = GOTO_SPEC_CHASE_ENTITY;
				}
			else
				{
				HelperNode *helperNode;

				// Try helper nodes

				helperNode = HelperNode::GetTargetedHelperNode( parm );

				if ( helperNode )
					{
					_targetPosition = helperNode->origin;
					_endAngles = helperNode->angles;
					_state = GOTO_SPEC_CHASE_TARGET;
					_mode = GOTO_SPEC_CHASE_POSITION;
					_turnAtEnd = true;
					}
				}
			}
		}

	// See if we have any kind of headwatch target
	if ( ev->NumArgs() > 2 )
		{
		if ( ev->IsEntityAt( 3 ) )
			_headwatchTarget = ev->GetEntity( 3 );
		else
			{
			parm = ev->GetString( 3 );
			// We have a headwatch target, but we need to make sure its not set to "none"
			// that might occur if we're going to do a forceToTarget, but we don't want to 
			// headwatch anything
			if ( stricmp( parm.c_str() , "none" ) )
				{
				tlist = world->GetTargetList( parm );
				if (tlist->list.NumObjects() > 0 )
					{
					_headwatchTarget = tlist->list.ObjectAt( 1 );
					}
				}
			}

		}

	// See if we're going to try and force ourselves to the target
	if ( ev->NumArgs() > 3 )
		_forceToTarget = ev->GetBoolean( 4 );
	else
		_forceToTarget = false;

	if ( ev->NumArgs() > 4 )
		_maxFailures = ev->GetInteger( 5 );

	// Now, let's assert if our _state is still FAILED.  That basically means we didn't find
	// anything to try and goto so we need to throw up a flag
	assert ( _state != GOTO_SPEC_FAILED );

}


//--------------------------------------------------------------
// Name:		AnimDone()
// Class:		GotoSpecified
//
// Description:	Catches the Anim Done event
//
// Parameters:	Event *ev
//
// Returns:     None
//--------------------------------------------------------------
void GotoSpecified::AnimDone ( Event * )
{
}

//--------------------------------------------------------------
// Name:        Begin()
// Class:       GotoSpecified
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void GotoSpecified::Begin( Actor &self )
{
	if ( _mode == GOTO_SPEC_CHASE_POSITION )
		setupChasePosition( self );
	else if ( _mode == GOTO_SPEC_CHASE_ENTITY )
		setupChaseEntity( self );

	_moveFailures = 0;
	_holdTime = 0.0f;

	if ( _headwatchTarget )
		self.SetHeadWatchTarget( _headwatchTarget );

	_attemptedPathWarp = false;

	// Setup our TorsoAnim if we need to 
	str torsoAnim;
	self.ClearTorsoAnim();
	if ( self.combatSubsystem->HaveWeapon() )
		{
		if ( self.enemyManager->HasEnemy() )
			torsoAnim = self.combatSubsystem->GetAnimForMyWeapon( "CombatGunIdle" );
		else
			torsoAnim = self.combatSubsystem->GetAnimForMyWeapon( "IdleGunIdle" );
		}

	if ( torsoAnim.length() )
		{
		self.ClearTorsoAnim();
		self.SetAnim( torsoAnim, NULL , torso );
		}


}


//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       GotoSpecified
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t GotoSpecified::Evaluate ( Actor &self )
{	
	switch ( _state )
	{
	case GOTO_SPEC_CHASE_TARGET:
		if ( _mode == GOTO_SPEC_CHASE_POSITION )
			chasePosition( self );
		else
			chaseEntity( self );
	break;

	case GOTO_SPEC_HOLD:
		hold( self );
	break;

	case GOTO_SPEC_WARP_TO_PATH:
		warpToNearestPathNode( self );
	break;

	case GOTO_SPEC_WARP_TO_DESTINATION:
		warpToDestination( self );
	break;

	case GOTO_SPEC_SUCCESS:
		if ( _turnAtEnd )
		{
			setAngles( self );
		}
		self.SetAnim( "idle" );
		return BEHAVIOR_SUCCESS;
	break;
		
	case GOTO_SPEC_FAILED:
		self.SetAnim( "idle" );
		return BEHAVIOR_FAILED;
	break;
	}

	return BEHAVIOR_EVALUATING;	
}


//--------------------------------------------------------------
// Name:         End()
// Class:        GotoSpecified
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void GotoSpecified::End ( Actor &	)
{
}

//--------------------------------------------------------------
// Name:		setupChaseEntity()
// Class:		GotoSpecified
//
// Description:	Sets up the ChaseEntity Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::setupChaseEntity( Actor &self )
{
	_chaseEntity.SetAnim( _anim );
	_chaseEntity.SetDistance( DIST_TO_TARGET_ENTITY );
	_chaseEntity.SetEntity( self, _targetEntity );
	_chaseEntity.Begin( self );
}

//--------------------------------------------------------------
// Name:		setupChasePosition()
// Class:		GotoSpecified
//
// Description:	Sets up the ChasePosition Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::setupChasePosition( Actor &self )
{
	_chasePosition.SetAnim( _anim );
	_chasePosition.SetDistance( DIST_TO_TARGET_POSITION );
	_chasePosition.SetPoint( _targetPosition );
	_chasePosition.Begin( self );
}

//--------------------------------------------------------------
// Name:		setupWarpToPathNode()
// Class:		GotoSpecified
//
// Description:	Sets up our WarpToDestination Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::setupWarpToPathNode( Actor &self )
{
	// Find the path node nearest to us
	PathNode *goalNode = thePathManager.NearestNode( _targetPosition );
	if ( !goalNode )
		{
		_state = GOTO_SPEC_WARP_TO_DESTINATION;
		setupWarpToDestination( self );
		}
	
	_warpToPosition.SetPosition( goalNode->origin );
	_warpToPosition.Begin( self );
		
}

//--------------------------------------------------------------
// Name:		setupWarpToDestination()
// Class:		GotoSpecified
//
// Description: Based on our _mode, will set up our WarpToEntity
//              or WarpToPosition Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::setupWarpToDestination( Actor &self )
{
	if ( _mode == GOTO_SPEC_CHASE_POSITION )
		{
		_warpToPosition.SetPosition( _targetPosition );
		_warpToPosition.Begin( self );
		return;
		}
	else 
		{
		_warpToEntity.SetEntity( _targetEntity );
		_warpToPosition.Begin( self );
		return;
		}

}

//--------------------------------------------------------------
// Name:		setupHold()
// Class:		GotoSpecified
//
// Description:	Sets actor to the idle animation and sets up the hold time
//
// Parameters:  Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::setupHold( Actor &self )
{
	self.SetAnim( "idle" );
	_holdTime = level.time + G_Random() + .5f;	
}

//--------------------------------------------------------------
// Name:		chaseEntity()
// Class:		GotoSpecified
//
// Description:	Evaluates the ChaseEntity component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::chaseEntity( Actor &self )
{
	BehaviorReturnCode_t result;
	result = _chaseEntity.Evaluate( self );

	switch ( result )
		{
		case BEHAVIOR_SUCCESS:
			_state = GOTO_SPEC_SUCCESS;
			return;
		break;

		case BEHAVIOR_FAILED:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_FAILED" );
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_ENEMY:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_ENEMY");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_CIVILIAN:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_CIVILIAN");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_FRIEND:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_FRIEND");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_TEAMMATE:
			chaseFailed( self );
			SetFailureReason( "_chaseEntity returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_TEAMMATE");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_WORLD:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_WORLD");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_DOOR:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_DOOR");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_CANNOT_GET_TO_PATH:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_FAILED_STEERING_CANNOT_GET_TO_PATH");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_NO_PATH:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_FAILED_STEERING_NO_PATH");
			return;
		break;

		case BEHAVIOR_INVALID:
			chaseFailed( self );
			SetFailureReason("_chaseEntity returned BEHAVIOR_INVALID");
			return;
		break;

		default:
		break;
		}

	// We are still evaluating, which means we can clear out our failure counter
	_moveFailures = 0;
}

//--------------------------------------------------------------
// Name:		chasePosition()
// Class:		GotoSpecified
//
// Description:	Evaluates our ChasePosition component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::chasePosition( Actor &self )
{
	BehaviorReturnCode_t result;
	result = _chasePosition.Evaluate( self );

	switch ( result )
		{
		case BEHAVIOR_SUCCESS:
			_state = GOTO_SPEC_SUCCESS;
			return;
		break;

		case BEHAVIOR_FAILED:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_FAILED" );
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_ENEMY:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_ENEMY");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_CIVILIAN:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_CIVILIAN");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_FRIEND:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_FRIEND");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_TEAMMATE:
			chaseFailed( self );
			SetFailureReason( "_chasePosition returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_TEAMMATE");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_WORLD:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_WORLD");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_BLOCKED_BY_DOOR:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_FAILED_STEERING_BLOCKED_BY_DOOR");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_CANNOT_GET_TO_PATH:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_FAILED_STEERING_CANNOT_GET_TO_PATH");
			return;
		break;

		case BEHAVIOR_FAILED_STEERING_NO_PATH:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_FAILED_STEERING_NO_PATH");
			return;
		break;

		case BEHAVIOR_INVALID:
			chaseFailed( self );
			SetFailureReason("_chasePosition returned BEHAVIOR_INVALID");
			return;
		break;

		default:
		break;
		}

	// We are still evaluating, which means we can clear out our failure counter
	_moveFailures = 0;
}



//--------------------------------------------------------------
// Name:		warpToNearestPathNode()
// Class:		GotoSpecified
//
// Description:	Evaluates the WarpToPosition Component in an attempt
//              to warp us to a nearby pathnode
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::warpToNearestPathNode( Actor &self )
{
	BehaviorReturnCode_t result;
	result = _warpToPosition.Evaluate( self );

	_attemptedPathWarp = true;
	_moveFailures = 0;

	if ( result != BEHAVIOR_EVALUATING )
		{
		str tname;
		tname = self.TargetName();

		gi.WDPrintf( "=============================================================\n" );
		gi.WDPrintf( "Actor %s is failing to reach destination\n" , tname.c_str() );
		gi.WDPrintf( "=============================================================\n" );
		gi.WDPrintf( "Reported Reason\n" );
		gi.WDPrintf( "%s\n" , GetFailureReason().c_str() );
		gi.WDPrintf( "=============================================================\n" );		

		_state = GOTO_SPEC_CHASE_TARGET;
		if ( _mode == GOTO_SPEC_CHASE_POSITION )
			{
			setupChasePosition( self );			
			}
		else
			{
			setupChaseEntity( self );
			}
		}

	//_state = GOTO_SPEC_CHASE_TARGET;
}


//--------------------------------------------------------------
// Name:		warpToDestination()
// Class:		GotoSpecified
//
// Description:	Depending on our _mode, will evaluate either
//              the warpToEntity or warpToPosition component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::warpToDestination( Actor &self )
{
	BehaviorReturnCode_t result;
	result = BEHAVIOR_EVALUATING;

	if ( _mode == GOTO_SPEC_CHASE_POSITION )
		result = _warpToPosition.Evaluate( self );
	
	if ( _mode == GOTO_SPEC_CHASE_ENTITY )
		result = _warpToEntity.Evaluate( self );


	if ( result == BEHAVIOR_SUCCESS )
		{
		_state = GOTO_SPEC_SUCCESS;
		return;
		}

	if ( result != BEHAVIOR_EVALUATING )
		{
		_state = GOTO_SPEC_FAILED;
		return;
		}

}

//--------------------------------------------------------------
// Name:		hold()
// Class:		GotoSpecified
//	
// Description: Holds actor in position until the hold time has expired
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::hold( Actor &self )
{
	if ( level.time >= _holdTime )
		{
		if ( _mode == GOTO_SPEC_CHASE_POSITION )
			{
			setupChasePosition( self );
			_state = GOTO_SPEC_CHASE_TARGET ;
			}
		else
			{
			setupChaseEntity( self );	
			_state = GOTO_SPEC_CHASE_TARGET ;		
			}
		}
}


//--------------------------------------------------------------
// Name:		setAngles()
// Class:		GotoSpecified
//
// Description:	Sets the angles and animdir of the actor to _endAngles
//				_endAngles will be the angles of a pathnode -- if 
//				that is the destionation -- otherwise it will be 0 , 0 , 0
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::setAngles( Actor &self )
{
	Vector angles;
	Vector animDir;

	_endAngles.AngleVectors( &animDir );

	if ( _mode == GOTO_SPEC_CHASE_POSITION )
		{
		self.setAngles( _endAngles );
		self.movementSubsystem->setAnimDir( animDir );
		}
}

//--------------------------------------------------------------
// Name:		chaseFailed()
// Class:		GotoSpecified
//
// Description:	Failure Handler for the chase type components
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoSpecified::chaseFailed( Actor &self )
{
	str tname;
	tname = self.TargetName();

	if ( _mode == GOTO_SPEC_CHASE_POSITION )
		_chasePosition.End( self );
	else
		_chaseEntity.End( self );

	//
	// Give everybody 5 chances before bombing out
	//
	if ( _maxFailures > 0 && _moveFailures > _maxFailures )
		{
		if ( !_forceToTarget )
			{
			gi.WDPrintf( "=============================================================\n" );
			gi.WDPrintf( "Actor %s is failing to reach destination\n" , tname.c_str() );
			gi.WDPrintf( "=============================================================\n" );
			gi.WDPrintf( "Reported Reason\n" );
			gi.WDPrintf( "%s\n" , GetFailureReason().c_str() );
			gi.WDPrintf( "=============================================================\n" );		
			_state = GOTO_SPEC_FAILED;
			return;
			}

		setupWarpToPathNode( self );
		_state = GOTO_SPEC_WARP_TO_PATH;
		return;
		}

	_moveFailures++;	
	setupHold( self );
	_state = GOTO_SPEC_HOLD;
	return;	

}




