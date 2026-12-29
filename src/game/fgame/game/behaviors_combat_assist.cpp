// GAME-11: Decomposed from behaviors_general.cpp
#include "_pch_cpp.h"
#include "behavior.h"
#include "actor.h"
#include "doors.h"
#include "object.h"
#include "explosion.h"
#include "weaputils.h"
#include "player.h"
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
//                                 Strafe
//==============================================================================


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, Strafe, NULL )
	{
		{ &EV_Behavior_Args,		&Strafe::SetArgs },
      { &EV_Behavior_AnimDone,		&Strafe::AnimDone }, 
		{ NULL, NULL }
	};



//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        Strafe
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void Strafe::SetArgs ( Event *ev)
	{
   SetMode( ev->GetInteger( 1 ) );
 	}



//--------------------------------------------------------------
// Name:        AnimDone()
// Class:       Strafe
//
// Description: Handles an animation completion
//
// Parameters:  Event *ev -- Event holding the completion notification
//
// Returns:     None
//--------------------------------------------------------------
void Strafe::AnimDone( Event * )
   {
   _strafeComplete = true;
   }



//--------------------------------------------------------------
// Name:        Begin()
// Class:       Strafe
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void Strafe::Begin( Actor &self )
	{
   _canStrafe     = true;
   _strafeComplete = false;

   _init( self );

	}


//--------------------------------------------------------------
// Name:        _init()
// Class:       Strafe
//
// Description: Initializes memeber variables
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void Strafe::_init( Actor &self )
{
   float chance;   
   chance = G_Random();

   // First see if our mode is explicit
   if ( mode != STRAFE_RANDOM )
      {
      _setAnim( self );
      return;
      }

   //We'll go random then
   if ( chance < .5 )
   {
   mode = STRAFE_LEFT;
   _setAnim( self );

   if ( !_canStrafe )
      {
      mode = STRAFE_RIGHT;
      _setAnim( self );
      }
   }
   else
   {
   mode = STRAFE_RIGHT;
   _setAnim( self );

   if ( !_canStrafe )
      {
      mode = STRAFE_LEFT;
      _setAnim( self );
      }
   }

}

//--------------------------------------------------------------
// Name:        _setAnim()
// Class:       Strafe
//
// Description: Initializes memeber variables
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void Strafe::_setAnim( Actor &self )
   {
   str currentPostureState = self.postureController->getCurrentPostureName();

   switch ( mode )
      {
      case STRAFE_LEFT:
         if ( !self.checkLeftDirectionClear( 64.0f ) )
            {
            _canStrafe = false;
            return;
            }
		
		 if ( currentPostureState.length() )
			{
	         if ( currentPostureState == "STAND" )
		        _anim = "strafe_left";
			 else if ( currentPostureState == "DUCK" )
				_anim = "roll_left";
			}
		 else
			{
			_anim = "strafe_left";
			}
			
         
      break;

      case STRAFE_RIGHT:
         if ( !self.checkRightDirectionClear( 64.0f ) )
            {
            _canStrafe = false;
            return;
            }
		
		 if ( currentPostureState.length() )
			{
	         if ( currentPostureState == "STAND" )
		        _anim = "strafe_right";
			 else if ( currentPostureState == "DUCK" )
				_anim = "roll_right";
			}
		 else
			{
			 _anim = "strafe_right";
			}

      break; 
      }

   	if ( _canStrafe )
		{
		self.SetAnim( _anim , EV_Actor_NotifyBehavior , legs );
		}

   }



//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       Strafe
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t	Strafe::Evaluate ( Actor & )
	{      
   //self.SetAnim( _anim , EV_Actor_NotifyBehavior , legs );

   if ( !_canStrafe )
      return BEHAVIOR_FAILED;

   if ( _strafeComplete )
      return BEHAVIOR_SUCCESS;

   return BEHAVIOR_EVALUATING; 
	}



//--------------------------------------------------------------
// Name:         End()
// Class:        Strafe
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void Strafe::End ( Actor &	)
	{
   
	}


void Strafe::SetMode( unsigned int strafeMode )
   {
  if ( strafeMode >= STRAFE_NUMBER_OF_MODES )
      gi.Error( ERR_DROP, "Strafe -- Unknown Strafe Mode");

   mode = strafeMode;
   }




//==============================================================================
//                         CircleStrafeEntity
//==============================================================================

CLASS_DECLARATION( Behavior, CircleStrafeEntity, NULL )
	{
		{ &EV_Behavior_Args,			&CircleStrafeEntity::SetArgs },
		{ NULL, NULL }
	};



//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        CircleStrafeEntity
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void CircleStrafeEntity::SetArgs ( Event *ev)
{
	_checkParameters(ev);

	_type			= ev->GetString ( 1 );
	_legAnim		= ev->GetString ( 2 );
	_radius			= ev->GetFloat  ( 3 );
	_clockwise		= ev->GetBoolean( 4 );

	if ( ev->NumArgs() > 4 )
		_testDistance	= ev->GetFloat ( 5 );
	else
		_testDistance = 80.0f;
}


