// GAME-11: Decomposed from behaviors_general.cpp
#include "_pch_cpp.h"
#include "behavior.h"
#include "actor.h"
#include "doors.h"
#include "object.h"
#include "explosion.h"
#include "weaputils.h"
#include "player.h"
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


//==============================================================================
//                            MoveFromConeOfFire
//==============================================================================


//--------------------------------------------------------------
//
// Init Static Vars
//
//--------------------------------------------------------------
const float MoveFromConeOfFire::CONE_OF_FIRE_RADIUS = 500.0f;



//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, MoveFromConeOfFire, NULL )
	{
		{ &EV_Behavior_Args,			&MoveFromConeOfFire::SetArgs },
		{ NULL,							NULL	}
	};


//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        MoveFromConeOfFire
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void MoveFromConeOfFire::SetArgs ( Event *ev)
	{
	if ( ev->NumArgs() > 0 )
		_anim = ev->GetString( 1 );   
	}


//--------------------------------------------------------------
// Name:        Begin()
// Class:       MoveFromConeOfFire
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void MoveFromConeOfFire::Begin( Actor &self )
	{	
	Vector dir;

	movegoal = NULL;	
	
	dir = self.movementSubsystem->getAnimDir();
	dir = dir.toAngles();
	self.setAngles( dir );
   
	_nextsearch = 0.0f;
	_torsoAnim = "";

	_state = MOVE_FCOF_SEARCHING_FOR_SPOT;
	_stuckOnPlayer = false;
	_nextToObstacle = false;

	_chase.SetAnim( _anim );
	_chase.SetDistance( 16.0f );   
	_oldTurnSpeed = self.movementSubsystem->getTurnSpeed();
	self.movementSubsystem->setTurnSpeed( 360.0f );
	}


//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       MoveFromConeOfFire
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t MoveFromConeOfFire::Evaluate ( Actor &self )
	{	
	if ( _stuckOnPlayer )
		return BEHAVIOR_FAILED;
/*
	if ( g_showactortrace )
		{
		G_DebugLine( self.origin , _left, 1.0f, 0.0f, 1.0f, 1.0f );
		G_DebugLine( self.origin , _right, 1.0f, 0.0f, 1.0f, 1.0f );
		G_DebugLine( self.origin , _destination , 1.0f ,1.0f , 1.0f, 1.0f );
		}
*/

	switch ( _state )
		{
		case MOVE_FCOF_SEARCHING_FOR_SPOT:
			_setDirectionVectors(self);                     
		break;

		case MOVE_FCOF_STATE_FOUND_SPOT:
			_foundDestination( self );
		break;

		case MOVE_FCOF_STATE_NO_SPOT:			
			_noDestination( self );
		break;

		case MOVE_FCOF_STATE_SEARCHING_FOR_NODE:
			_searchForNode( self );
		break;

		case MOVE_FCOF_STATE_FOUND_NODE :
			_foundDestination( self );
		break;

		case MOVE_FCOF_SUCCESS:
			return BEHAVIOR_SUCCESS;
		break;

		case MOVE_FCOF_FAILED:
			return BEHAVIOR_FAILED;
		break;
		}

	return BEHAVIOR_EVALUATING;
	
	}


//--------------------------------------------------------------
// Name:         End()
// Class:        MoveFromConeOfFire
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void MoveFromConeOfFire::End ( Actor &self	)
	{
	_chase.End( self );
	self.movementSubsystem->setTurnSpeed( _oldTurnSpeed ); 
	self.movementSubsystem->setMovingBackwards( false );
	self.movementSubsystem->setAdjustAnimDir( true );
	}


//--------------------------------------------------------------
// Name:        _setDirectionVectors()
// Class:       MoveFromConeOfFire
//
// Description: Determines where we are going to go
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void MoveFromConeOfFire::_setDirectionVectors(Actor &self)
   {
	float	dot;
	Vector	selfToPlayer;
	Vector	playerAngles;   
	Player *player;   
   
	player = GetPlayer( 0 );
	assert( player );
   
	// Get our Direction Vectors set up   
	selfToPlayer = self.origin - player->origin;
	playerAngles = player->GetVAngles();
   
	playerAngles[PITCH] = 0.0f;
	playerAngles[ROLL]  = 0.0f;
	playerAngles.AngleVectors( NULL , &_left , NULL );
	assert( fSmallEnough( _left.z, fEpsilon()) );

	const Vector startPos = self.origin;
   //startPos.z += 32;

	// Check if we're left or right of the player
	dot = DotProduct( selfToPlayer, _left );

	_right = _left * -1;

	_right *= 75.0f;
	_right += startPos;

	_left *= 75.0f;
	_left += startPos;

	_right.z = startPos.z;
	_left.z = startPos.z;

     
	if ( dot <= 0 )
		{
		// Go Right First            
		if ( !_checkDesiredMovement( self , startPos , _right ) )
			{
			gi.WDPrintf( "=============================\n" );
			gi.WDPrintf( "Right Failed, trying Left\n" );
			gi.WDPrintf( "Anim = %s\n" , _anim.c_str() );
			gi.WDPrintf( "=============================\n" );

			if ( _nextToObstacle )
				{
				_state = MOVE_FCOF_FAILED;
				return; 
				}

			//Well, no luck there, let's try left
			//if ( !_checkDesiredMovement( self , startPos , _left ) )
			//	{
			//	_state = MOVE_FCOF_FAILED;
			//	return; 
			//	}
			
			_state = MOVE_FCOF_FAILED;
			return; 

			}
		}
	else
		{
		// Go Left First                  
		if ( !_checkDesiredMovement( self , startPos , _left ) )
			{
			gi.WDPrintf( "=============================\n" );
			gi.WDPrintf( "Left Failed, trying Right\n" );
			gi.WDPrintf( "Anim = %s\n" , _anim.c_str() );
			gi.WDPrintf( "=============================\n" );

			if ( _nextToObstacle )
				{
				_state = MOVE_FCOF_FAILED;
				return; 
				}


			//Well, no luck there, let's try left
			//if ( !_checkDesiredMovement( self , startPos , _right ) )
			//	{
			//	_state = MOVE_FCOF_FAILED;
			//	return; 
			//	}
			_state = MOVE_FCOF_FAILED;
			return; 
			}  
		}

	_chase.Begin( self );
   }


