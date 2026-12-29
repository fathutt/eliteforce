// GAME-11: Decomposed from behaviors_general.h
#ifndef __BEHAVIORS_FOLLOW_H__
#define __BEHAVIORS_FOLLOW_H__

#include "behavior.h"
#include "behaviors_movement.h"
#include "helper_node.h"
#include "actor.h"

//------------------------- CLASS ------------------------------
//
// Name:          MoveFromConeOfFire
// Base Class:    Behavior
//
// Description:   The Actor does some traces to find a spot out
//                of the way of the player's cone of fire.  If
//                the traces fail, it tries to find a node that
//                satisfies that condition.  If that fails,
//                then the behavior fails.
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------

class MoveFromConeOfFire : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public:  
		typedef enum
		{
		MOVE_FCOF_SEARCHING_FOR_SPOT,        
		MOVE_FCOF_STATE_FOUND_SPOT,                
		MOVE_FCOF_STATE_SEARCHING_FOR_NODE,
		MOVE_FCOF_STATE_FOUND_NODE,                
		MOVE_FCOF_STATE_NO_SPOT,
		MOVE_FCOF_SUCCESS,
		MOVE_FCOF_FAILED,
		MOVE_FCOF_NUMBER_OF_STATES
		} MoveFCOFStates_t;


	//------------------------------------
	// Parameters
	//------------------------------------
	private: 
		str							_anim;		// --The animation that will be used ( Walk, Run, SideStep, etc )

	public:
		CLASS_PROTOTYPE( MoveFromConeOfFire );

		void						SetArgs              ( Event *ev      );		
		void						Begin                ( Actor &self    );
		BehaviorReturnCode_t		Evaluate             ( Actor &self    );
		void						End                  ( Actor &self    );
		virtual void		        Archive              ( Archiver &arc  );

		// Mutators       
		void						SetAnim              ( const str &anim );
		
	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:		
		PathNode		           *_FindNode             ( Actor &self );
		void					    _setDirectionVectors  ( Actor &self );
		void                        _foundDestination     ( Actor &self );
		void                        _noDestination        ( Actor &self );
		void                        _searchForNode        ( Actor &self );
		bool                        _checkDesiredMovement ( Actor &self , const Vector &startPos , const Vector &endPos );
		

	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private:
		// Component Behaviors
		GotoPoint					_chase;          //-- Behavior that will steer us to our desired position

		// Member Vars
		int							_state;          //-- Maintains our Behavior's current State
		float						_nextsearch;	 //-- Next Time we are allowed to search for a position
		Vector						_newDestination; //-- Where we're going      
		Vector						_left;           //-- Holds Data for Left Direction Check
		Vector						_right;          //-- Holds Data for Right Direction Check
		bool						_stuckOnPlayer;  //-- Flag for being stuck on the player
		float						_oldTurnSpeed;
		Vector						_destination;
		str							_torsoAnim;
		bool						_nextToObstacle;

		// Constants
		static const float          CONE_OF_FIRE_RADIUS;
	};


inline void MoveFromConeOfFire::Archive( Archiver &arc	)
	{
	Behavior::Archive( arc );

	// Archive Parameters
	arc.ArchiveString  ( &_anim           );

	// Archive Components
	arc.ArchiveObject  ( &_chase          );

	// Archive Member Variables
	arc.ArchiveInteger ( &_state          );
	arc.ArchiveFloat   ( &_nextsearch     );	
	arc.ArchiveVector  ( &_newDestination );
	arc.ArchiveVector  ( &_left           );
	arc.ArchiveVector  ( &_right          );
	arc.ArchiveBool	   ( &_stuckOnPlayer  );
	arc.ArchiveFloat   ( &_oldTurnSpeed   );
	arc.ArchiveVector  ( &_destination	  );
	arc.ArchiveString  ( &_torsoAnim	  );
	arc.ArchiveBool	   ( &_nextToObstacle );
	}

inline void MoveFromConeOfFire::SetAnim( const str &anim )
	{
	_anim = anim;
	}