//--------------------------------------------------------------
// Name:        Begin()
// Class:       CircleStrafeEntity
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void CircleStrafeEntity::Begin( Actor &self )
{
	// Set our Strafe Target
	_strafeTarget = _getStrafeTarget( self , _type );
	
	// Set our Anim
	self.SetAnim( _legAnim, EV_Actor_NotifyBehavior );

	_failed = false;

	// Initialize	
	_lastPosition    = self.origin;
	_moveAttempts    = 0;
	_startWanderTime = 0;
	_recheckTime     = -1;
	_init( self );
}



//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       CircleStrafeEntity
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t	CircleStrafeEntity::Evaluate ( Actor &self )
{
	Vector Destination;
	Vector SelfToTarget;

	if ( !_strafeTarget )
		return BEHAVIOR_FAILED;

	if ( _failed )
		return BEHAVIOR_FAILED;

	SelfToTarget = _strafeTarget->origin - self.origin;
	SelfToTarget = SelfToTarget.toAngles();

	SelfToTarget[PITCH] = 0;
	SelfToTarget[ROLL]  = 0;
	_init( self );

	_holdAngles.AngleVectors( &Destination );
	
	if ( _checkIfStuck(self) )
		return BEHAVIOR_FAILED;
	else
		{
		self.movementSubsystem->setMoveDir( Destination );
		self.setAngles(SelfToTarget);		
		}

	return BEHAVIOR_EVALUATING;
}


void CircleStrafeEntity::_init( Actor &self )
{
	Vector SelfToTarget;	
	//trace_t traceccw, tracecw;
	trace_t tracecw;
	float StrafeAngle;
	float FallbackAngle;
	float EmergencyAngle;

	if ( !_strafeTarget )
		{
		_failed = true;
		return;
		}
		
	//_recheckTime = level.time + G_Random() + .75;
	SelfToTarget = _strafeTarget->origin - self.origin;
	_holdAngles = SelfToTarget.toAngles();
	_holdAngles.z = 0;
	_holdAngles.EulerNormalize();

	if ( self.WithinDistance( _strafeTarget , _radius ) )
		StrafeAngle = 90;
	else
		StrafeAngle = 45 + G_Random ( 10 );

	FallbackAngle = 80 + G_Random ( 10 );
	EmergencyAngle = 120 + G_Random ( 10 );
	if ( !_clockwise )
		{
		StrafeAngle *= -1;
		FallbackAngle *= -1;
		EmergencyAngle *= -1;
		}

   
	tracecw = self.Trace(StrafeAngle, _testDistance, "CircleStrafe Avoid Trace");

	if ( tracecw.fraction < 1.0 )
		{
			tracecw = self.Trace(FallbackAngle, _testDistance, "CircleStrafe Avoid Trace");	

			if ( tracecw.fraction < 1.0 )
				{
				tracecw = self.Trace(EmergencyAngle, _testDistance, "CircleStrafe Avoid Trace");	
				
				if ( tracecw.fraction < 1.0 )
					{
					_failed = true;
					return;
					}
				else
					{
					_holdAngles[YAW] += FallbackAngle;
					return;
					}
				}
			else
				{
				_holdAngles[YAW] += FallbackAngle;
				return;
				}
		}
	else
		{
		_holdAngles[YAW] += StrafeAngle;
		}


}

//--------------------------------------------------------------
// Name:         End()
// Class:        CircleStrafeEntity
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void CircleStrafeEntity::End ( Actor &self	)
	{
	_wander.End( self );
	}



//--------------------------------------------------------------
// Name:        _getStrafeTarget()
// Class:       CircleStrafeEntity
//
// Description: Sets the Strafe Target
//
// Parameters:  Actor &self
//              const str &target
//
// Returns:     Entity *ent
//--------------------------------------------------------------
Entity* CircleStrafeEntity::_getStrafeTarget( Actor &self, const str &target )
	{
	Entity *ent = NULL;
	
	if ( target == "player" )
		ent = GetPlayer( 0 );
	else if ( target == "enemy" )
		ent = self.enemyManager->GetCurrentEnemy();

	return ent;
	}


//--------------------------------------------------------------
// Name:        _checkParameters()
// Class:       CircleStrafeEntity
//
// Description: Checks the Parameters for proper number and type
//
// Parameters:  Event *ev
//
// Returns:     None
//--------------------------------------------------------------
void CircleStrafeEntity::_checkParameters( Event *ev )
	{
	if ( ev->NumArgs() < 4 )
		gi.Error( ERR_DROP, "CircleStrafeEntity::_checkParameters -- Wrong Parameter Count");
	
	}



//--------------------------------------------------------------
// Name:         _checkIfStuck()
// Class:        CircleStrafeEntity
//
// Description:  Checks if the actor is stuck in position
//
// Parameters:   Actor &self
//
// Returns:      True or False
//--------------------------------------------------------------
qboolean CircleStrafeEntity::_checkIfStuck(Actor &self)
	{
	// See if we're stuck
	Vector checkDistance = _lastPosition - self.origin;
	if ( checkDistance.length() < 1.5f )
		_moveAttempts++;		
	else
		{
		_moveAttempts = 0;
		_lastPosition = self.origin;
		}

	if ( _moveAttempts >= 3 )
		return true;
	else
		return false;
	}


//==============================================================================
//                         MoveToDistanceFromEnemy
//==============================================================================

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, MoveToDistanceFromEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&MoveToDistanceFromEnemy::SetArgs },
		{ NULL, NULL }
	};