//--------------------------------------------------------------
// Name:        _checkDesiredMovement()
// Class:       MoveFromConeOfFire
//
// Description: Checks if the desired movement is possibe
//
// Parameters:  Actor &self
//              const Vector &startPos,
//              const Vector &endPos
//
// Returns:     true or false
//--------------------------------------------------------------
bool MoveFromConeOfFire::_checkDesiredMovement( Actor &self , const Vector &startPos , const Vector &endPos )
	{
	trace_t trace;

	trace = G_Trace( startPos, self.mins, self.maxs, endPos, &self, self.edict->clipmask, false, "MoveFromConeOfFire: Right Direction Test" );      
	//G_DebugLine( startPos, endPos,      1.0f, 0.0f, 1.0f, 1.0f );

	// See if we're stuck on the player
	if ( trace.entityNum == 0 )
             _stuckOnPlayer = true;
	
	// See if we got far enough
	if ( trace.fraction < .35 )
		return false;

	if ( trace.fraction < .20 )
	{
		_nextToObstacle = true;
		return false;
	}

	// Update our Search Time
	_nextsearch = level.time + 0.25f;

	_destination = trace.endpos;

	//New stuff to fix bumping the wall 
	Vector selfToDestination;
	selfToDestination = trace.endpos - startPos;
	selfToDestination *= .80f;
	_destination = selfToDestination + startPos;
		

	Vector selfToDestinationAngles = _destination - self.origin;
	Vector animAngles = self.movementSubsystem->getAnimDir();
	float yawDiff;

	selfToDestinationAngles = selfToDestinationAngles.toAngles();
	animAngles = animAngles.toAngles();
	yawDiff = AngleNormalize180(selfToDestinationAngles[YAW] - animAngles[YAW] );

	
	if ( yawDiff >= -45.0 && yawDiff <= 45.0 )
		_anim = "walk";

	if ( yawDiff >= -135.0 && yawDiff <= -45.0 )
		{
		_anim = "strafe_left_clear";		
		//_anim = "strafe_left";		
		//_anim = "strafe_right";		
		self.movementSubsystem->setAdjustAnimDir( false );
		}

	if ( yawDiff >= 45.0 && yawDiff <= 135.0f )
		{
		_anim = "strafe_right_clear";		
		//_anim = "strafe_right";		
		//_anim = "strafe_left";		
		self.movementSubsystem->setAdjustAnimDir( false );
		}

	if ( yawDiff >= 135.0 && yawDiff <= 180.0f )
		{
		_anim = "backpedal";
		self.movementSubsystem->setMovingBackwards( true );
		}

	if ( yawDiff <= -135.0 && yawDiff >= -180.0 )
		{
		_anim = "backpedal";
		self.movementSubsystem->setMovingBackwards( true );
		}

	//Setup Torso Anim if appropriate
	if ( !self.torsoBehavior )
		{
		_torsoAnim = self.combatSubsystem->GetAnimForMyWeapon( "Idle" );
			if ( _torsoAnim.length() )
			{
			self.SetAnim( _torsoAnim, NULL , torso );
			}
		}

	// Setup our Component
	_chase.SetDistance( 32.0f );
	_chase.SetPoint( _destination );
	_chase.SetAnim( _anim );
	//_chase.Begin( self );

	_state = MOVE_FCOF_STATE_FOUND_SPOT;   
   	
	return true;
	}


//--------------------------------------------------------------
// Name:        _foundDestination()
// Class:       MoveFromConeOfFire
//
// Description: Handles the evaluation of our GotoPoint component
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void MoveFromConeOfFire::_foundDestination( Actor &self )
	{
	BehaviorReturnCode_t result;


	//self.SetAnim( _anim );           
	result = _chase.Evaluate( self );
   
	if ( result == BEHAVIOR_EVALUATING )
		return;

	// Check for any failure
	if ( result != BEHAVIOR_SUCCESS ) 
		{
		_state = MOVE_FCOF_FAILED;
		return;
		}

	// Reached spot
	_chase.End( self );			               
	self.SetAnim( "idle" );               
	_state = MOVE_FCOF_SUCCESS;	
	}


//--------------------------------------------------------------
// Name:        _noDestination()
// Class:       MoveFromConeOfFire
//
// Description: Handles failure to find a destination
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void MoveFromConeOfFire::_noDestination( Actor & )
	{
	_state = MOVE_FCOF_STATE_SEARCHING_FOR_NODE; 
	_nextsearch = 0.0f;	
	}


//--------------------------------------------------------------
// Name:        _searchForNode()
// Class:       MoveFromConeOfFire
//
// Description: Handles searching for a viable node
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void MoveFromConeOfFire::_searchForNode( Actor &self )
	{
	if ( level.time > _nextsearch )
		movegoal = _FindNode( self );

	if ( !movegoal )
		{
		self.SetAnim( "idle" );
		return;
		}

	_state = MOVE_FCOF_STATE_FOUND_NODE;

	// Found node, going to it
	_nextsearch = level.time + 1.0f;	
	}


//--------------------------------------------------------------
// Name:        _FindNode()
// Class:       MoveFromConeOfFire
//
// Description: Finds the a viable node, if one is available
//
// Parameters:  Actor &self
//
// Returns:     PathNode*
//--------------------------------------------------------------
PathNode *MoveFromConeOfFire::_FindNode( Actor &self )
	{
	int			 i;
	float		 dot;
	//float		 bestdist;
	float		 bestdot;
	float		 testdot;
	float		 newDot;
	Vector		 delta;
	Vector		 distanceToNode;
	Vector		 playerToSelf;
	Vector		 nodeToSelf;
	Vector       l;
	PathNode	*bestnode;
	PathNode	*node;	   
	Player		*player;

   
	//bestdist = 0.0f;    
	bestdot  = 0.0f;
	testdot  = 0.0f;
	bestnode = NULL;

	player = GetPlayer( 0 );
	playerToSelf = self.origin - player->origin;

	for ( i = 0 ; i < thePathManager.NumNodes() ; i++ )   
		{
		node = thePathManager.GetNode( i );
      
		if ( !node )
			return NULL;

		distanceToNode = node->origin - self.origin;
		if ( distanceToNode.length() > CONE_OF_FIRE_RADIUS )
			continue;

		nodeToSelf = self.origin - node->origin;
      
		dot = DotProduct( playerToSelf, nodeToSelf ) ;
		if ( dot < 0 )
			{
			playerToSelf = playerToSelf.toAngles();
			playerToSelf.AngleVectors(NULL, &l, NULL );
			
			newDot = DotProduct ( l , nodeToSelf );
			testdot = abs( (int)newDot );
         
			if ( testdot > bestdot )
				{
				bestnode = node;
				bestdot = testdot;
				}
			}

		}


	if ( bestnode )
		{
		bestnode->occupiedTime = level.time + 1.5f;
		bestnode->entnum = self.entnum;

		_chase.SetPoint( bestnode->origin );
		_chase.Begin( self );

		return bestnode;

		}

	return NULL;
	}


//==============================================================================
//                       FollowInFormation
//==============================================================================

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, FollowInFormation, NULL )
	{
		{ &EV_Behavior_Args,			&FollowInFormation::SetArgs },
		{ NULL, NULL }
	};

