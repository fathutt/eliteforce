// GAME-11: Decomposed from behaviors_general.cpp
#include "_pch_cpp.h"
#include "behavior.h"
#include "actor.h"
#include "doors.h"
#include "object.h"
#include "explosion.h"
#include "weaputils.h"
#include "player.h"
#include "behaviors_idle_util.h"
#include "behaviors_combat_assist.h"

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


//==============================================================================
//                                AlertIdle
//==============================================================================


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, AlertIdle, NULL )
	{
		{ &EV_Behavior_Args,		&AlertIdle::SetArgs },
      { &EV_Behavior_AnimDone,		&AlertIdle::AnimDone }, 
		{ NULL, NULL }
	};



//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        AlertIdle
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void AlertIdle::SetArgs ( Event *ev)
	{
	_followAnim   = ev->GetString( 1 );
	_torsoAnim	  = ev->GetString( 2 );
	_baseIdleTime = ev->GetFloat( 3 );

	if ( ev->NumArgs() > 3 )		
		_emergencyDist = ev->GetFloat( 4 );				
	else
		_emergencyDist = 600.0f;

	if ( ev->NumArgs() > 4 )
		_followDist = ev->GetFloat( 5 );
	else
		_followDist = 176.0f;

	if ( ev->NumArgs() > 5 )
		_wanderDist = ev->GetFloat( 6 );
	else
		_wanderDist = 328.0f;

	if ( !_torsoAnim.length() )
		_useTorsoAnim = false;
	else
		_useTorsoAnim = true;
	


	}



//--------------------------------------------------------------
// Name:        AnimDone()
// Class:       AlertIdle
//
// Description: Handles an animation completion
//
// Parameters:  Event *ev -- Event holding the completion notification
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::AnimDone( Event * )
   {

   }



//--------------------------------------------------------------
// Name:        Begin()
// Class:       AlertIdle
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::Begin( Actor &self )
	{
   _init( self );
	}



//--------------------------------------------------------------
// Name:        _init()
// Class:       AlertIdle
//
// Description: Initializes memeber variables
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_init( Actor &self )
   {
	// We need to make sure the actor has some form of follow target
	// so we'll ask our follow component to set that up.
	_setupFollow( self );

	_nextFollowAttempt = 0.0f;
	_nextWanderTime    = -1.0f;
	_self = &self;
	_unableToFollow = false;
	self.postureController->setPostureState( "STAND" , "STAND" );	
   _state = ALERT_IDLE_SELECT_STATE;
   }



//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       AlertIdle
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t	AlertIdle::Evaluate ( Actor &self )
	{      
	_setTorsoAnim( self );
	switch ( _state )
		{
		case ALERT_IDLE_SELECT_STATE:
			_selectState( self );
		break;

		case ALERT_IDLE_IN_THE_WAY:
			_doGetOutOfTheWay( self );
		break;

		case ALERT_IDLE_FOLLOW:			
			_doFollow( self );
		break;

		case ALERT_IDLE_WANDER:			
			_doWander( self );
		break;

		case ALERT_IDLE_HOLD:
			_hold ( self );
		break;
		}

	return BEHAVIOR_EVALUATING; 
	}



//--------------------------------------------------------------
// Name:         End()
// Class:        AlertIdle
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void AlertIdle::End ( Actor &self	)
	{
	self.SetActorFlag( ACTOR_FLAG_FOLLOWING_IN_FORMATION , false );
	}


//--------------------------------------------------------------
// Name:        _selectState()
// Class:       AlertIdle
//
// Description: Selects the state for the behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_selectState( Actor &self )
   {
	//Entity *followTarget;
	//followTarget = NULL;
	
	if ( level.time > _nextFollowAttempt )
		{
		_setupFollow( self );
		_state = ALERT_IDLE_FOLLOW;
		return;
		}

	_setupHold( self );
	_state = ALERT_IDLE_HOLD;

   }