//--------------------------------------------------------------
//
// Name:         SetArgs()
// Class:        MoveToDistanceFromEnemy
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//
//--------------------------------------------------------------
void MoveToDistanceFromEnemy::SetArgs ( Event *ev)
	{
	_checkParameters(ev);

	_anim = ev->GetString( 1 );
   _distance = ev->GetFloat( 2 );
	}



//--------------------------------------------------------------
//
// Name:        Begin()
// Class:       MoveToDistanceFromEnemy
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//
//--------------------------------------------------------------
void MoveToDistanceFromEnemy::Begin( Actor &self )
	{	
	movegoal = NULL;
	_state = MOVE_TO_DISTANCE_STATE_SEARCHING_FOR_NODE;
	
	//self.SetAnim( _anim );

	Vector dir;
	dir = self.movementSubsystem->getAnimDir();
	dir = dir.toAngles();
	self.setAngles( dir );

   self.testing = true;
   self.SetActorFlag(ACTOR_FLAG_RETREATING , true );

   _away = self.enemyManager->GetAwayFromEnemies();
   
   _away = _away * _distance;
   _away = _away + self.origin; 

	}



//--------------------------------------------------------------
//
// Name:        Evaluate()
// Class:       MoveToDistanceFromEnemy
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//
//--------------------------------------------------------------
BehaviorReturnCode_t	MoveToDistanceFromEnemy::Evaluate ( Actor &self )
	{

   Entity *currentEnemy = NULL;
   currentEnemy = self.enemyManager->GetCurrentEnemy();

   if ( !currentEnemy )
      return BEHAVIOR_FAILED;

   Vector startPos;
   Vector endPos;
   startPos = self.origin;
   endPos = _away;

   startPos.z += 25;
   endPos.z += 25;

   //G_DebugLine( startPos, endPos , 0.0f, 1.0f, 0.0f, 1.0 );


   if ( !movegoal )
		_state = MOVE_TO_DISTANCE_STATE_SEARCHING_FOR_NODE;

	switch( _state )
		{
		case MOVE_TO_DISTANCE_STATE_SEARCHING_FOR_NODE :
			// Checking for nodes
         
         /*
         _away = self.enemyManager->GetAwayFromEnemies();   
         _away = _away * _distance;
         _away = _away + self.origin; 
         */

			_chase.Begin( self );
			movegoal = _FindNode( self );

 			if ( !movegoal )
				return BEHAVIOR_SUCCESS;

			// Found node, going to it
			self.SetAnim( _anim );
			_state = MOVE_TO_DISTANCE_STATE_FOUND_NODE;
			_nextsearch = level.time + 1.25f;

			// lint -fallthrough
		case MOVE_TO_DISTANCE_STATE_FOUND_NODE :
         Vector distToGoal;
         distToGoal = movegoal->origin - _away;
         float dist;
         dist = distToGoal.length();
         

         if ( dist >= 400 )
            {
            return BEHAVIOR_FAILED;            
            }
         


			if ( _chase.Evaluate( self ) == Steering::EVALUATING )
				{
				if ( _nextsearch < level.time )
					_state = MOVE_TO_DISTANCE_STATE_SEARCHING_FOR_NODE;

				return BEHAVIOR_EVALUATING;
				}
			
 			// Reached node
         _chase.End( self );			               
         self.SetAnim( "idle" );
         return BEHAVIOR_SUCCESS;
         
			break;
		}

	return BEHAVIOR_EVALUATING;
	
	}



//--------------------------------------------------------------
//
// Name:         End()
// Class:        MoveToDistanceFromEnemy
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//
//--------------------------------------------------------------
void MoveToDistanceFromEnemy::End ( Actor &self	)
	{
	self.testing = false;
   self.SetActorFlag(ACTOR_FLAG_RETREATING , false );
   _chase.End( self );
	}



//--------------------------------------------------------------
//
// Name:        _FindNode()
// Class:       MoveToDistanceFromEnemy
//
// Description: Gets an appropriate pathnode, flagged as AI_ACTION
//
// Parameters:  Actor &self
//
// Returns:     PathNode*
//
//--------------------------------------------------------------
PathNode *MoveToDistanceFromEnemy::_FindNode( Actor &self )
	{
   int i;
	PathNode	*bestnode;
	PathNode *node;
	FindCoverPath find;
	Vector	delta;	
	Vector	pos;
   
   pos = _away;
	bestnode = NULL;
   node = NULL;

   float bestdist;
   float dist;


	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return NULL;
   
   bestdist = 9999999999.9f;   
   for( i = 0; i <= thePathManager.NumNodes(); i++ )
   	{
      node = thePathManager.GetNode( i );

		if ( node &&  (node->occupiedTime <= level.time) )
			{
         // Get ourselves a good one
         delta = node->origin - pos;
         dist = delta.length();
              
         if ( dist < bestdist )
            {
            bestnode = node;         
            bestdist = dist;
            }
            

			}
		}

	if ( bestnode )
      {
		bestnode->occupiedTime = level.time + 1.5f;
		bestnode->entnum = self.entnum;

		float radius=16.0f;
		_chase.SetGoal( bestnode->origin, radius, self );
      return bestnode;

      }

	return NULL;
   
	}