//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        FollowInFormation
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void FollowInFormation::SetArgs ( Event *ev)
{
	_anim = ev->GetString ( 1 );

	if ( ev->NumArgs() > 1 )
		_emergencyDistance = ev->GetFloat( 2 );
	else
		_emergencyDistance = 0;

	if ( ev->NumArgs() > 2 )
		_catchupSpeed = ev->GetFloat( 3 );
	else
		_catchupSpeed = 10.0f;
}

//--------------------------------------------------------------
// Name:        Begin()
// Class:       FollowInFormation
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::Begin( Actor &self )
{
 
	// Set appropriate flags
	self.SetActorFlag( ACTOR_FLAG_FOLLOWING_IN_FORMATION , true );

	_selectedFollowTarget = false;

	_followDist = self.followTarget.maxRangeIdle;
	_followDistMin = _followDist * 0.75f;

	if ( _followDistMin < 96.0f )
		_followDistMin = 96.0f;

	// If we don't have a follow target, then we are going to assume
	// we're following the player
	SetDefaultFollowTarget( self );


	_state = FOLLOW_TARGET_STATE_SELECT_STATE;

      
	// Setup failure handlers
	_nextFollowAttemptTime = 0.0f;
	_nextTargetCheckTime   = 0.0f;
	_endHold               = 0.0f;
	_followFailureTime     = 0.0f;
	_setFollowFailureTime  = false;
	_attemptedWarpToPath   = false;
	_codeDriven = false;
	_oldForwardSpeed = self.movementSubsystem->getForwardSpeed();
	_oldTurnSpeed = self.movementSubsystem->getTurnSpeed();

}


//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       FollowInFormation
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t FollowInFormation::Evaluate ( Actor &self )
{      

	switch ( _state )
		{
		case FOLLOW_TARGET_STATE_SELECT_STATE:
			selectState( self );
		break;

		case FOLLOW_TARGET_STATE_FOLLOW_TARGET:
			follow( self );
		break;

		case FOLLOW_TARGET_STATE_FOLLOW_HOLD:
			hold ( self );
		break;

		case FOLLOW_TARGET_STATE_FOLLOW_WARP_TO_NEAREST_PATHNODE:
			warpToPathNode( self );
		break;

		case FOLLOW_TARGET_STATE_FOLLOW_WARP_TO_FOLLOW_TARGET:
			warpToTarget( self );
		break;

		case FOLLOW_TARGET_STATE_FIND_FOLLOW_TARGET:
			findFollowTarget( self );
		break;

		case FOLLOW_TARGET_STATE_FOLLOW_FAILED:
			return BEHAVIOR_FAILED;
		break;

		case FOLLOW_TARGET_STATE_FOLLOW_NO_TARGET:
			return BEHAVIOR_FAILED;

		case FOLLOW_TARGET_STATE_FOLLOW_SUCCESS:
			return BEHAVIOR_SUCCESS;
		break;
		}

	return BEHAVIOR_EVALUATING;
}


//--------------------------------------------------------------
// Name:         End()
// Class:        FollowInFormation
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void FollowInFormation::End ( Actor &self	)
{
	self.SetActorFlag( ACTOR_FLAG_FOLLOWING_IN_FORMATION , false );   
	self.movementSubsystem->setForwardSpeed( _oldForwardSpeed );
	self.movementSubsystem->setTurnSpeed( _oldTurnSpeed );
}


//--------------------------------------------------------------
// Name:        SetDefaultFollowTarget()
// Class:       FollowInFormation
//
// Description: Checks if we have a specified follow target, if not
//              we default it to the player
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::SetDefaultFollowTarget( Actor &self )
{
	if ( !self.followTarget.specifiedFollowTarget )
		{
		Player *player;
		player = GetPlayer( 0 );

		if ( !player )
			{
			_state = FOLLOW_TARGET_STATE_FOLLOW_NO_TARGET;   
			return;
			}
      
		self.followTarget.specifiedFollowTarget = player;
		}	
}


//--------------------------------------------------------------
// Name:        findFollowTarget()
// Class:       FollowInFormation
//
// Description: Iterates through everyone in the actor's group
//              and, based on distance, determines who it's
//              current FollowTarget is.
//
// Parameters:  Actor &self 
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::findFollowTarget( Actor &self )
{
	Vector selfToFollowTarget;
	Vector actToFollowTarget;
	Vector selfToAct;

	float actDistToFollowTarget;
	float distToFollowTarget;
	float distToAct;
	float bestDist;

	Actor *act;		 


	if ( level.time < _nextTargetCheckTime || !self.followTarget.specifiedFollowTarget )
	  return;


	// We default to our specifed target
	self.followTarget.currentFollowTarget = self.followTarget.specifiedFollowTarget;

	selfToFollowTarget = self.followTarget.currentFollowTarget->origin - self.origin;

	//Get our distance;   selfToFollowTarget     = self.followTarget.specifiedFollowTarget->origin - self.origin;   
	distToFollowTarget     = selfToFollowTarget.length();
	bestDist               = 9999999.9f;
   

	// Here we iterate through the active actors looking for groupmembers who have the same
	// follow target AND are currently following in formation.  We find the group member who
	// is closer to the specified target AND closest to this actor and we follow it.  This 
	// will allow a nice single-file formation
	for( int i = 1; i <= ActiveList.NumObjects(); i++ )   
	  {
	  act = ActiveList.ObjectAt( i );
	  if ( act && act->entnum != self.entnum && act->GetGroupID() == self.GetGroupID() )
		 {
		 if ( !act->GetActorFlag(ACTOR_FLAG_FOLLOWING_IN_FORMATION) ||
			act->followTarget.specifiedFollowTarget != self.followTarget.specifiedFollowTarget )
			continue;

		 actToFollowTarget = self.followTarget.currentFollowTarget->origin - act->origin;
		 actDistToFollowTarget = actToFollowTarget.length();

		 if ( actDistToFollowTarget < distToFollowTarget && actDistToFollowTarget < bestDist )
			{
			selfToAct = act->origin - self.origin;
			distToAct = selfToAct.length();
			if ( distToAct < bestDist )
			   {
			   // We need to maintain who is closest to us, here.
			   self.followTarget.currentFollowTarget = act;
			   bestDist = distToAct;
			   }
			}

		 }

	  }   

	_selectedFollowTarget = true;

	// Set up our component behavior
	_followEntity.SetAnim( _anim );
	_followEntity.SetEntity( self, self.followTarget.currentFollowTarget );

	if ( self.followTarget.currentFollowTarget != self.followTarget.specifiedFollowTarget )
		_followEntity.SetDistance( _followDistMin );   
	else
		_followEntity.SetDistance( _followDist );   

	_followEntity.Begin( self );
	_state = FOLLOW_TARGET_STATE_SELECT_STATE;

	_nextTargetCheckTime = level.time + G_Random();
}


