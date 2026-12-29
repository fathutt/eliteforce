// GAME-11: Decomposed from behaviors_general.h
#ifndef __BEHAVIORS_IDLE_UTIL_H__
#define __BEHAVIORS_IDLE_UTIL_H__

#include "behavior.h"
#include "behaviors_movement.h"
#include "behaviors_follow.h"
#include "helper_node.h"
#include "actor.h"

//------------------------- CLASS ------------------------------
//
// Name:          AlertIdle
// Base Class:    Behavior
//
// Description:   The Actor is idle, but willing to get out of 
//                the way, follow the player, and (eventually)
//                investigate.  
//
// Method of Use: Statemachine or another behavior
//--------------------------------------------------------------
class AlertIdle : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public: 
		typedef enum
		{
		ALERT_IDLE_SELECT_STATE,
		ALERT_IDLE_IN_THE_WAY,
		ALERT_IDLE_FOLLOW,
		ALERT_IDLE_HOLD,	
		ALERT_IDLE_WANDER,
		ALERT_IDLE_NUMBER_OF_STATES
	   } AlertIdleStates_t;

	//------------------------------------
	// Parameters
	//------------------------------------
	private: 
		str								_followAnim;    // Animation to use when following
		str                             _torsoAnim;     // Torso animation to play
		float                           _baseIdleTime;  // Our base time to idle, before wandering
		float							_emergencyDist; // Distance at which we switch to code driven speed to catch up
		float							_followDist;
		float							_wanderDist;
		 
		

	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:
		void							_init				  ( Actor &self );
		void							_selectState		  ( Actor &self );

		void							_setupGetOutOfTheWay  ( Actor &self );
		void							_doGetOutOfTheWay	  ( Actor &self );

		void							_setupFollow		  ( Actor &self );
		void							_doFollow			  ( Actor &self );

		bool                            _tryWander            ( Actor &self );
		void                            _setupWander          ( Actor &self );
		void                            _doWander             ( Actor &self );

		void                            _setupHold            ( Actor &self );
		void							_hold				  ( Actor &self );

		void                            _setNextWanderTime    ( Actor &self );
		bool                            _checkInTheWay        ( Actor &self );

		void                            _setTorsoAnim         ( Actor &self );
		void							checkDistance		  ( Actor &self );

	public:
		CLASS_PROTOTYPE( AlertIdle );

		void							SetArgs  ( Event *ev );      
		void							AnimDone ( Event *ev );

		void							Begin    ( Actor &self );		
		BehaviorReturnCode_t			Evaluate ( Actor &self );
		void							End      ( Actor &self );

		virtual void					Archive  ( Archiver &arc );

	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private: 
		// Components
		MoveFromConeOfFire				_getOutOfTheWay;
		FollowInFormation				_follow;		
		MoveRandomDirection             _wander;

		// Member Vars
		float                           _nextFollowAttempt;
		float                           _nextWanderTime;
		
		unsigned int					_state;      
		bool                            _useTorsoAnim;
		bool							_unableToFollow;
		SafePtr<Actor> _self;		
   };


inline void AlertIdle::Archive( Archiver &arc	)
	{
	Behavior::Archive ( arc );
   
	// Archive Parameters
	arc.ArchiveString        ( &_followAnim            );
	arc.ArchiveString        ( &_torsoAnim             );
	arc.ArchiveFloat         ( &_baseIdleTime          );
	arc.ArchiveFloat		 ( &_emergencyDist		   );	
	arc.ArchiveFloat		 ( &_followDist			   );
	arc.ArchiveFloat		 ( &_wanderDist			   );

	// Archive Components
	arc.ArchiveObject        ( &_getOutOfTheWay        );
	arc.ArchiveObject        ( &_follow                );
	arc.ArchiveObject        ( &_wander                );
	


	// Archive Member Vars
	arc.ArchiveFloat         ( &_nextFollowAttempt     );	
	arc.ArchiveFloat         ( &_nextWanderTime        );
	arc.ArchiveUnsigned      ( &_state                 );
	arc.ArchiveBool          ( &_useTorsoAnim          );
	arc.ArchiveBool			 ( &_unableToFollow		   );
	
	arc.ArchiveSafePointer( &_self );
   
   }