//--------------------------------------------------------------
//
// Name:         _checkParameters()
// Class:        MoveToDistanceFromEnemy
//
// Description:  Checks if the passed in parameters are what we are expecting
//
// Parameters:   Event *ev
//
// Returns:      None
//
//--------------------------------------------------------------
void MoveToDistanceFromEnemy::_checkParameters( Event *ev )
	{
	if ( ev->NumArgs() != 2 )
		gi.Error( ERR_DROP, "FindWork::FindWork -- Wrong Parameter Count");
	
	if ( ev->IsNumericAt( 1 ) )
		gi.Error( ERR_DROP, "FindWork::_checkParameters -- Parameter Mismatch");
	
	}



//--------------------------------------------------------------
// Name:         SetAnim()
// Class:        MoveToDistanceFromEnemy
//
// Description:  Mutator
//
// Parameters:   const str &anim
//
// Returns:      None
//--------------------------------------------------------------
void MoveToDistanceFromEnemy::SetAnim( const str &anim )
   {
   _anim = anim;
   }



//--------------------------------------------------------------
// Name:        SetDistance()
// Class:       MoveToDistanceFromEnemy
//
// Description: Mutator
//
// Parameters:  float distance
//
// Returns:     None
//--------------------------------------------------------------
void MoveToDistanceFromEnemy::SetDistance( float distance )
   {
   _distance = distance;
   }










//==============================================================================
//                            Template
//==============================================================================


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, BackAwayFromEnemy, NULL )
	{
		{ &EV_Behavior_Args,			&BackAwayFromEnemy::SetArgs		},
		{ &EV_Behavior_AnimDone,		&BackAwayFromEnemy::AnimDone	},
		{ NULL,							NULL		}
	};


//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        BackAwayFromEnemy
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void BackAwayFromEnemy::SetArgs ( Event *ev)
	{
	_anim = ev->GetString( 1 );
	_dist = ev->GetFloat( 2 );
	_minDist = ev->GetFloat( 3 );
	}

void BackAwayFromEnemy::AnimDone( Event * )
{
}

//--------------------------------------------------------------
// Name:        Begin()
// Class:       BackAwayFromEnemy
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void BackAwayFromEnemy::Begin( Actor & )
	{
	_state = BAFE_SELECT_STATE;
	}


//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       BackAwayFromEnemy
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t BackAwayFromEnemy::Evaluate ( Actor &self )
	{	
	switch ( _state )
		{
		case BAFE_SELECT_STATE:
			selectState( self );
		break;

		case BAFE_BACK_AWAY:
			moveRandom( self );
		break;

		case BAFE_BACK_AWAY_FAILED:
			return BEHAVIOR_FAILED;
		break;

		case BAFE_BACK_AWAY_SUCCESS:
			return BEHAVIOR_SUCCESS;
		break;
		}

	return BEHAVIOR_EVALUATING;	
	}


//--------------------------------------------------------------
// Name:         End()
// Class:        BackAwayFromEnemy
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void BackAwayFromEnemy::End ( Actor &self	)
{
	self.movementSubsystem->setMovingBackwards( false );
}


//--------------------------------------------------------------
// Name:		selectState()
// Class:		BackAwayFromEnemy
//
// Description:	Selects the state for our behavior
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void BackAwayFromEnemy::selectState( Actor &self )
{
	setupMoveRandom( self );
	_state = BAFE_BACK_AWAY;
}


//--------------------------------------------------------------
// Name:		setupMoveRandom()
// Class:		BackAwayFromEnemy()
//
// Description:	Sets up our _moveRandom component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void BackAwayFromEnemy::setupMoveRandom( Actor &self )
{
	self.movementSubsystem->setMovingBackwards( true );
	_moveRandom.SetMode( MoveRandomDirection::RANDOM_MOVE_IN_BACK );
	_moveRandom.SetAnim( _anim );
	_moveRandom.SetDistance( _dist );
	_moveRandom.SetMinDistance( _minDist );
	_moveRandom.Begin( self );
}

//--------------------------------------------------------------
// Name:		moveRandom()
// Class:		BackAwayFromEnemy()
//
// Description:	Evaluates our _moveRandom component
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void BackAwayFromEnemy::moveRandom( Actor &self )
{
	BehaviorReturnCode_t result;

	result = _moveRandom.Evaluate( self );

	if ( result == BEHAVIOR_SUCCESS )
		{
		_state = BAFE_BACK_AWAY_SUCCESS;
		self.movementSubsystem->setMovingBackwards( false );
		return;
		}

	if ( result != BEHAVIOR_EVALUATING )
		moveRandomFailed( self );
}


//--------------------------------------------------------------
// Name:		moveRandomFailed( Actor &self )
// Class:		BackAwayFromEnemy
//
// Description:	Failure Handler for move Random
//
// Parameters:	Actor &self
//
// Returns:		None
//--------------------------------------------------------------
void BackAwayFromEnemy::moveRandomFailed( Actor &self )
{
	_state = BAFE_BACK_AWAY_FAILED;
	self.movementSubsystem->setMovingBackwards( false );
}















//
//==============================================================================
//                             DoBeamAttack
//==============================================================================
//