//--------------------------------------------------------------
// Name:        selectState()
// Class:       FollowInFormation
//
// Description: Sets the internal state of this behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::selectState( Actor &self )
{
	if ( !_selectedFollowTarget )
      {
      _state = FOLLOW_TARGET_STATE_FIND_FOLLOW_TARGET;
      return;
      }

   if ( !self.WithinDistanceXY( self.followTarget.currentFollowTarget , _followDist ) )   
      {
      setupFollow( self );
      _state = FOLLOW_TARGET_STATE_FOLLOW_TARGET;
	  return;
      }

   _state = FOLLOW_TARGET_STATE_FOLLOW_HOLD;      
   setupHold( self );
}


//--------------------------------------------------------------
// Name:        follow()
// Class:       FollowInFormation
//
// Description: Evaluates our GotoEntity Component Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::follow( Actor &self )
{
	findFollowTarget( self );
	BehaviorReturnCode_t gotoEntityResult;

	//checkSpeed( self );

	if ( !self.followTarget.currentFollowTarget )
		return;

	if ( self.WithinDistanceXY(self.followTarget.currentFollowTarget , _followDist + 96.0f ) )
		{
		_followEntity.SetAnim( "walk" );
		}


	gotoEntityResult = _followEntity.Evaluate( self );


	if ( gotoEntityResult == BEHAVIOR_SUCCESS )
	  {
	  _followEntity.End( self );
	  _nextFollowAttemptTime = 0.0f;	  
	  _state = FOLLOW_TARGET_STATE_SELECT_STATE;
	  return;
	  }

	if ( gotoEntityResult != BEHAVIOR_EVALUATING )
		{
		// Comment this line out if you need to disable
		// fail safes for debugging purposes
		//followFailed( self );
		_state = FOLLOW_TARGET_STATE_FOLLOW_FAILED;
		return;
		}
  
}


//--------------------------------------------------------------
// Name:        followFailed()
// Class:       FollowInFormation
//
// Description: Failure Handler for _follow
//
// Parameters:  Actor &self 
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::followFailed( Actor &self )
{
	if ( !_setFollowFailureTime )
		{
		_followFailureTime = level.time + 1.5;
		_setFollowFailureTime = true;
		return;
		}

	if ( level.time >= _followFailureTime )
		{
		_followFailureTime = 0.0f;
		_setFollowFailureTime = false;

		if ( !_attemptedWarpToPath )
			{
			_state = FOLLOW_TARGET_STATE_FOLLOW_WARP_TO_NEAREST_PATHNODE;
			setupWarpToPathNode( self );
			return;
			}
		else
			{
			_state = FOLLOW_TARGET_STATE_FOLLOW_WARP_TO_FOLLOW_TARGET;
			setupWarpToTarget( self );
			return;
			}
			
		}
	else
	  _state = FOLLOW_TARGET_STATE_SELECT_STATE;

	_nextFollowAttemptTime = level.time + G_Random( 1.0f );	
}


//--------------------------------------------------------------
// Name:		setupWarpToPathNode()
// Class:		FollowInFormation
//
// Description:	Sets up our WarpToPosition Component to warp us
//              to the nearest pathnode
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void FollowInFormation::setupWarpToPathNode( Actor &self )
{
	// Find the path node nearest to us
	PathNode *goalNode = thePathManager.NearestNode( self.origin , NULL , true , false );
	if ( !goalNode )
		{
		_state = FOLLOW_TARGET_STATE_FOLLOW_WARP_TO_FOLLOW_TARGET;
		setupWarpToTarget( self );
		return;
		}

	_warpToPosition.SetPosition( goalNode->origin );
	_warpToPosition.Begin( self );
}


//--------------------------------------------------------------
// Name:		warpToPathNode()
// Class:		FollowInFormation
//
// Description:	Evaluates our WarpToPosition Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void FollowInFormation::warpToPathNode( Actor &self )
{
	BehaviorReturnCode_t result;

	_attemptedWarpToPath = true;
	
	result = _warpToPosition.Evaluate( self );	
	if ( result != BEHAVIOR_EVALUATING )
		{
		setupFollow( self );
		_state = FOLLOW_TARGET_STATE_FOLLOW_TARGET;
		}

}


//--------------------------------------------------------------
// Name:		setupWarpToTarget()
// Class:		FollowInFormation
//
// Description:	Sets up our WarpToEntity Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void FollowInFormation::setupWarpToTarget( Actor &self )
{
	_warpToEntity.SetEntity( self.followTarget.currentFollowTarget );
	_warpToEntity.Begin( self );
}


//--------------------------------------------------------------
// Name:		warpToTarget()
// Class:		FollowInFormation
//
// Description:	Evaluates our WarpToEntity Component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void FollowInFormation::warpToTarget( Actor &self )
{
	BehaviorReturnCode_t result;

	result = _warpToEntity.Evaluate( self );
	if ( result != BEHAVIOR_EVALUATING )
		{
		setupFollow( self );
		_state = FOLLOW_TARGET_STATE_FOLLOW_TARGET;
		}

}


//--------------------------------------------------------------
// Name:        setupFollow()
// Class:       FollowInFormation
//
// Description: Calls Begin() on our GotoEntity Component Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::setupFollow( Actor &self )
{
	_followEntity.Begin( self );
}


//--------------------------------------------------------------
// Name:        setupHold()
// Class:       FollowInFormation
//
// Description: Sets up back to the "idle" animation so that we
//              don't go running into walls
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::setupHold( Actor &self )
{   
	_endHold = level.time + .75;
	self.SetAnim( "idle" );
}


//--------------------------------------------------------------
// Name:        hold()
// Class:       FollowInFormation
//
// Description: Keeps us stationary until our current follow
//              target moves out of range
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FollowInFormation::hold( Actor &self )
{
	if ( !self.followTarget.currentFollowTarget )
	  {
	  _state = FOLLOW_TARGET_STATE_FOLLOW_NO_TARGET;
	  return;
	  }

	findFollowTarget( self );

	if ( level.time > _endHold )
		{
		_state = FOLLOW_TARGET_STATE_SELECT_STATE;
		return;
		}
	
}


void FollowInFormation::checkSpeed( Actor &self )
{
	if ( _emergencyDistance < 1 )
		return;

	if ( !self.WithinDistanceXY( self.followTarget.currentFollowTarget , _emergencyDistance ) )
		{
		_followEntity.SetAnim( "run_codedriven" );				
		self.movementSubsystem->setForwardSpeed( _catchupSpeed );
		self.movementSubsystem->setTurnSpeed( 360.0f );
		_codeDriven = true;
		}
	else if ( _codeDriven )
		{
		self.movementSubsystem->setForwardSpeed( 0.0 ); //E3 2002 Hack -- Needs to be_oldForwardSpeed, but it's bugged right now
		self.movementSubsystem->setTurnSpeed( 25.0 ); //E3 2002 Hack -- Needs to be _oldTurnspeed, but it's bugged right now
		_codeDriven = false;
		}
}