//------------------------- CLASS ------------------------------
//
// Name:         FollowInFormation
// Base Class:   Behavior
//
// Description:  Works with other followers to follow in a single file line
//
// Method Of Use: State Machine or other Behaviors
//---------------------------------------------------------------
class FollowInFormation : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public:  
		typedef enum
		{
		FOLLOW_TARGET_STATE_SELECT_STATE,
		FOLLOW_TARGET_STATE_FIND_FOLLOW_TARGET,
		FOLLOW_TARGET_STATE_FOLLOW_TARGET,
		FOLLOW_TARGET_STATE_FOLLOW_HOLD,
		FOLLOW_TARGET_STATE_FOLLOW_WARP_TO_NEAREST_PATHNODE,
		FOLLOW_TARGET_STATE_FOLLOW_WARP_TO_FOLLOW_TARGET,
		FOLLOW_TARGET_STATE_FOLLOW_FAILED,
		FOLLOW_TARGET_STATE_FOLLOW_NO_TARGET,
		FOLLOW_TARGET_STATE_FOLLOW_SUCCESS,
		FOLLOW_TARGET_NUMBER_OF_STATES
		} followTargetStates_t;

	//------------------------------------
	// Parameters
	//------------------------------------
	private:
		str						_anim;      		
		float					_emergencyDistance;
		float					_catchupSpeed;

	public:
		CLASS_PROTOTYPE( FollowInFormation );

		void					SetArgs					 ( Event *ev       );		
		void					Begin					 ( Actor &self     );
		BehaviorReturnCode_t	Evaluate				 ( Actor &self     );
		void					End						 ( Actor &self     );
		virtual void			Archive					 ( Archiver &arc   );

		void                    SetDefaultFollowTarget   ( Actor &self     );		
		// Mutators
		void					SetAnim					 ( const str &anim );
		void					SetEmergencyDistance     ( float dist );
		void					SetCatchupSpeed			 ( float speed );
		

		// Accessors
		float                   GetFollowRange           ( );
		unsigned int            GetState                 ( );
      
	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:
		void				findFollowTarget	( Actor &self );

		void				selectState			( Actor &self );

		void				setupFollow			( Actor &self );
		void				follow				( Actor &self );		
		void				followFailed		( Actor &self );

		void                setupWarpToPathNode ( Actor &self );
		void                warpToPathNode      ( Actor &self );

		void                setupWarpToTarget   ( Actor &self );
		void                warpToTarget        ( Actor &self );

		void				setupHold			( Actor &self );
		void				hold				( Actor &self );

		void				checkSpeed			( Actor &self );

	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private:
		// Components
		GotoEntity            _followEntity;  
		WarpToEntity          _warpToEntity;
		WarpToPosition        _warpToPosition;

		// Member Vars
		unsigned int          _state;     
		float                 _followFailureTime;
		float                 _nextFollowAttemptTime;
		float                 _followDist;
		float                 _followDistMin;
		float                 _nextTargetCheckTime;
		float                 _endHold;
		bool                  _selectedFollowTarget;
		bool                  _attemptedWarpToPath;
		bool                  _setFollowFailureTime;
		float				  _oldForwardSpeed;
		float				  _oldTurnSpeed;
		bool				  _codeDriven;


   };

inline void FollowInFormation::SetEmergencyDistance( float dist )
{
	_emergencyDistance = dist;
}

inline void FollowInFormation::SetCatchupSpeed( float speed )
{
	_catchupSpeed = speed;
}

inline void FollowInFormation::Archive( Archiver &arc )
   {
   Behavior::Archive( arc );

	// Archive Parameters
   arc.ArchiveString   ( &_anim                 );
   arc.ArchiveFloat	   ( &_emergencyDistance    );  
   arc.ArchiveFloat	   ( &_catchupSpeed			);

   // Archive Components
   arc.ArchiveObject   ( &_followEntity   );
   arc.ArchiveObject   ( &_warpToEntity   );
   arc.ArchiveObject   ( &_warpToPosition );

	// Archive Member Vars
   arc.ArchiveUnsigned ( &_state                 );
   arc.ArchiveFloat    ( &_followFailureTime     );
   arc.ArchiveFloat    ( &_nextFollowAttemptTime );
   arc.ArchiveFloat    ( &_followDist            );
   arc.ArchiveFloat    ( &_followDistMin         );
   arc.ArchiveFloat    ( &_nextTargetCheckTime   );
   arc.ArchiveFloat    ( &_endHold               );
   arc.ArchiveBool     ( &_selectedFollowTarget  );
   arc.ArchiveBool     ( &_attemptedWarpToPath   );
   arc.ArchiveBool     ( &_setFollowFailureTime  );
   arc.ArchiveFloat	   ( &_oldForwardSpeed );
   arc.ArchiveFloat		( &_oldTurnSpeed );
   arc.ArchiveBool		( &_codeDriven );

   }

inline void FollowInFormation::SetAnim(const str &anim )
	{
	_anim = anim;
	}

inline float FollowInFormation::GetFollowRange()
	{
	return _followDist;
	}

inline unsigned int FollowInFormation::GetState()
	{
	return _state;
	}