// Init Static Vars
const float DoBeamAttack::BEAMATTACK_SPREADFACTOR = 2.0f;

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, DoBeamAttack, NULL )
	{
		{ &EV_Behavior_Args,			&DoBeamAttack::SetArgs },
      { &EV_Behavior_AnimDone,			&DoBeamAttack::AnimDone }, 
      { NULL, NULL }
	};



//--------------------------------------------------------------
//
// Name:        SetArgs()
// Class:       DoBeamAttack
//
// Description: 
//
// Parameters:  Event *ev -- Event containing the string
//
// Returns:     None
//
//--------------------------------------------------------------
void DoBeamAttack::SetArgs( Event *ev )
   {
   tagName     = ev->GetString  ( 1 );
   beamShader  = ev->GetString  ( 2 );
   impactModel = ev->GetString  ( 3 );
   flashModel  = ev->GetString  ( 4 );
   anim        = ev->GetString  ( 5 );
   damage      = ev->GetFloat   ( 6 );
   time        = ev->GetFloat   ( 7 );
   turnspeed   = ev->GetFloat   ( 8 );
   trackEnemy  = ev->GetBoolean ( 9 );
   if ( ev->NumArgs() > 9 )
	   beamCount = ev->GetInteger( 10 );
   else
	   beamCount = 1;

   if ( ev->NumArgs() > 10 )
	   useRotation = ev->GetBoolean( 11 );
   else
	   useRotation = false;

   }



//--------------------------------------------------------------
// Name:        AnimDone()
// Class:       DoBeamAttack
//
// Description: AnimDone Event Handler
//
// Parameters:  Event *ev -- The AnimDone event
//
// Returns:     None
//--------------------------------------------------------------
void DoBeamAttack::AnimDone( Event * )
   {
   if ( _state == BEAMATTACK_START_ANIM )
      _state = BEAMATTACK_START_ATTACK;
   }



//--------------------------------------------------------------
//
// Name:        Begin()
// Class:       DoBeamAttack
//
// Description: Initializes the behavior
//
// Parameters:  Actor &self -- The actor executing this behavior
//
// Returns:     None
//
//--------------------------------------------------------------
void DoBeamAttack::Begin( Actor & )
	{       
   _initialRotationComplete = false;
   _state = BEAMATTACK_SETUP;   
	}



//--------------------------------------------------------------
//
// Name:        Evaluate()
// Class:       DoBeamAttack
//
// Description: Update for this behavior -- called every server frame
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     BehaviorReturnCode_t
//
//--------------------------------------------------------------
BehaviorReturnCode_t	DoBeamAttack::Evaluate( Actor &self )
	{
   // If we've finished rotating towards the enemy, and 
   // we're supposed to track the enemy, then we need
   // to continue rotating to keep on target
   if ( _initialRotationComplete && trackEnemy )
      _rotate( self );

   switch ( _state )
      {
      case BEAMATTACK_SETUP:
         _setupRotate( self );
      break;

      case BEAMATTACK_ROTATE:
         _rotate( self );
      break;

      case BEAMATTACK_START_ANIM:
         _playAttackAnim( self );
      break;

      case BEAMATTACK_START_ATTACK:
         _createBeam( self );
      break;

      case BEAMATTACK_ATTACKING:
         _updateBeam( self );
      break;

      case BEAMATTACK_COMPLETE:
         return BEHAVIOR_SUCCESS;
      break;

      case BEAMATTACK_FAILED:
         return BEHAVIOR_FAILED;
      break;
      }

   return BEHAVIOR_EVALUATING;   
   }



//--------------------------------------------------------------
//
// Name:        End()
// Class:       DoBeamAttack
//
// Description: Ends this behavior -- cleans things up
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//
//--------------------------------------------------------------
void DoBeamAttack::End(Actor &)
	{   

	}



//--------------------------------------------------------------
// Name:        _setupRotate()
// Class:       DoBeamAttack
//
// Description: Sets up the Rotate Component Behavior
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void DoBeamAttack::_setupRotate( Actor &self )
   {
   Entity *currentEnemy;
   currentEnemy = self.enemyManager->GetCurrentEnemy();

   if ( currentEnemy )
      {
      _rotateBehavior.SetEntity( currentEnemy );
      _rotateBehavior.SetTurnSpeed( turnspeed ); 
      _rotateBehavior.Begin( self );
      }
      
	if ( useRotation )
		_state = BEAMATTACK_ROTATE;
	else
		_state = BEAMATTACK_START_ANIM;

   }



//--------------------------------------------------------------
// Name:        _rotate()
// Class:       DoBeamAttack
//
// Description: Evaluates the Rotate Component Behavior
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void DoBeamAttack::_rotate( Actor &self )
   {  
   BehaviorReturnCode_t result;

   result = _rotateBehavior.Evaluate( self );

   if ( result == BEHAVIOR_SUCCESS )
        _state = BEAMATTACK_START_ANIM;

   }



//--------------------------------------------------------------
// Name:        _playAttackAnim()
// Class:       DoBeamAttack
//
// Description: Plays the specified attack animation
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void DoBeamAttack::_playAttackAnim( Actor &self )
   {
   self.SetAnim( anim , EV_Actor_NotifyBehavior);         
   }