//--------------------------------------------------------------
// Name:        _setupGetOutOfTheWay()
// Class:       AlertIdle
//
// Description: Sets up our MoveFromConeOfFire Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_setupGetOutOfTheWay( Actor &self )
	{
    self.SetAnim( "idle" );
	if ( self.checkplayerranged() )
		_getOutOfTheWay.SetAnim( "run" );
	else
		_getOutOfTheWay.SetAnim( "walk" );

	_getOutOfTheWay.Begin( self );
	}


//--------------------------------------------------------------
// Name:        _doGetOutOfTheWay()
// Class:       AlertIdle
//
// Description: Evaluates our MoveFromConeOfFire Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_doGetOutOfTheWay( Actor &self )
	{
	BehaviorReturnCode_t result;
	result = _getOutOfTheWay.Evaluate( self );

	if ( result == BEHAVIOR_SUCCESS )
		{
		self.ClearStateFlags();
		_getOutOfTheWay.End( self );
		_state = ALERT_IDLE_SELECT_STATE;
		return;
		}
	
	// If we got here, we caught a failure condition of some
	// kind
	if ( result != BEHAVIOR_EVALUATING )
		{
		self.ClearStateFlags();
		_getOutOfTheWay.End( self );
		
		self.SetAnim( "idle" );
		_setupGetOutOfTheWay( self );
		_state = ALERT_IDLE_SELECT_STATE;
		}

	}


//--------------------------------------------------------------
// Name:        _setupHold()
// Class:       AlertIdle
//
// Description: Set ourselves up to stand idle
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_setupHold( Actor &self )
	{
	self.SetAnim( "idle" );
	_setNextWanderTime( self );
	}


//--------------------------------------------------------------
// Name:        _hold()
// Class:       AlertIdle
//
// Description: Makes us hold in idle, unless we really need to
//              move
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_hold( Actor &self )
	{
	

	if ( self.checktouchedbyplayer() )
		{
		_state = ALERT_IDLE_IN_THE_WAY;
		_setupGetOutOfTheWay( self );		
		return;
		}	

	if ( !self.WithinDistance( self.followTarget.specifiedFollowTarget , _followDist ) )
		{	
		_state = ALERT_IDLE_SELECT_STATE;
		return;
		}

	if ( level.time > _nextWanderTime )
		{
		_setupWander( self );
		_state = ALERT_IDLE_WANDER;
		return;
		}

	}


//--------------------------------------------------------------
// Name:        _setupFollow()
// Class:       AlertIdle
//
// Description: Sets up our Follow In Formation Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_setupFollow( Actor &self )
	{
	_setTorsoAnim( self );

	_nextWanderTime    = -1.0f;
	//_follow.SetArgs( 192.0f, 278.0f );
	_follow.SetAnim( _followAnim );
	_follow.SetEmergencyDistance( _emergencyDist );
	_follow.SetCatchupSpeed( 25.0f );

	_follow.Begin( self );
	}


//--------------------------------------------------------------
// Name:        _doFollow()
// Class:       AlertIdle
//
// Description: Evaluates our Follow In Formation Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_doFollow( Actor &self )
	{
	BehaviorReturnCode_t result;

	if ( _checkInTheWay( self ) )
		return;

	
	if ( _follow.GetState() == FollowInFormation::FOLLOW_TARGET_STATE_FOLLOW_HOLD )
		{
		if ( _tryWander( self ) )
			return;
		}

	result = _follow.Evaluate( self );
	
	if ( result == BEHAVIOR_SUCCESS )
		{
		self.SetAnim ( "idle" );
		_follow.End( self );				
		_state = ALERT_IDLE_SELECT_STATE;
		return;
		}

	if ( result != BEHAVIOR_EVALUATING )
		{
		//gi.WDPrintf( "%d: !!!!FAILURE!!!!!!\n" , self.entnum );
		_nextFollowAttempt = level.time + 0.25f;
		_unableToFollow = true;
		_setupWander( self );
		_state = ALERT_IDLE_WANDER;

		//_state = ALERT_IDLE_SELECT_STATE;
		
		//_setupHold( self );
		//_state = ALERT_IDLE_HOLD;		
		}
	else
		_unableToFollow = false;

	}