//==============================================================================
//                       GroupFollow
//==============================================================================
const float GroupFollow::_minRangeMultiplier = 0.9f;
const float GroupFollow::_maxRangeMultiplier = 1.1f;

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, GroupFollow, NULL )
{
	{ &EV_Behavior_Args,			&GroupFollow::SetArgs },
	{ &EV_Behavior_AnimDone,		&GroupFollow::AnimDone	},
	{ NULL, NULL }
};

//--------------------------------------------------------------
float GetAnimationRate( Entity &entity, const int animation )
{
	const float time = gi.Anim_Time( entity.edict->s.modelindex, animation );
	assert( time != 0.0f );

	if ( time == 0.0f )
	{
		gi.DPrintf( "Invalid animation for %d\n", entity.entnum );
		return 0.0f;
	}

	Vector myNewAnimationTotalDelta;
	gi.Anim_Delta( entity.edict->s.modelindex, animation, myNewAnimationTotalDelta );
	
	return myNewAnimationTotalDelta.length() / time;
}

//--------------------------------------------------------------
float GetAnimationRate( Entity &entity, const str &animationName )
{
	const int animation = gi.Anim_Random( entity.edict->s.modelindex, animationName );
	
	return GetAnimationRate( entity, animation );
}

//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        GroupFollow
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void GroupFollow::SetArgs ( Event *ev)
{
	_stopDistance = ev->GetFloat( 1 );
	_paceDistance = ev->GetFloat( 2 );
	_idleAnimation = "idle";
	_paceAnimation = "walk";
	_closeAnimation = "run";
	if (ev->NumArgs() > 2 )
	{
		_idleAnimation = ev->GetString( 3 );
		if (ev->NumArgs() > 3 )
		{
			_paceAnimation = ev->GetString( 4 );
			if (ev->NumArgs() > 4 )
			{
				_closeAnimation = ev->GetString( 5 );
			}
		}
	}
}

//--------------------------------------------------------------
// Name:         AnimDone()
// Class:        GroupFollow
//
// Description:  Resets the animation rate each time the previous
//				 animation cycle finishes
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void GroupFollow::AnimDone( Event * )
{
	_animationRateNeedsUpdate = true;
}

//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        GroupFollow
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   const str &anim, EntityPtr specifiedTarget, 
//				 const float stopDistance, const float paceDistance
//
// Returns:      None
//--------------------------------------------------------------
void GroupFollow::SetArgs ( const float stopDistance, const float paceDistance )
{
	_stopDistance = stopDistance;
	_paceDistance = paceDistance;

}

//--------------------------------------------------------------
// Name:        Begin()
// Class:       GroupFollow
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void GroupFollow::Begin( Actor &self )
{
	_nextFindFollowTime = 0.0f;
	_nextPathLenCheckTime = 0.0f;
	_nextPathLenCheckTime2 = 0.0f;

	if ( !self.followTarget.specifiedFollowTarget )
		{
		self.followTarget.specifiedFollowTarget = GetPlayer( 0 );
		assert( self.followTarget.specifiedFollowTarget );
		}

	self.followTarget.currentFollowTarget = self.followTarget.specifiedFollowTarget;

	// Set appropriate flags
	self.SetActorFlag( ACTOR_FLAG_FOLLOWING_IN_FORMATION , true );
	_animationRateNeedsUpdate = false;
	_follow.Begin( self );
	GotoHoldState( self );

	//Setup Torso Anim if appropriate
	_torsoAnimation = self.combatSubsystem->GetAnimForMyWeapon( "Idle" );
	if ( _torsoAnimation.length() )
		{
		self.SetAnim( _torsoAnimation, NULL , torso );
		}

	// Setup failure handlers
	_endHold = 0.0f;
	_oldForwardSpeed = self.movementSubsystem->getForwardSpeed();
	
}


//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       GroupFollow
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t GroupFollow::Evaluate ( Actor &self )
{      
	BehaviorReturnCode_t returnCode = BEHAVIOR_INVALID;

	FindFollowTarget( self );

	switch ( _state )
	{
	case CLOSE_WITH_TARGET:
		returnCode = CloseWithTarget( self );
		break;

	case PACE_TARGET:
		returnCode = PaceTarget( self );
		break;
		
	case HOLD:
		returnCode = Hold( self );
		break;
	
	case WANDER:
		returnCode = Wander(self);
		break;

	default:
		assert( false ); // the default case is not valid
		break;
	}
	
	//_follow.SetEntity( self, self.followTarget.currentFollowTarget );

	return returnCode;
}


//--------------------------------------------------------------
// Name:         End()
// Class:        GroupFollow
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void GroupFollow::End ( Actor &self	)
{
	self.SetActorFlag( ACTOR_FLAG_FOLLOWING_IN_FORMATION , false );   
	self.movementSubsystem->setForwardSpeed( _oldForwardSpeed );
}