void DoBeamAttack::_createBeam( Actor &self )
   {
	Vector   tagOrig;
   Vector   dir;
	Vector   angles;	
   Vector   spread;
   FuncBeam *beam;
   
	trace_t  trace;
   Entity  *currentEnemy;
	
   // Snag our current enemy
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy || !_canAttack( self ) || tagName.length() == 0 )
      {
      _attackFailed( self );
      return;
      }

	self.setOrigin();

   // Get our tag position
	self.GetTag( tagName.c_str(), &tagOrig );

	// Get the angles to our enemy
	//dir = currentEnemy->centroid - self.centroid;
	dir = currentEnemy->centroid - tagOrig;
	angles = dir.toAngles();
   
	for ( int i = 1 ; i <= beamCount ; i++ )
		{
		// Calculate our spread
	   spread.x = G_CRandom(BEAMATTACK_SPREADFACTOR);
	   spread.y = G_CRandom(BEAMATTACK_SPREADFACTOR);
	   spread.z = G_CRandom(BEAMATTACK_SPREADFACTOR);
	   angles = angles + spread;

	   // Get our beam's end position;
		angles.AngleVectors( &_beamEndPos, NULL, NULL );
	   _beamEndPos *= dir.length();
	   _beamEndPos += tagOrig;
   
	   // See if we hit our enemy
		trace = _beamAttackTrace(self , tagOrig );

		if ( ( trace.fraction < 1.0f ) ) 
			{      
			dir = _beamEndPos - tagOrig;
			dir.normalize();
      
			trace.ent->entity->Damage( &self, &self, damage, vec_zero, dir, vec_zero, 0, 0, MOD_ELECTRIC );		
			}

		beam = CreateBeam( NULL, beamShader.c_str(), tagOrig, _beamEndPos, 1, 1.5f, 0.25f );      
		_beamList.AddObject ( beam );
		}	

 
	// Add the beam
	
   _endTime = level.time + time;

   _state = BEAMATTACK_ATTACKING;
		

   }

trace_t DoBeamAttack::_beamAttackTrace( Actor &self , const Vector &startPos )
   {
	//G_DebugLine( startPos , _beamEndPos, 1.0f, 0.0f, 1.0f, 1.0f ); 
   return G_Trace( startPos, Vector (-15.0f, -15.0f, -15.0f), Vector (15.0f, 15.0f, 15.0f), _beamEndPos, &self, MASK_SHOT, false, "doBeamAttack" );  
   }

void DoBeamAttack::_updateBeam( Actor &self )
   {
   Vector   tagOrig;
   trace_t trace;
   EntityPtr beam;

   if ( level.time >= _endTime )
      _state = BEAMATTACK_COMPLETE;

   self.GetTag( tagName.c_str(), &tagOrig );
	
   for ( int i = 1 ; i <= beamCount ; i++ )
	   {
	   beam = _beamList.ObjectAt( i );

	   if ( beam )
		  {
		  beam->setOrigin( tagOrig ); 
      
		  self.Entity::SpawnEffect( flashModel , tagOrig , vec_zero , 0.25f ); 
		  trace = _beamAttackTrace( self , tagOrig );

		  if ( trace.fraction < 1.0f )
			 {
			 _beamEndPos = trace.endpos;

			 FuncBeam* _theBeam;
			 _theBeam = (FuncBeam *)(Entity *)beam;

			 _theBeam->SetEndPoint( _beamEndPos );

			 self.Entity::SpawnEffect(impactModel , _beamEndPos , vec_zero , 0.35f ); 
			 }
		  }

		}

   }

void DoBeamAttack::_attackFailed( Actor & )
   {
   _state = BEAMATTACK_FAILED;
   }

//--------------------------------------------------------------
// Name:        _canAttack()
// Class:       DoBeamAttack
//
// Description: Checks if the actor can attack
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
bool DoBeamAttack::_canAttack( Actor &self )
   {  
   Entity *currentEnemy;
   currentEnemy = self.enemyManager->GetCurrentEnemy();

   if ( !currentEnemy)
      return false;
   
   if ( self.combatSubsystem->CanAttackTarget( currentEnemy ) )
      return true;
   else
      return false;
   }






//==============================================================================
//                        FireWeapon
//==============================================================================

//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, FireWeapon, NULL )
	{
		{ &EV_Behavior_Args,			&FireWeapon::SetArgs },
		{ NULL, NULL }
	};


FireWeapon::FireWeapon()
{
	_target = NULL;
	_havePosition = false;
}

//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        FireWeapon
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void FireWeapon::SetArgs ( Event *ev)
	{
	_anim       = ev->GetString ( 1 );
	}



//--------------------------------------------------------------
// Name:        SetAnim()
// Class:       FireWeapon()
//
// Description: Sets the _anim
//
// Parameters:  const str &anim -- The animation to set
//
// Returns:     None
//--------------------------------------------------------------
void FireWeapon::SetAnim(const str &anim )
   {
   _anim = anim;
   }



//--------------------------------------------------------------
// Name:        Begin()
// Class:       FireWeapon
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FireWeapon::Begin( Actor &self )
	{
	if ( _havePosition )
		self.combatSubsystem->AimWeaponTag( _targetPosition );
	else if ( _target )
		self.combatSubsystem->AimWeaponTag(_target);

	self.SetAnim( _anim , EV_Actor_NotifyTorsoBehavior , torso );
	}