//--------------------------------------------------------------
// Name:        _tryWander()
// Class:       AlertIdle
//
// Description: Attempts to put us in the Wander State
//
// Parameters:  Actor &self
//
// Returns:     true or false
//--------------------------------------------------------------
bool AlertIdle::_tryWander( Actor &self )
	{
	if ( _nextWanderTime < 0 )
		_setNextWanderTime( self );

	if ( !self.WithinDistance( self.followTarget.specifiedFollowTarget , _wanderDist ) )
		return false;

	if ( ( _nextWanderTime > 0 ) && ( level.time > _nextWanderTime ) )
		{
		_setupWander( self );
		_state = ALERT_IDLE_WANDER;
		return true;
		}

	return false;
	}


//--------------------------------------------------------------
// Name:         _setupWander()
// Class:        AlertIdle
//
// Description:  Sets up our MoveRandomDirection Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void AlertIdle::_setupWander( Actor &self )
	{
	_follow.End( self );
	_wander.SetAnim( "walk" );
	_wander.SetDistance( 128.0f );
	_wander.SetMinDistance( 96.0f );
	_wander.SetMode( MoveRandomDirection::RANDOM_MOVE_ANYWHERE );
	_wander.Begin( self );	
	}


//--------------------------------------------------------------
// Name:        _doWander()
// Class:       AlertIdle
//
// Description: Evaluates our MoveRandomDirection Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_doWander( Actor &self )
	{
	BehaviorReturnCode_t result;	


	if ( _checkInTheWay( self ) )
		return;

	result = _wander.Evaluate( self );

	if ( !self.WithinDistance( self.followTarget.specifiedFollowTarget , _followDist ) && !_unableToFollow)
		{	
		_state = ALERT_IDLE_SELECT_STATE;
		return;
		}


	if ( result != BEHAVIOR_EVALUATING )
		{
		self.SetAnim ( "idle" );
		_wander.End( self );			
		_setNextWanderTime( self );
		_state = ALERT_IDLE_HOLD;		
		return;
		}
		
	}


//--------------------------------------------------------------
// Name:        _setNextWanderTime()
// Class:       AlertIdle
//
// Description: Sets up our Wander Time
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_setNextWanderTime( Actor & )
	{
	_nextWanderTime = level.time + G_Random( 3.0 ) + _baseIdleTime;
	}


//--------------------------------------------------------------
// Name:        _checkInTheWay()
// Class:       AlertIdle
//
// Description: Checks our "in the way" status and changes our
//              state if appropriate
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
bool AlertIdle::_checkInTheWay( Actor &self )
	{
	if ( self.checktouchedbyplayer() )
		{
		_state = ALERT_IDLE_IN_THE_WAY;
		_setupGetOutOfTheWay( self );		
		return true;
		}

	return false;
	}


//--------------------------------------------------------------
// Name:        _setTorsoAnim()
// Class:       AlertIdle
//
// Description: Sets our Torso Animation
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void AlertIdle::_setTorsoAnim( Actor &self )
	{
	if ( _useTorsoAnim )
		self.SetAnim( _torsoAnim , NULL , torso );
	}



//

//==============================================================================
//                                    Hibernate
//==============================================================================

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, Hibernate, NULL )
	{
		{ &EV_Behavior_Args,		&Hibernate::SetArgs },
      { &EV_Behavior_AnimDone,		&Hibernate::AnimDone }, 
		{ NULL, NULL }
	};


//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        Hibernate
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void Hibernate::SetArgs ( Event *)
	{

	}