//------------------------- CLASS ------------------------------
//
// Name:         GroupFollow
// Base Class:   Behavior
//
// Description:  Works with other followers to follow in a single file line
//
// Method Of Use: State Machine or other Behaviors
//---------------------------------------------------------------
class GroupFollow : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public:  
		typedef enum
		{
		CLOSE_WITH_TARGET,
		PACE_TARGET,
		HOLD,
		WANDER,
		NUMBER_OF_STATES,
		INVALID = -1,
		} States;

	//------------------------------------
	// Parameters
	//------------------------------------
	public:
		CLASS_PROTOTYPE( GroupFollow );

		void					SetArgs( Event *ev );		
		void					AnimDone( Event *ev );
		void					SetArgs ( const float stopDistance, const float paceDistance );
		void					Begin( Actor &self );
		BehaviorReturnCode_t	Evaluate ( Actor &self );
		void					End( Actor &self );
		virtual void			Archive( Archiver &arc );

		// Accessors
		int						GetState( void );
      
	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:
		BehaviorReturnCode_t	FindFollowTarget( Actor &self );
		BehaviorReturnCode_t	Hold( Actor &self );
		BehaviorReturnCode_t	PaceTarget( Actor &self );		
		BehaviorReturnCode_t	CloseWithTarget( Actor &self );	
		BehaviorReturnCode_t	Wander(Actor &self );

		float					ComputePaceAnimationRateMultiplier( Actor &self );
		float					ComputeAnimationRate( Actor &self, const str &animationName, const float scale );
		void					GotoHoldState( Actor &self );
		void					GotoPaceTargetState( Actor &self );
		void					GotoCloseWithTargetState( Actor &self );
		void					GotoWanderState(Actor &self);


	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private:
		static const float		_minRangeMultiplier;
		static const float		_maxRangeMultiplier;
		str						_idleAnimation;
		str						_paceAnimation;
		str						_closeAnimation;
		str						_torsoAnimation;
		GotoEntity				_follow; 
		MoveRandomDirection		_wander;
		int						_state;
		bool					_animationRateNeedsUpdate;

		float					_stopDistance;
		float					_paceDistance;
		float					_endHold;
		float					_oldForwardSpeed;
		float					_nextFindFollowTime;
		float					_nextPathLenCheckTime;
		float					_nextPathLenCheckTime2;

   };

inline void GroupFollow::Archive( Archiver &arc )
   {
   Behavior::Archive( arc );

   arc.ArchiveString( &_idleAnimation );
   arc.ArchiveString( &_paceAnimation );
   arc.ArchiveString( &_closeAnimation );
   arc.ArchiveString( &_torsoAnimation );
   arc.ArchiveObject( &_follow );
   arc.ArchiveObject( &_wander );
   arc.ArchiveInteger( &_state );
   arc.ArchiveBool( &_animationRateNeedsUpdate );

   arc.ArchiveFloat( &_stopDistance );
   arc.ArchiveFloat( &_paceDistance );

   arc.ArchiveFloat( &_endHold );
   arc.ArchiveFloat( &_oldForwardSpeed );
   arc.ArchiveFloat( &_nextFindFollowTime );
   arc.ArchiveFloat( &_nextPathLenCheckTime );
   arc.ArchiveFloat( &_nextPathLenCheckTime2 );
   }

inline int GroupFollow::GetState()
	{
	return _state;
	}

//------------------------- CLASS ------------------------------
//
// Name:          FollowPathBlindly
// Base Class:    Behavior
//
// Description:   Makes the actor use FollowPathBlindly Helper Nodes
//
// Method of Use: Statemachine or another behavior
//--------------------------------------------------------------
class FollowPathBlindly : public Behavior
{
public:						
							CLASS_PROTOTYPE( FollowPathBlindly );
							
	void					SetArgs ( Event *ev );
	void					Begin    ( Actor &self );		
	BehaviorReturnCode_t	Evaluate ( Actor &self );
	void					End      ( Actor &self );
							
	virtual void			Archive  ( Archiver &arc );

protected:							
	HelperNodePtr			FindNextNode( Actor &self );
	HelperNodePtr			FindNearestNode( Actor &self );
	void					SetNode( Actor &self, HelperNodePtr node );
	bool				AdvanceNode( Actor &self );
	const Vector			ComputeTargetPoint( const HelperNodePtr lastNode, const HelperNodePtr currentNode, const HelperNodePtr nextNode ) const;

private:					
	// Component Behaviors	
	MoveDirectlyToPoint		_gotoHelperNode;
							
	// Member Variables	
	str						_animName;
	HelperNodePtr			_node;
	HelperNodePtr			_nextNode;
	float					_offset;
	str						_startNodeName;
};

inline void FollowPathBlindly::Archive( Archiver &arc	)
{
	Behavior::Archive		( arc );	    
	
	// Archive Parmeters
	
	// Archive Components
	arc.ArchiveObject		( &_gotoHelperNode  );
	
	// Archive Member Vars
	arc.ArchiveString		( &_animName		);
	arc.ArchiveSafePointer	( &_node            );
	arc.ArchiveSafePointer	( &_nextNode        );
	arc.ArchiveFloat		( &_offset			);
	arc.ArchiveString		( &_startNodeName	);
}








#endif /* __BEHAVIORS_FOLLOW_H__ */