//--------------------------------------------------------------
// Name:        findFollowTarget()
// Class:       GroupFollow
//
// Description: Iterates through everyone in the actor's group
//              and, based on distance, determines who it's
//              current FollowTarget is.
//
// Parameters:  Actor &self 
//
// Returns:     None
//--------------------------------------------------------------
BehaviorReturnCode_t GroupFollow::FindFollowTarget( Actor &self )
{

	// FindFollowTarget is expensive, we're putting a timer on it to keep it throttled
	if ( level.time <= _nextFindFollowTime ) return BEHAVIOR_EVALUATING;

	_nextFindFollowTime = level.time + (G_Random() + 0.25 );

	// Here we iterate through the active actors looking for groupmembers who have the same
	// follow target AND are currently following in formation.  We find the group member who
	// is closer to the specified target AND closest to this actor and we follow it.  This 
	// will allow a nice single-file formation

	FindMovementPath	find;
	Path				*path;
	float distanceFromCurrentActorToTarget;
	float distanceFromGroupMemberToTarget;

	// Set up our pathing heuristics
	find.heuristic.self = &self;
	find.heuristic.setSize( self.size );
	find.heuristic.entnum = self.entnum;

	// First Check how far away we are from our specified followtarget, if we're pretty far away, chances are
	// something is all kinds of screwed up, so we're just going to follow our specified target for a while
	const float navDist0 = gi.Nav_FindPath
		? Nav_PathLength( self.followTarget.specifiedFollowTarget->origin, self.origin ) : -1.0f;
	if ( navDist0 >= 0.0f )
		{
		distanceFromCurrentActorToTarget = navDist0;
		}
	else
		{
		path = find.FindPath( self.followTarget.specifiedFollowTarget->origin, self.origin );

		if ( path )
			{
			distanceFromCurrentActorToTarget = path->Length();
			delete path;
			path = NULL;
			}
		else
			{
			distanceFromCurrentActorToTarget = Vector::Distance( self.followTarget.specifiedFollowTarget->origin, self.origin );
			}
		}

	Entity* currentEnemy = NULL;
	float maxDistance;
	currentEnemy = self.enemyManager->GetCurrentEnemy();

	if ( currentEnemy )
		{
		maxDistance = self.followTarget.maxRangeCombat;
		}
	else
		{
		maxDistance = self.followTarget.maxRangeIdle;
		}

	//If our specified target is more than 3 times farther away than our maximum follow range
	//(based on our combat situation ) then we forget about trying to find other targets and run
	//for our "master" -- This should help prevent wacky circular screwups.where:
	//A is Following B who is Following C who is Following A
	if ( distanceFromCurrentActorToTarget > ( maxDistance * 3 ) )
		{
		_follow.SetEntity( self, self.followTarget.specifiedFollowTarget );
		return BEHAVIOR_EVALUATING;
		}


	// Create a list of group members sorted by distance to target
	Container< Actor * > groupList;
	for( int i = 1; i <= ActiveList.NumObjects(); i++ )   
	{
		Actor &currentActor = *ActiveList.ObjectAt( i );
		if ( currentActor.GetGroupID() == self.GetGroupID() )
		{
			if ( 
				( currentActor.GetActorFlag(ACTOR_FLAG_FOLLOWING_IN_FORMATION ) ) && 
				( currentActor.followTarget.specifiedFollowTarget == self.followTarget.specifiedFollowTarget )
				)
			{	
			path = NULL;
			float navDist1 = -1.0f;
			if ( level.time >= _nextPathLenCheckTime )
				{
				if ( sv_traceinfo->integer )
					gi.WDPrintf( "Pathing To FollowTarget1" );

				if ( gi.Nav_FindPath )
					navDist1 = Nav_PathLength( self.followTarget.specifiedFollowTarget->origin, currentActor.origin );
				else
					path = find.FindPath( self.followTarget.specifiedFollowTarget->origin, currentActor.origin );
				_nextPathLenCheckTime = level.time + (G_Random() + 1.0);
				}

			if ( navDist1 >= 0.0f )
				{
				distanceFromCurrentActorToTarget = navDist1;
				}
			else if ( path )
				{
				distanceFromCurrentActorToTarget = path->Length();
				delete path;
				path = NULL;
				}
			else
				{
				distanceFromCurrentActorToTarget = Vector::Distance( self.followTarget.specifiedFollowTarget->origin, currentActor.origin );
				}
               				
				int j;
				for ( j = 1; j <= groupList.NumObjects(); j++ )
				{
					path = NULL;
					float navDist2 = -1.0f;
					const Actor &currentGroupMember = *groupList.ObjectAt( j );
					if ( level.time >= _nextPathLenCheckTime2 )
						{
						if ( sv_traceinfo->integer )
							gi.WDPrintf( "Pathing To FollowTarget2" );

						if ( gi.Nav_FindPath )
							navDist2 = Nav_PathLength( self.followTarget.specifiedFollowTarget->origin, currentGroupMember.origin );
						else
							path = find.FindPath( self.followTarget.specifiedFollowTarget->origin, currentGroupMember.origin );
						_nextPathLenCheckTime2 = level.time + (G_Random() + 1.0);
						}

					if ( navDist2 >= 0.0f )
						{
						distanceFromGroupMemberToTarget = navDist2;
						}
					else if ( path )
						{
						distanceFromGroupMemberToTarget = path->Length();
						delete path;
						path = NULL;
						}
					else
						{
						distanceFromGroupMemberToTarget = Vector::Distance( self.followTarget.specifiedFollowTarget->origin, currentGroupMember.origin );
						}
					
					if ( distanceFromCurrentActorToTarget < distanceFromGroupMemberToTarget )
					{
						break;
					}
				}
				if ( j > groupList.NumObjects() )
				{
					groupList.AddObject( &currentActor );
				}
				else
				{
					groupList.InsertObjectAt( j, &currentActor );
				}
			}			
		}
	}

	// Make the next closest group member our current target, 
	// if we are closest then set our current target to our
	// specified target
	int j;
	for ( j = 1; j <= groupList.NumObjects(); j++ )
	{
		if ( groupList.ObjectAt( j )->entnum == self.entnum )
		{
			break;
		}
	}

	Entity *currentFollowEntity;
	currentFollowEntity = _follow.GetEntity();
	if ( !currentFollowEntity )
		{
		_follow.SetEntity( self, self.followTarget.currentFollowTarget );
		}

	if ( j == 1 )
	{
		if ( self.followTarget.currentFollowTarget != self.followTarget.specifiedFollowTarget )
			{
			self.followTarget.currentFollowTarget = self.followTarget.specifiedFollowTarget;
			
			currentFollowEntity = _follow.GetEntity();

			if ( !currentFollowEntity )
				{
				_follow.SetEntity( self, self.followTarget.currentFollowTarget );
				}
			else if ( currentFollowEntity != self.followTarget.currentFollowTarget )
				{
				_follow.SetEntity( self, self.followTarget.currentFollowTarget );
				}
			
			}		
	}
	else
	{
		if ( self.followTarget.currentFollowTarget != groupList.ObjectAt( j - 1 ) )
			{
			self.followTarget.currentFollowTarget = groupList.ObjectAt( j - 1 );
			
			currentFollowEntity = _follow.GetEntity();

			if ( !currentFollowEntity )
				{
				_follow.SetEntity( self, self.followTarget.currentFollowTarget );
				}
			else if ( currentFollowEntity != self.followTarget.currentFollowTarget )
				{
				_follow.SetEntity( self, self.followTarget.currentFollowTarget );
				}
			}		
	}

	return BEHAVIOR_EVALUATING;
}

//--------------------------------------------------------------
// Name:        hold()
// Class:       GroupFollow
//
// Description: Keeps us stationary until our current follow
//              target moves out of range
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
BehaviorReturnCode_t GroupFollow::Hold( Actor &self )
{
	assert( _stopDistance * _maxRangeMultiplier < _paceDistance * _minRangeMultiplier );

	//float distanceToTarget = Vector::DistanceXY( self.origin, self.followTarget.currentFollowTarget->origin );
	float distanceToTarget = Vector::Distance( self.origin, self.followTarget.currentFollowTarget->origin );

	if ( level.time > _endHold )
	{
		if ( distanceToTarget > _stopDistance * _maxRangeMultiplier)
		{
			GotoPaceTargetState( self );
		}
		else
		{
			return BEHAVIOR_SUCCESS;			
		}
	}
	return BEHAVIOR_EVALUATING;
}