//--------------------------------------------------------------
// Name:        AnimDone()
// Class:       Hibernate
//
// Description: Handles an animation completion
//
// Parameters:  Event *ev -- Event holding the completion notification
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::AnimDone( Event * )
   {
   switch ( _state )
      {
      case HIBERNATE_START_HIBERNATE:
         _state = HIBERNATE_HIBERNATE;
      break;

	  case HIBERNATE_END_HIBERNATE:		  
		  _state = HIBERNATE_SUCCESSFUL;
	  break;

	  case HIBERNATE_WAIT:		  
		  _state = HIBERNATE_SUCCESSFUL;
	  break;

      }
   }



//--------------------------------------------------------------
// Name:        Begin()
// Class:       Hibernate
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::Begin( Actor &self )
	{
   _init( self );
	}



//--------------------------------------------------------------
// Name:        _init()
// Class:       Hibernate
//
// Description: Initializes memeber variables
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_init( Actor &self )
   {
   _nextMoveAttempt = 0.0f; 
   _moveFailures    = 0;
   
   _state = HIBERNATE_FIND_CLOSEST_NODE;
   if ( !_setupFindClosestHibernateNode( self ) )
      _setupFindClosestHibernateNodeFailed( self );
   }



//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       Hibernate
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t	Hibernate::Evaluate ( Actor &self )
	{      
   switch ( _state )
      {
      case HIBERNATE_FIND_CLOSEST_NODE:
         _findClosestHibernateNode( self );
      break;

      case HIBERNATE_MOVING_TO_NODE:
         _moveToHibernateNode( self );
      break;

      case HIBERNATE_AT_NODE:
         _atHibernateNode( self );
      break;

      case HIBERNATE_START_HIBERNATE:
         //Intentionally Empty Here
      break;

      case HIBERNATE_HIBERNATE:
         _hibernate( self );
      break;

      case HIBERNATE_END_HIBERNATE:
         _endHibernate( self );
      break;

      case HIBERNATE_HOLD:
         _hold( self );
      break;

	  case HIBERNATE_WAIT:
		  //_wait( self );
	  break;

      case HIBERNATE_SUCCESSFUL:
		  self.SetActorFlag(ACTOR_FLAG_IN_ALCOVE , false );
		  	self.ignoreHelperNode.node = _node;
         return BEHAVIOR_SUCCESS;
      break;

      case HIBERNATE_FAILED:
         _endHibernate( self );
         return BEHAVIOR_FAILED;
      break;
      }

   return BEHAVIOR_EVALUATING; 
	}


void Hibernate::_wait( Actor &self )
{
	self.SetAnim( "idle", EV_Actor_NotifyBehavior );   	
}

//--------------------------------------------------------------
// Name:         End()
// Class:        Hibernate
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void Hibernate::End ( Actor &	)
	{
   
	}



//--------------------------------------------------------------
// Name:        _setupFindClosestHibernateNode()
// Class:       Hibernate
//
// Description: Sets up the behavior for the Find Node State
//
// Parameters:  Actor &self
//
// Returns:     true or false
//--------------------------------------------------------------
bool Hibernate::_setupFindClosestHibernateNode( Actor &self )
   {
   _node = self.currentHelperNode.node;
   return true;
   }



//--------------------------------------------------------------
// Name:        _setupFindClosestHibernateNodeFailed()
// Class:       Hibernate
//
// Description: Failure Handler for _setupFindClosestWorkNode
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_setupFindClosestHibernateNodeFailed( Actor & )
   {
   _state = HIBERNATE_FAILED;
   }



//--------------------------------------------------------------
// Name:        _findClosestHibernateNode()
// Class:       Hibernate
//
// Description: Finds the closest work node
//
// Parameters:  Actor  &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_findClosestHibernateNode( Actor &self )
   {
	if ( !_node )
		_node = HelperNode::FindClosestHelperNode( self , "hibernate" , 512.0f );   

   if ( !_node )
      {
      _findClosestHibernateNodeFailed(self);
      return;
      }

   _state = HIBERNATE_MOVING_TO_NODE;
   if (!_setupMovingToHibernateNode( self ) )
      _setupMovingToHibernateNodeFailed( self );

   }