//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       FireWeapon
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t	FireWeapon::Evaluate ( Actor &self )
	{      
	
	// no weapon?  bad mojo, bail
	if( !self.combatSubsystem->HaveWeapon() )
		return BEHAVIOR_FAILED;

	if ( !_target )
		_target = self.enemyManager->GetCurrentEnemy();

	// still no target?  bail
	if( !_target )
		return BEHAVIOR_FAILED;

	if ( _havePosition )
		self.combatSubsystem->AimWeaponTag( _targetPosition );
	else if ( _target )
		self.combatSubsystem->AimWeaponTag(_target);
		
	self.combatSubsystem->AimWeaponTag(_target);
   //self.SetAnim( _anim , EV_Torso_Anim_Done , torso );

   return BEHAVIOR_EVALUATING; 
	}



//--------------------------------------------------------------
// Name:         End()
// Class:        FireWeapon
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void FireWeapon::End ( Actor &self	)
	{
   _stopFire( self );
	}



//--------------------------------------------------------------
// Name:        _stopFire()
// Class:       FireWeapon
//
// Description: Creates a stop fire event, and tells the actor to process it
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void FireWeapon::_stopFire( Actor &self )
	{
	Event *StopFireEvent;
	StopFireEvent = new Event( EV_Sentient_StopFire );
	StopFireEvent->AddString ( "dualhand" );

	self.ProcessEvent( StopFireEvent );
	}


void FireWeapon::SetTargetPosition( const Vector &targetPos )
{
	_targetPosition = targetPos;
	_havePosition = true;
}




//--------------------------------------------------------------------------
// 
//                               MetaBehaviors 
//
//--------------------------------------------------------------------------

//==============================================================================
//                               SimpleMelee
//==============================================================================


//--------------------------------------------------------------
//
// Class Declaration and Event Registration
//
//--------------------------------------------------------------
CLASS_DECLARATION( Behavior, SimpleMelee, NULL )
	{
		{ &EV_Behavior_Args,		&SimpleMelee::SetArgs },
		{ &EV_Behavior_AnimDone,	&SimpleMelee::AnimDone }, 
		{ NULL, NULL }
	};



//--------------------------------------------------------------
// Name:         SetArgs()
// Class:        SimpleMelee
//
// Description:  Sets the arguments of the behavior 
//
// Parameters:   Event *ev
//
// Returns:      None
//--------------------------------------------------------------
void SimpleMelee::SetArgs ( Event *ev)
{
	rushAnim   = ev->GetString( 1 );
	attackAnim = ev->GetString( 2 );
	meleeDist  = ev->GetFloat( 3 );
	turnSpeed  = ev->GetFloat( 4 );
}



//--------------------------------------------------------------
// Name:        AnimDone()
// Class:       SimpleMelee
//
// Description: Handles an animation completion
//
// Parameters:  Event *ev -- Event holding the completion notification
//
// Returns:     None
//--------------------------------------------------------------
void SimpleMelee::AnimDone( Event *ev )
{
	if ( _state == SIMPLE_MELEE_ATTACK )
		_attack.AnimDone( ev );
}



//--------------------------------------------------------------
// Name:        Begin()
// Class:       SimpleMelee
//
// Description: Begins the Behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void SimpleMelee::Begin( Actor &self )
{
	_init( self );
}



//--------------------------------------------------------------
// Name:        _init()
// Class:       SimpleMelee
//
// Description: Initializes memeber variables
//
// Parameters:  Actor &self -- Actor executing this behavior
//
// Returns:     None
//--------------------------------------------------------------
void SimpleMelee::_init( Actor &self )
{
	_self = &self;
	_holdTime = 0.0f;
	_strafeAttempts = 0;
	_nextStrafeTime = 0.0f;
	_nextEnemyCheckTime = 0.0f;
	_holdCount          = 0;
	_state = SIMPLE_MELEE_SELECT_STATE;   
}



//--------------------------------------------------------------
// Name:        Evaluate()
// Class:       SimpleMelee
//
// Description: Returns True Or False, and is run every frame
//              that the behavior
//
// Parameters:  Actor &self
//
// Returns:     True or False
//--------------------------------------------------------------
BehaviorReturnCode_t	SimpleMelee::Evaluate ( Actor &self )
{      
	if ( level.time > _nextEnemyCheckTime )
		{
		self.enemyManager->FindHighestHateEnemy();
		_nextEnemyCheckTime = level.time + G_Random() + 2.0f;
		}

	switch ( _state )
      {
      case SIMPLE_MELEE_SELECT_STATE:
         _selectState( self );
      break;

      case SIMPLE_MELEE_RUSH_ENEMY:
         _rush( self );
      break;

      case SIMPLE_MELEE_CIRCLE_STRAFE:
         _strafe( self );
      break;

      case SIMPLE_MELEE_ATTACK:
         _meleeAttack( self );
      break;

      case SIMPLE_MELEE_HOLD:
         _hold ( self );
      break;
      }

	return BEHAVIOR_EVALUATING; 
}



//--------------------------------------------------------------
// Name:         End()
// Class:        SimpleMelee
//
// Description:  Ends the Behavior
//
// Parameters:   Actor &self
//
// Returns:      None
//--------------------------------------------------------------
void SimpleMelee::End ( Actor &	)
{   
}


void SimpleMelee::SetRushAnim( const str &anim )
{
	rushAnim = anim;
}