//--------------------------------------------------------------
// Name:        PaceTarget()
// Class:       GroupFollow
//
// Description: Handles the state where the behavior wants to 
//				maintain distance with a moving target or slowly
//				close with a stationary target
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
BehaviorReturnCode_t GroupFollow::PaceTarget( Actor &self )
{

	if ( _animationRateNeedsUpdate )
	{
		const float animationRate = ComputeAnimationRate( self, _paceAnimation, ComputePaceAnimationRateMultiplier( self ) );
		if ( !fSmallEnough( animationRate, fEpsilon() ) )
		{
			if ( !fCloseEnough( animationRate, self.edict->s.animationRate, 0.5f) )
			{
				self.SetAnim( _paceAnimation, EV_Actor_NotifyBehavior, legs, animationRate );
				_follow.Begin( self );
			}
		}
		else
		{
			GotoHoldState( self );
			return BEHAVIOR_EVALUATING;
		}
		_animationRateNeedsUpdate = false;
	}

	
	BehaviorReturnCode_t gotoEntityResult = _follow.Evaluate( self );

	if ( gotoEntityResult != BEHAVIOR_EVALUATING )
	{
		_follow.End( self );

		if ( gotoEntityResult == BEHAVIOR_FAILED )
			GotoWanderState(self);
		else
			GotoHoldState( self );
	}
	else
	{
		assert( _stopDistance * _maxRangeMultiplier < _paceDistance * _minRangeMultiplier );

		//float distanceToTarget = Vector::DistanceXY( self.origin, self.followTarget.currentFollowTarget->origin );
		float distanceToTarget = Vector::Distance( self.origin, self.followTarget.currentFollowTarget->origin );

		if ( distanceToTarget > _paceDistance * _maxRangeMultiplier )
		{
			GotoCloseWithTargetState( self );
		}
		else if ( distanceToTarget < _stopDistance * _minRangeMultiplier )
		{
			GotoHoldState( self );
		}
	}
	return BEHAVIOR_EVALUATING;
}


//--------------------------------------------------------------
// Name:        CloseWithTarget()
// Class:       GroupFollow
//
// Description: Handles the state where the behavior wants to 
//				rapidly close with its target
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
BehaviorReturnCode_t GroupFollow::CloseWithTarget( Actor &self )
{
	if ( _animationRateNeedsUpdate )
	{
		const float animationRate = ComputeAnimationRate( self, _closeAnimation, 1.75f );
		if ( !fCloseEnough( animationRate, self.edict->s.animationRate, 0.5f) )
		{
			self.SetAnim( _closeAnimation, EV_Actor_NotifyBehavior, legs, animationRate );
			_follow.Begin( self );
			_animationRateNeedsUpdate = false;
		}
	}

	BehaviorReturnCode_t gotoEntityResult = _follow.Evaluate( self );

	/*
	if ( gotoEntityResult != BEHAVIOR_SUCCESS && gotoEntityResult != BEHAVIOR_EVALUATING )
	{
		_follow.End( self );
		//GotoHoldState( self );
		GotoWanderState(self);
	}

	if ( gotoEntityResult == BEHAVIOR_SUCCESS )
	{
		_follow.End( self );
		GotoHoldState( self );
	}
	*/

	if ( gotoEntityResult != BEHAVIOR_EVALUATING )
	{
		_follow.End( self );
		GotoHoldState( self );
	}


	assert( _stopDistance * _maxRangeMultiplier < _paceDistance * _minRangeMultiplier );

	float distanceToTarget = Vector::DistanceXY( self.origin, self.followTarget.currentFollowTarget->origin );

	if ( distanceToTarget < _paceDistance * _minRangeMultiplier && self.sensoryPerception->CanSeeEntity( &self,self.followTarget.currentFollowTarget , false , false )  )
	{
		GotoPaceTargetState( self );
	}

	return BEHAVIOR_EVALUATING;
}


//--------------------------------------------------------------
// Name:        GotoHoldState()
// Class:       GroupFollow
//
// Description: Puts the behavior in the "Hold" state
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void GroupFollow::GotoHoldState( Actor &self )
{   
	_follow.End( self );
	_state = HOLD;      
	_endHold = level.time + 0.75f;
	self.SetAnim( _idleAnimation, EV_Actor_NotifyBehavior, legs, 1.0f );
}

float GroupFollow::ComputePaceAnimationRateMultiplier( Actor &self )
{
	const float distanceToTarget = Vector::DistanceXY( self.origin, self.followTarget.currentFollowTarget->origin );

	float animationRateMultiplier = 1.0f;

	if ( distanceToTarget < _stopDistance )
	{
		animationRateMultiplier = 0.0f;
	}
	else if ( distanceToTarget < _paceDistance )
	{
		animationRateMultiplier = 0.0f + ( ( distanceToTarget - _stopDistance) / ( _paceDistance - _stopDistance) ) * 1.0f;
	}

	return animationRateMultiplier;
}


//--------------------------------------------------------------
// Name:        GotoPaceTargetState()
// Class:       GroupFollow
//
// Description: Puts the behavior in the "PaceTarget" state
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void GroupFollow::GotoPaceTargetState( Actor &self )
{   

	float animationRateMultiplier = ComputePaceAnimationRateMultiplier( self );

	_follow.End( self );
	_state = PACE_TARGET;

	const float animationRate = ComputeAnimationRate( self, _paceAnimation, animationRateMultiplier );

	if ( !fSmallEnough( animationRate, fEpsilon() ) )
	{
		self.SetAnim( _paceAnimation, EV_Actor_NotifyBehavior, legs, animationRate );
		_follow.Begin( self );
	}
	else
	{
		GotoHoldState( self );
	}

}

float GroupFollow::ComputeAnimationRate( Actor &self, const str &animationName, const float scale )
{
	const float myNewAnimationSpeed = GetAnimationRate( self, animationName);
	
	if ( !fSmallEnough( myNewAnimationSpeed, fEpsilon() )  )
	{
		const float targetAnimationSpeed = GetAnimationRate( *self.followTarget.currentFollowTarget, self.followTarget.currentFollowTarget->CurrentAnim( legs ) );
		if ( !fSmallEnough( targetAnimationSpeed, fEpsilon() ) )
		{
			const float animationRate = scale * targetAnimationSpeed / myNewAnimationSpeed;
			if ( animationRate > 1.0f )
			{
				return animationRate;
			}
		}
	}
	return 1.0f;
}
//--------------------------------------------------------------
// Name:        GotoCloseWithTargetState()
// Class:       GroupFollow
//
// Description: Puts the behavior in the "CloseWithTarget" state
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void GroupFollow::GotoCloseWithTargetState( Actor &self )
{   
	_follow.End( self );
	_state = CLOSE_WITH_TARGET;

	const float animationRate = ComputeAnimationRate( self, _closeAnimation, 1.1f );
	self.SetAnim( _closeAnimation, EV_Actor_NotifyBehavior, legs, animationRate );
	_follow.Begin( self );
}