//--------------------------------------------------------------
// Name:        _findClosestHibernateNodeFailed()
// Class:       Hibernate
//
// Description: Failure Handler for _findClosestWorkNode()
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_findClosestHibernateNodeFailed( Actor & )
   {
   _state = HIBERNATE_FAILED;
   }



//--------------------------------------------------------------
// Name:        _setupMovingToHibernateNode()
// Class:       Hibernate
//
// Description: Sets up Behavior to Move To Work Node
//
// Parameters:  Actor &self
//
// Returns:     true or false
//--------------------------------------------------------------
bool Hibernate::_setupMovingToHibernateNode( Actor &self )
   {
   _gotoHelperNode.SetDistance( 16.0f );
   _gotoHelperNode.SetAnim( "walk" );
   _gotoHelperNode.SetPoint( _node->origin );
   _gotoHelperNode.Begin( self );

   return true;
   }



//--------------------------------------------------------------
// Name:        _setupMovingToHibernateNodeFailed()
// Class:       Hibernate
//
// Description: Failure Handler for _setupMovingToWorkNode
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_setupMovingToHibernateNodeFailed( Actor & )
   {
   _state = HIBERNATE_FAILED;
   }



//--------------------------------------------------------------
// Name:        _moveToHibernateNode()
// Class:       Hibernate
//
// Description: Moves to a work node
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_moveToHibernateNode( Actor &self )
   {
   BehaviorReturnCode_t moveResult;

   moveResult = _gotoHelperNode.Evaluate( self );
   
   if ( moveResult == BEHAVIOR_SUCCESS )
      {
      _nextMoveAttempt = 0.0f;
      _moveFailures    = 0;
      _state = HIBERNATE_AT_NODE;
      if ( !_setupAtHibernateNode( self ) )
         _setupAtHibernateNodeFailed( self );

      }  
   else if ( moveResult == BEHAVIOR_FAILED )
      {
      _moveToHibernateNodeFailed( self );
      }
   }



//--------------------------------------------------------------
// Name:        _moveToHibernateNodeFailed()
// Class:       Hibernate
//
// Description: Failure Handler for _moveToWorkNode()
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_moveToHibernateNodeFailed( Actor &self )
   {
   _moveFailures++;

   if ( _moveFailures > 10 )
      {
      _state = HIBERNATE_FAILED;
      }
   else
      {
      _state = HIBERNATE_HOLD;
      if ( !_setupHold( self ) )
         _setupHoldFailed( self );
      }

   }



//--------------------------------------------------------------
// Name:        _setupAtHibernateNode()
// Class:       Hibernate
//
// Description: Sets up behavior for AtWorkNode
//
// Parameters:  Actor &self
//
// Returns:     true or false
//--------------------------------------------------------------
bool Hibernate::_setupAtHibernateNode( Actor &self )
   {
   Vector nodeAngles;

   
   nodeAngles = _node->angles;
	
	self.movementSubsystem->setAnimDir( nodeAngles );					
   self.setAngles( nodeAngles );

   return true;
   }



//--------------------------------------------------------------
// Name:        _setupAtHibernateNodeFailed()
// Class:       Hibernate
//
// Description: Failure Handler for _setupAtWork()
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_setupAtHibernateNodeFailed( Actor & )
   {
   _state = HIBERNATE_FAILED;
   }


//--------------------------------------------------------------
// Name:        _atHibernateNode()
// Class:       Hibernate
//
// Description: Determines how to work
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_atHibernateNode( Actor &self )
   {
   _node->RunEntryThread();
   _state = HIBERNATE_START_HIBERNATE;

   //Snap ourselves into place
   self.setOrigin( _node->origin );
   _startHibernate( self );
   }



//--------------------------------------------------------------
// Name:        _setupHold()
// Class:       Hibernate
//
// Description: Sets up behavior to hold
//
// Parameters:  Actor &self
//
// Returns:     true or false
//--------------------------------------------------------------
bool Hibernate::_setupHold( Actor &self )
   {
   self.SetAnim( "idle" );
   _nextMoveAttempt = level.time + 0.5f + G_Random();
   return true;
   }