void SimpleMelee::SetAttackAnim( const str &anim )
{
	attackAnim = anim;
}

void SimpleMelee::SetMeleeDist( float dist )
{
	meleeDist = dist;
}

void SimpleMelee::SetTurnSpeed( float turnspeed )
{
	turnSpeed = turnspeed;
}

void SimpleMelee::_setupRush( Actor &self )
{
	_nextStrafeTime = level.time + G_Random(.75);
	_rushEnemy.setAnim( rushAnim  );
	_rushEnemy.setDist( meleeDist );
	_rushEnemy.Begin( self );
}

void SimpleMelee::_rush( Actor &self )
{
	BehaviorReturnCode_t result;
	Entity *currentEnemy;


	result = _rushEnemy.Evaluate( self );

	if ( level.time >= _nextStrafeTime )
		{
		_setupStrafe( self );
		_state = SIMPLE_MELEE_CIRCLE_STRAFE;
		return;
		}

	currentEnemy = self.enemyManager->GetCurrentEnemy();

	if ( !currentEnemy )
		{
		_state = SIMPLE_MELEE_SELECT_STATE;
		return;
		}

	if ( currentEnemy && self.WithinDistance( currentEnemy , meleeDist ) )
		{
		_state = SIMPLE_MELEE_SELECT_STATE;
		return;
		}

	if ( result == BEHAVIOR_SUCCESS )
		{
		_state = SIMPLE_MELEE_SELECT_STATE;      
		_holdCount = 0;
		return;
		}
	
	if ( result != BEHAVIOR_EVALUATING )
		{
		float chance;
		chance = G_Random();

		if ( chance < .25 )
			{
			_setupHold( self );
			_state = SIMPLE_MELEE_HOLD;
			return;
			}
		}
    
	// If we get here, we're evaluating, which means we can clear
	// out our hold count;
	_holdCount = 0;

}


void SimpleMelee::_setupStrafe( Actor &self )
{
	_circleStrafe.SetAnim( rushAnim );
	_circleStrafe.SetRadius ( meleeDist );
	_circleStrafe.SetType( "enemy" );
	_circleStrafe.SetTestDistance( 128.0f );

	float chance;
	chance = G_Random();

	if ( chance < .5 )
		_strafeClockwise = true;
	else
		_strafeClockwise = false;

	_circleStrafe.SetClockwise( _strafeClockwise );
	_circleStrafe.Begin( self );
}

void SimpleMelee::_strafe( Actor &self )
{
	BehaviorReturnCode_t result;

	result = _circleStrafe.Evaluate( self );   

	if ( result == BEHAVIOR_FAILED || self.combatSubsystem->CanAttackTarget( self.enemyManager->GetCurrentEnemy() ))
	{
		_state = SIMPLE_MELEE_SELECT_STATE;		
		return;
	}

}

void SimpleMelee::_setupMeleeAttack( Actor &self )
{
	_attack.SetAnim( attackAnim );   
	_attack.SetTurnSpeed ( turnSpeed );
	_attack.SetForceAttack( true );
	_attack.Begin( self );
}

void SimpleMelee::_meleeAttack( Actor &self )
{
	BehaviorReturnCode_t result;

	result = _attack.Evaluate( self );   

	if ( result == BEHAVIOR_FAILED )
		{
		_setupHold( self );
		_state = SIMPLE_MELEE_HOLD;
		}

	if ( result == BEHAVIOR_SUCCESS )
		_state = SIMPLE_MELEE_SELECT_STATE;


	if ( !self.combatSubsystem->CanAttackTarget( self.enemyManager->GetCurrentEnemy() ) )
		{
		float chance;
		chance = G_Random();

		if ( chance <= .25 )
			{	
			self.enemyManager->FindNextEnemy();			
			_nextEnemyCheckTime = level.time + G_Random() + 3.0f;
			}
		}

}

void SimpleMelee::_setupHold( Actor & )
{
	_holdCount++;
	_holdTime = level.time + G_Random(0.25f) + 0.50f;
}

void SimpleMelee::_hold( Actor &self )
{	
	self.SetAnim( "idle" );

	if ( level.time >= _holdTime )
		_state = SIMPLE_MELEE_SELECT_STATE;
}

//--------------------------------------------------------------
// Name:        _selectState()
// Class:       SimpleMelee
//
// Description: Selects the state for the behavior
//
// Parameters:  Actor &self
//
// Returns:     None
//--------------------------------------------------------------
void SimpleMelee::_selectState( Actor &self )
{
	Entity *currentEnemy;
	currentEnemy = self.enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		self.enemyManager->FindHighestHateEnemy();

	if ( !self.WithinDistance( currentEnemy , meleeDist ) )
		{
		_state = SIMPLE_MELEE_RUSH_ENEMY;
		_setupRush( self );
		return;
		}

	_setupMeleeAttack( self );
	_state = SIMPLE_MELEE_ATTACK;
	return;


/*	
	if ( !self.combatSubsystem->CanShootTarget( currentEnemy ) && level.time > _nextStrafeTime )
		{
		_setupStrafe( self );
		_state = SIMPLE_MELEE_CIRCLE_STRAFE;
		return;
		}
*/	

/*
	_setupHold( self );
	_state = SIMPLE_MELEE_HOLD;
	return;
*/
}