void GroupFollow::GotoWanderState( Actor &self )
{
	_wander.SetAnim( "walk" );
	_wander.SetMinDistance( 32 );
	_wander.SetDistance( 48 );
	_wander.Begin(self);
	_state = WANDER;
}

BehaviorReturnCode_t GroupFollow::Wander( Actor &self )
{
	BehaviorReturnCode_t result;
	result = _wander.Evaluate( self );

	if ( result == BEHAVIOR_FAILED )
	{
		GotoHoldState(self);
	}

	if ( result == BEHAVIOR_SUCCESS )
	{
		GotoCloseWithTargetState(self);
	}

	return BEHAVIOR_EVALUATING;
}

//==============================================================================
//                                  FollowPathBlindly
//==============================================================================

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, FollowPathBlindly, NULL )
{
	{ &EV_Behavior_Args,			&FollowPathBlindly::SetArgs },
	{ NULL, NULL }
};



//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        FollowPathBlindly
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void FollowPathBlindly::SetArgs ( Event *ev )
{
	if ( ev->NumArgs() > 0 )
	{
		_animName = ev->GetString( 1 );
	}
	if ( ev->NumArgs() > 1 )
	{
		_offset = ev->GetFloat( 2 );
	}
	else
	{
		_offset = 0.0f;
	}
	if ( ev->NumArgs() > 2 )
	{
		_startNodeName = ev->GetString( 3 );
	}
}



//--------------------------------------------------------------
// Name:        Begin()
// Class:       FollowPathBlindly
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FollowPathBlindly::Begin( Actor &self )
{
	HelperNodePtr startNode=NULL;
	if ( _startNodeName.length() > 0 )
	{
		startNode = HelperNode::GetTargetedHelperNode( _startNodeName );
	}
	else
	{
		startNode = FindNearestNode( self );
	}

	if ( startNode != NULL )
	{
		SetNode( self, startNode );
	}

	_gotoHelperNode.Begin( self );
	_gotoHelperNode.SetDistance( 32.0f );
	_gotoHelperNode.SetAnim( _animName );
}



//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       FollowPathBlindly
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t FollowPathBlindly::Evaluate ( Actor &self )
{  
    if ( _node == NULL )
	{
		_node = FindNearestNode( self );
		if ( _node == NULL )
		{
			return BEHAVIOR_FAILED; 
		}
	}

	assert( _node != NULL );
	BehaviorReturnCode_t moveResult = _gotoHelperNode.Evaluate( self );
	
	if ( moveResult == BEHAVIOR_SUCCESS )
	{
		_node->RunExitThread();
	
		// See if we hit the end of our path
		HelperNodePtr lastNode = _node;
		if ( !AdvanceNode( self ) )
		{
			self.SetAnim( "idle" );
			return BEHAVIOR_SUCCESS;
		}
		_gotoHelperNode.SetPoint( ComputeTargetPoint( lastNode, _node, _nextNode ) );
	}  

	return BEHAVIOR_EVALUATING; 
}



//--------------------------------------------------------------
// Name:         End()
// Class:        FollowPathBlindly
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void FollowPathBlindly::End ( Actor &	)
{
}


//--------------------------------------------------------------
// Name:        FindNextNode()
// Class:       FollowPathBlindly
//
// Description: Attempts to find a nearby path node
//
// Parameters:  Actor &self
//
// Returns:     bool - whether node was found
//--------------------------------------------------------------
HelperNodePtr FollowPathBlindly::FindNextNode( Actor & )
{
	if ( _node != NULL)
	{
		str nextNodeTargetName = _node->target;
		if ( nextNodeTargetName.length() )
		{
			return HelperNode::GetTargetedHelperNode( nextNodeTargetName );
		}
	}
	return NULL;
}


//--------------------------------------------------------------
// Name:        FindNearestNode()
// Class:       FollowPathBlindly
//
// Description: Attempts to find a nearby path node
//
// Parameters:  Actor &self
//
// Returns:     bool - whether node was found
//--------------------------------------------------------------
HelperNodePtr FollowPathBlindly::FindNearestNode( Actor &self )
{
	return HelperNode::FindClosestHelperNodeWithoutPathing( self, 512.0f );   
}

//--------------------------------------------------------------
// Name:        SetNode()
// Class:       FollowPathBlindly
//
// Description: Sets node and nextnode
//
// Parameters:  Actor &self
//
// Returns:     none
//--------------------------------------------------------------
void FollowPathBlindly::SetNode( Actor &self, HelperNodePtr node )
{
	_node = node;
	_nextNode = FindNextNode( self );
	_gotoHelperNode.SetPoint( ComputeTargetPoint( NULL, _node, _nextNode ) );

}

//--------------------------------------------------------------
// Name:        AdvanceNode()
// Class:       FollowPathBlindly
//
// Description: Advances _node down the waypoint path
//
// Parameters:  Actor &self
//
// Returns:     bool - whether node was found
//--------------------------------------------------------------
bool FollowPathBlindly::AdvanceNode( Actor &self )
{
	_node = _nextNode;
	if ( _node != NULL)
	{
		_nextNode = FindNextNode( self );
		return true;
	}
	return false;
}



//--------------------------------------------------------------
// Name:        ComputeTargetPoint()
// Class:       FollowPathBlindly
//
// Description: Adds offset into location that is move to
//
// Parameters:  Actor &self
//
// Returns:     bool - whether node was found
//--------------------------------------------------------------
const Vector FollowPathBlindly::ComputeTargetPoint( const HelperNodePtr lastNode, HelperNodePtr const currentNode, const HelperNodePtr nextNode ) const
{
	if ( currentNode == NULL )
	{
		return Vector::Identity();
	}

	if ( fSmallEnough(_offset, fEpsilon() ) )
	{
		return ( currentNode->origin );
	}

	Vector averagePerpendicular;
	Vector parallelDirection1;
	if ( lastNode )
	{
		parallelDirection1 = currentNode->origin - lastNode->origin;
		parallelDirection1.normalize();
		averagePerpendicular.CrossProduct( parallelDirection1, Vector( 0, 0, 1 ) );
	}

	Vector parallelDirection2;
	if ( nextNode )
	{
		parallelDirection2 = nextNode->origin - currentNode->origin;
		parallelDirection2.normalize();
		Vector secondPerpendicular;
		secondPerpendicular.CrossProduct( parallelDirection2, Vector( 0, 0, 1 ) );
		if ( lastNode )
		{
			averagePerpendicular += secondPerpendicular;
			averagePerpendicular /= 2.0f;
		}
		else
		{
			averagePerpendicular = secondPerpendicular;
		}
	}

	if ( Vector::SmallEnough( averagePerpendicular ) )
	{
		if ( lastNode )
		{
			averagePerpendicular = parallelDirection1;
		}
		else
		{
			averagePerpendicular = -parallelDirection2;
		}
	}

	return currentNode->origin + ( averagePerpendicular * _offset );
}