//--------------------------------------------------------------
// Name:        _setupHoldFailed()
// Class:       Hibernate
//
// Description: Failure Handler for _setupHold()
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_setupHoldFailed( Actor & )
   {
   _state = HIBERNATE_FAILED;
   }



//--------------------------------------------------------------
// Name:        _hold()
// Class:       Hibernate    
//
// Description: Holds the Actor in place
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Hibernate::_hold( Actor &self )
   {
   if ( level.time > _nextMoveAttempt )
      {
      _state = HIBERNATE_MOVING_TO_NODE;
      if ( !_setupMovingToHibernateNode( self ) )
         _setupMovingToHibernateNodeFailed( self );
      }
    
   }

void Hibernate::_startHibernate( Actor &self )
   {
   self.SetAnim( "alcove_deactivate", EV_Actor_NotifyBehavior );
   }

void Hibernate::_hibernate( Actor &self )
   {
	float tendencyToHibernate = self.personality->GetTendency( "hibernate" );
      
    if ( G_Random() > tendencyToHibernate )
		{		
		_state = HIBERNATE_END_HIBERNATE;
		}

   self.SetAnim( "alcove_idle", EV_Actor_NotifyBehavior );
   }

void Hibernate::_endHibernate( Actor &self )
   {
   self.SetAnim( "alcove_activate", EV_Actor_NotifyBehavior );    
   _state = HIBERNATE_WAIT;
   }





//==============================================================================
//                                    GotoLiftPosition
//==============================================================================

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, GotoLiftPosition, NULL )
	{
		{ &EV_Behavior_Args,		&GotoLiftPosition::SetArgs		},
		{ &EV_Behavior_AnimDone,	&GotoLiftPosition::AnimDone	}, 
		{ NULL, NULL }
	};


//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        GotoLiftPosition
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void GotoLiftPosition::SetArgs ( Event *)
	{
	}



//--------------------------------------------------------------
// Name:        AnimDone()
// Class:       GotoLiftPosition
//
// Description: Handles an animation completion
//
// Parameters:  Event *ev -- Event holding the completion notification
//
// Returns:     None
//--------------------------------------------------------------
void GotoLiftPosition::AnimDone( Event * )
   {
   }



//--------------------------------------------------------------
// Name:        Begin()
// Class:       GotoLiftPosition
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void GotoLiftPosition::Begin( Actor &self )
	{
	_init( self );
	}



//--------------------------------------------------------------
// Name:        _init()
// Class:       GotoLiftPosition
//
// Description: Initializes memeber variables
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void GotoLiftPosition::_init( Actor &self )
	{
	_nextMoveAttempt	= 0.0f; 
	_moveFailures		= 0;
	_node				= NULL;

	FindNodes( self );
	_state				= GLP_FIND_NODE;   
	}



//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       GotoLiftPosition
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     BehaviorReturnCode_t Return Code
//--------------------------------------------------------------
BehaviorReturnCode_t	GotoLiftPosition::Evaluate ( Actor &self )
	{      
	switch ( _state )
		{
		case GLP_FIND_NODE:
			_findLiftNode( self );
		break;

		case GLP_MOVING_TO_NODE:
			_moveToLiftNode( self );
		break;

		case GLP_MOVE_FAILED:
			_moveToLiftNodeFailed( self );
		break;

		case GLP_AT_NODE:
			_atLiftNode( self );
		break;

		case GLP_SUCCESSFUL:
			return BEHAVIOR_SUCCESS;
		break;

		case GLP_FAILED:
			return BEHAVIOR_FAILED;
		break;
		}

	return BEHAVIOR_EVALUATING; 
	}



//--------------------------------------------------------------
// Name:         End()
// Class:        GotoLiftPosition
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void GotoLiftPosition::End ( Actor &	)
	{
	if ( _node )
		_node->UnreserveNode();

	_availableNodes.ClearObjectList();
	_attemptedNodes.ClearObjectList();
	}