//------------------------- CLASS ------------------------------
//
// Name:          Hibernate
// Base Class:    Behavior
//
// Description:   Makes the Actor use Work Helper Nodes
//                Note, this behavior makes extensive use of 
//                the CUSTOM helper node and REQUIRES that
//                the Node's customType = "hibernate"
//
// Method of Use: Statemachine or another behavior
//--------------------------------------------------------------
class Hibernate : public Behavior
   {
   public: // States
      typedef enum
      {
      HIBERNATE_FIND_CLOSEST_NODE,
      HIBERNATE_MOVING_TO_NODE,
      HIBERNATE_AT_NODE,
      HIBERNATE_START_HIBERNATE,
      HIBERNATE_HIBERNATE,
      HIBERNATE_END_HIBERNATE,
      HIBERNATE_HOLD,
	  HIBERNATE_WAIT,
      HIBERNATE_SUCCESSFUL,
      HIBERNATE_FAILED
      } hibernateStates_t;

	private: // Parameters
      
   protected:
      void                             _init                                ( Actor &self );      

      bool                             _setupFindClosestHibernateNode       ( Actor &self );
      void                             _setupFindClosestHibernateNodeFailed ( Actor &self );
      void                             _findClosestHibernateNode            ( Actor &self );
      void                             _findClosestHibernateNodeFailed      ( Actor &self );

      bool                             _setupMovingToHibernateNode          ( Actor &self );
      void                             _setupMovingToHibernateNodeFailed    ( Actor &self );
      void                             _moveToHibernateNode                 ( Actor &self );
      void                             _moveToHibernateNodeFailed           ( Actor &self );

      bool                             _setupAtHibernateNode                ( Actor &self );
      void                             _setupAtHibernateNodeFailed          ( Actor &self );
      void                             _atHibernateNode                     ( Actor &self );

      bool                             _setupHold                           ( Actor &self );
      void                             _setupHoldFailed                     ( Actor &self );
      void                             _hold                                ( Actor &self );

      void                             _startHibernate                      ( Actor &self );
      void                             _hibernate                           ( Actor &self );      
      void                             _endHibernate                        ( Actor &self );
	  void							   _wait								( Actor &self );
      
      
   public:
      CLASS_PROTOTYPE( Hibernate );

		void						            SetArgs  ( Event *ev );      
      void                             AnimDone ( Event *ev );

		void						            Begin    ( Actor &self );		
		BehaviorReturnCode_t					Evaluate ( Actor &self );
		void						            End      ( Actor &self );

		virtual void                     Archive  ( Archiver &arc );

   private: // Component Behaviors
      GotoPoint                        _gotoHelperNode;

   private: // Member Variables
      HelperNodePtr						   _node;            

      unsigned int                     _state;

      int                              _moveFailures; 

      float                            _nextMoveAttempt;   
      
      
      
   };

inline void Hibernate::Archive( Archiver &arc	)
   {
   Behavior::Archive ( arc );	    
   
   // Archive Parameters

   // Archive Components
   arc.ArchiveObject      ( &_gotoHelperNode  );

   // Archive Member Vars
   arc.ArchiveSafePointer ( &_node            );

   arc.ArchiveUnsigned    ( &_state           );

   arc.ArchiveInteger     ( &_moveFailures    );

   arc.ArchiveFloat       ( &_nextMoveAttempt );  
   
   
   }



//------------------------- CLASS ------------------------------
//
// Name:          GotoLiftPosition
// Base Class:    Behavior
//
// Description:   Makes the Actor use Lift Helper Nodes
//                Note, this behavior makes extensive use of 
//                the CUSTOM helper node and REQUIRES that
//                the Node's customType = "lift"
//
// Method of Use: Statemachine or another behavior
//--------------------------------------------------------------
class GotoLiftPosition : public Behavior
	{
	public: // States
		typedef enum
		{
		GLP_FIND_NODE,
		GLP_MOVING_TO_NODE,
		GLP_MOVE_FAILED,
		GLP_AT_NODE,		
		GLP_SUCCESSFUL,
		GLP_FAILED
		} GotoLiftPositionStates_t;

	private: // Parameters
      
	protected:
		void                             _init                                ( Actor &self );      

		void                             _findLiftNode                        ( Actor &self );		

		void                             _setupMovingToLiftNode               ( Actor &self );		
		void                             _moveToLiftNode                      ( Actor &self );

		void                             _setupMoveToLiftFailed               ( Actor &self );
		void                             _moveToLiftNodeFailed                ( Actor &self );
		

		void                             _setupAtLiftNode		                ( Actor &self );		
		void                             _atLiftNode		                    ( Actor &self );

		void                             _setupHold                           ( Actor &self );		
		void                             _hold                                ( Actor &self );

		void                             _warpToLiftNode                       ( Actor &self );
		void                             _warpToPathNode                       ( Actor &self );
      
      
	public:
		CLASS_PROTOTYPE( GotoLiftPosition );

		void								SetArgs  ( Event *ev );      
		void								AnimDone ( Event *ev );

		void								Begin    ( Actor &self );		
		BehaviorReturnCode_t				Evaluate ( Actor &self );
		void								End      ( Actor &self );
		void								FindNodes( Actor &self );

		virtual void						Archive  ( Archiver &arc );

   private: // Component Behaviors
      GotoPoint								_gotoHelperNode;

   private: // Member Variables
      HelperNodePtr							_node; 
      unsigned int							_state;
      int									_moveFailures; 
      float									_nextMoveAttempt;
	  Container<HelperNodePtr>				_availableNodes;
	  Container<HelperNodePtr>				_attemptedNodes;
      
   };