//--------------------------------------------------------------
// Name:		_findLiftNode()
// Class:		GotoLiftPosition
//
// Description:	Finds a good lift node position, based on priority
//              and the currentCallVolume on the player
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_findLiftNode( Actor &self )
	{
	Player *player;
	player = GetPlayer( 0 );

	if ( !player )
		{
		_state = GLP_FAILED;
		return;
		}

	//Search Through available nodes, and make sure that we haven't put it in our attempted list
	HelperNode* theNode;
	HelperNode* checkNode;
	HelperNode* liftNode;
	bool alreadyTriedNode;
	int i, j;

	liftNode = NULL;
	for( i = 1 ; i <= _availableNodes.NumObjects(); i++ )
		{
			theNode = _availableNodes.ObjectAt(i);
			
			//First check if its in our attempted list
			alreadyTriedNode = false;		
			for ( j = 1 ; j <= _attemptedNodes.NumObjects() ; j++ )
				{
				checkNode = _attemptedNodes.ObjectAt(j);
				if ( checkNode == theNode )
					{
					alreadyTriedNode = true;
					break;
					}
				}

			if ( alreadyTriedNode ) continue;

			liftNode = theNode;
		}
		
	
	if ( !liftNode )
		{
		_state = GLP_FAILED;
		return;
		}

	_node = liftNode;
	_node->ReserveNode();
	_setupMovingToLiftNode( self );
	_state = GLP_MOVING_TO_NODE;
	}

//--------------------------------------------------------------
// Name:		_setupMovingToLiftNode()
// Class:		GotoLiftPosition
//
// Description:	Sets up our GotoPoint Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_setupMovingToLiftNode( Actor &self )
	{
	_gotoHelperNode.SetAnim( "run" );
	_gotoHelperNode.SetDistance( 16.0f );
	_gotoHelperNode.SetPoint( _node->origin );
	_gotoHelperNode.Begin( self );
	}

//--------------------------------------------------------------
// Name:		_moveToLiftNode()
// Class:		GotoLiftPosition
//
// Description:	Evaluates our MoveToPoint Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_moveToLiftNode( Actor &self )
	{
	BehaviorReturnCode_t result;
	result = _gotoHelperNode.Evaluate( self );

	if ( result == BEHAVIOR_FAILED )
		{
		_setupMoveToLiftFailed( self );
		_state = GLP_MOVE_FAILED;		
		return;
		}

	if ( result == BEHAVIOR_SUCCESS )
		{
		_setupAtLiftNode( self );
		_state = GLP_AT_NODE;
		return;
		}

	if ( result == BEHAVIOR_FAILED_STEERING_NO_PATH )
		{
		if ( !self.GetActorFlag(ACTOR_FLAG_IN_CALL_VOLUME) )
			{
			_setupMoveToLiftFailed(self);
			_state = GLP_MOVE_FAILED;
			}			
		}
		
	}

//--------------------------------------------------------------
// Name:		_setupMoveToLiftFailed()
// Class:		GotoLiftPosition
//
// Description:	Failure Handler 
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_setupMoveToLiftFailed( Actor &self )
	{
	self.SetAnim( "idle" );
	_moveFailures++;
	_nextMoveAttempt = level.time + G_Random() + 0.5f;
	}

//--------------------------------------------------------------
// Name:		_moveToLiftNodeFailed()
// Class:		GotoLiftPosition
//
// Description:	Depending on the failure count, will either try warping
//              the actor to a convient pathnode, or warping it
//              all the way to the position
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_moveToLiftNodeFailed( Actor &self )
	{
	if ( level.time > _nextMoveAttempt && !self.GetActorFlag(ACTOR_FLAG_IN_CALL_VOLUME) )
		{

		/*if ( _moveFailures > 5 )
			_warpToLiftNode( self );
		else if ( _moveFailures > 3 )
			_warpToPathNode( self );
		*/
		_moveFailures++;
		if ( _moveFailures > 5 )
			{
			_attemptedNodes.AddObject(_node);
			_findLiftNode(self);

			_setupMovingToLiftNode( self );
			_state = GLP_MOVING_TO_NODE;
			}
		}
	}