inline void GotoLiftPosition::Archive( Archiver &arc	)
   {
   Behavior::Archive ( arc );	    
   
   // Archive Parameters

   // Archive Components
   arc.ArchiveObject      ( &_gotoHelperNode  );

   // Archive Member Vars
   arc.ArchiveSafePointer ( &_node            );
   arc.ArchiveUnsigned    ( &_state           );
   arc.ArchiveInteger     ( &_moveFailures    );
   arc.ArchiveFloat       ( &_nextMoveAttempt );   

   int num , i;
   if ( arc.Saving() )
	{
		num = _availableNodes.NumObjects();

		arc.ArchiveInteger( &num );
		HelperNodePtr theNode;
		for( i = 1 ; i <= num ; i++ )
		{
			theNode = _availableNodes.ObjectAt(i);
			arc.ArchiveSafePointer( &theNode );
		}
	}
	else
	{
		arc.ArchiveInteger( &num );

		_availableNodes.Resize( num );

		for ( i = 1; i <= num; i++ )
		{
			HelperNodePtr theNode;
			HelperNodePtr *ptrTheNode;

			_availableNodes.AddObject( theNode );

			ptrTheNode = &_availableNodes.ObjectAt( i );

			arc.ArchiveSafePointer( ptrTheNode );
		}
	}

   if ( arc.Saving() )
	{
		num = _attemptedNodes.NumObjects();

		arc.ArchiveInteger( &num );
		HelperNodePtr theNode;
		for( i = 1 ; i <= num ; i++ )
		{
			theNode = _attemptedNodes.ObjectAt(i);
			arc.ArchiveSafePointer( &theNode );
		}
	}
	else
	{
		arc.ArchiveInteger( &num );

		for ( i = 1; i <= num; i++ )
		{
			HelperNodePtr theNode;
			arc.ArchiveSafePointer( &theNode );
			_attemptedNodes.AddObject( theNode );
		}
	}
	   
   }

//
// Oh great googly moogly this is weak.  Yes yes, I know this is a horrible
// horrible thing to do... But it's only temporary until I get all the
// behaviors split out into their own files.
//
#include "generalCombatWithRangedWeapon.hpp"






//
// ========================================================================
// Global Functions
// ========================================================================
//

// Yes, Actor should be const, but find.heuristic stuff complains if it is
PathNode* FindNode ( Actor &self, FollowPath *chase, unsigned int mask , PathNode* (*check)(PathNode* node) );





/*

//------------------------- CLASS ------------------------------
//
// Name:          Template
// Base Class:    Behavior
//
// Description:   Template that can be copied and pasted to
//                generate new behavior
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------

class Template : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public:  
		typedef enum
		{
		TEMPLATE_NUMBER_OF_STATES
		} MoveFCOFStates_t;


	//------------------------------------
	// Parameters
	//------------------------------------
	private: 
		str							_anim;		// --The animation that will be used ( Walk, Run, SideStep, etc )

	public:
		CLASS_PROTOTYPE( Template );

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
		

	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private:
		// Component Behaviors
		GotoPoint					_chase;          //-- Behavior that will steer us to our desired position

		// Member Vars
		int							_state;          //-- Maintains our Behavior's current State

		// Constants
		static const float          THE_CONSTANT;
	};


inline void Template::Archive( Archiver &arc	)
	{
	Behavior::Archive( arc );

	// Archive Parameters
	arc.ArchiveString  ( &_anim           );

	// Archive Components
	arc.ArchiveObject  ( &_chase          );

	// Archive Member Variables
	arc.ArchiveInteger ( &_state          );

	}

inline void Template::SetAnim( const str &anim )
	{
	_anim = anim;
	}


*/











#endif /* __BEHAVIORS_IDLE_UTIL_H__ */