//--------------------------------------------------------------
// Name:		_setupAtLiftNode()
// Class:		GotoLiftPosition
//
// Description:	Sets us in the idle animation
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_setupAtLiftNode( Actor &self )
	{
	self.SetAnim( "idle" );
	_node->RunEntryThread();
	}

//--------------------------------------------------------------
// Name:		_atLiftNode()
// Class:		GotoLiftPosition
//
// Description:	Holds us in position until the player
//              is no longer in the call volume
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_atLiftNode( Actor &self )
	{
	//Check Player Range for Sanity as sometimes the trigger call volume fails to 
	//catch the player leaving -- It sucks, but it happens, this is bit of jazz here
	//is for bullet proofing.
	if ( self.checkSpecifiedFollowTargetOutOfRange() )
		self.SetActorFlag( ACTOR_FLAG_PLAYER_IN_CALL_VOLUME, false );
	
	if ( !self.GetActorFlag( ACTOR_FLAG_PLAYER_IN_CALL_VOLUME ) )
		_state = GLP_SUCCESSFUL;
	}

//--------------------------------------------------------------
// Name:		_warpToLift
// Class:		GotoLiftPosition
//
// Description:	Sets our origin to the lift node's origin.
//              We will likely need to modify this in the future
//              to do a trace and verify that the position is 
//              clear
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_warpToLiftNode( Actor &self )
	{
	self.setOrigin( _node->origin );
	_setupAtLiftNode( self );
	_state = GLP_AT_NODE;
	}

//--------------------------------------------------------------
// Name:		_warpToPathNode()
// Class:		GotoLiftPosition
//
// Description:	Sets our origin to the pathnode nearest to us.
//              Hopefully this will be enough to all pathfinding
//              to find a good route
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void GotoLiftPosition::_warpToPathNode( Actor &self )
	{
	// Find the path node nearest to us
	PathNode *goalNode = thePathManager.NearestNode( self.origin );
	if ( !goalNode )
		_warpToLiftNode( self );

	}

void GotoLiftPosition::FindNodes(Actor &self )
{
	Player* player = GetPlayer(0);
	str volumeName = player->GetCurrentCallVolume();
	HelperNode* node;
	int nodeID;
	
	for ( int i = 1 ; i <= HelperNodes.NumObjects() ; i++ )
	{   
		node = NULL;
		node = HelperNodes.ObjectAt( i );
		nodeID = node->GetID();
		
		if ( nodeID != -1 && nodeID != self.currentHelperNode.nodeID )
			continue;
		
		if ( node->isReserved() )
			continue;
		
		if ( node->isOfType(NODETYPE_CUSTOM))
		{
			str type;
			type = node->GetCustomType();
			
			if ( !stricmp(type.c_str() , "lift" ) && !stricmp(node->target, volumeName.c_str() ) )
			{
				_availableNodes.AddObject(node);
			}
			
		}		
	}
}




























/*

//==============================================================================
//                            Template
//==============================================================================


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, Template, NULL )
	{
		{ &EV_Behavior_Args,			SetArgs		},
		{ &EV_Behavior_AnimDone,		AnimDone	},
		{ NULL,							NULL		}
	};


//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        Template
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void Template::SetArgs ( Event *ev)
	{
	}


//--------------------------------------------------------------
// Name:        Begin()
// Class:       Template
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void MoveFromConeOfFire::Begin( Actor &self )
	{	
	}


//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       Template
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t Template::Evaluate ( Actor &self )
	{	
	return BEHAVIOR_EVALUATING;	
	}


//--------------------------------------------------------------
// Name:         End()
// Class:        Template
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void MoveFromConeOfFire::End ( Actor &self	)
	{
	}


*/

