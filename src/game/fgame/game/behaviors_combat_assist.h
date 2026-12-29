// GAME-11: Decomposed from behaviors_general.h
#ifndef __BEHAVIORS_COMBAT_ASSIST_H__
#define __BEHAVIORS_COMBAT_ASSIST_H__

#include "behavior.h"
#include "behavior_combat.h"
#include "rotateToEntity.hpp"
#include "doAttack.hpp"
#include "helper_node.h"
#include "actor.h"

//------------------------- CLASS ------------------------------
//
// Name:          Strafe
// Base Class:    Behavior
//
// Description:   Makes the Actor strafe
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------
class Strafe : public Behavior
{
   public:  // Modes
      enum
      {
      STRAFE_LEFT,
      STRAFE_RIGHT,
      STRAFE_RANDOM,
      STRAFE_NUMBER_OF_MODES
      };

	private: // Parameters
      unsigned int                     mode;

   protected:
      void                             _init          ( Actor &self            );
      void                             _setAnim       ( Actor &self            );
      
   public:
      CLASS_PROTOTYPE( Strafe );

		void						            SetArgs     ( Event *ev              );
      void                             AnimDone    ( Event *ev              );
		void						            Begin       ( Actor &self            );		
		BehaviorReturnCode_t					Evaluate    ( Actor &self            );
		void						            End         ( Actor &self            );
		virtual void                     Archive     ( Archiver &arc          );
      
      // Accessors
      void                             SetMode ( unsigned int strafeMode         );

   private:
      str                              _anim;
      bool                             _canStrafe;
      bool                             _strafeComplete;

      
};

inline void Strafe::Archive( Archiver &arc	)
{
	Behavior::Archive      ( arc );

   // Archive Paramters
	arc.ArchiveUnsigned    ( &mode );

   // Archive Components
	
   // Archive Member Variables
   arc.ArchiveString      ( &_anim           );
   arc.ArchiveBool        ( &_canStrafe      );
   arc.ArchiveBool        ( &_strafeComplete );
}


//------------------------- CLASS ------------------------------
//
// Name:          CircleStrafeEntity
// Base Class:    Behavior
//
// Description:   Makes the Actor circle strafe
//
// Method of Use: State machine or another behavior
//
// ** Needs Additional Work **
//--------------------------------------------------------------
class CircleStrafeEntity   : public Behavior
	{
	private: //Parameters
		str                 _type;
		float               _radius;
		str                 _legAnim;
		bool                _clockwise;
		float				_testDistance;

				
	public:
		CLASS_PROTOTYPE( CircleStrafeEntity );

		void						SetArgs         ( Event *ev          );
		void						Begin           ( Actor &self        );
		BehaviorReturnCode_t		Evaluate        ( Actor &self        );
		void						End             ( Actor &self        );
		virtual void				Archive         ( Archiver &arc      );

		void						SetType         ( const str &type    );
		void						SetRadius       ( float radius       );
		void						SetAnim         ( const str &anim    );
		void						SetClockwise    ( bool clockwise     );
		void						SetTestDistance ( float testDistance );

	protected: //Functions
		Entity*						_getStrafeTarget( Actor &self , const str &target );
		void						_checkParameters(Event *ev);
		qboolean					_checkIfStuck(Actor &self);
		void						_init( Actor &self );
		
		
	private: //Member Vars
		Wander						_wander;
		EntityPtr					_strafeTarget;
		Vector						_lastPosition;
		int							_moveAttempts;      
		Vector						_holdAngles;
		bool						_failed;
		float						_recheckTime;

		float						_startWanderTime;      
				

	};

inline void CircleStrafeEntity::SetType( const str &type )
{  
	_type = type;
}

inline void CircleStrafeEntity::SetRadius( float radius )
{
	_radius = radius;
}

inline void CircleStrafeEntity::SetAnim( const str &anim )
{
	_legAnim = anim;
}

inline void CircleStrafeEntity::SetClockwise( bool clockwise )
{
	_clockwise = clockwise;
}

inline void CircleStrafeEntity::SetTestDistance( float testDistance )
{
	_testDistance = testDistance;
}

inline void CircleStrafeEntity::Archive (	Archiver &arc )
{
	Behavior::Archive( arc );
	
	// Archive Parameters
	arc.ArchiveString      ( &_type         );
	arc.ArchiveFloat       ( &_radius       );
	arc.ArchiveString      ( &_legAnim      );
	arc.ArchiveBool        ( &_clockwise    );
	arc.ArchiveFloat       ( &_testDistance );

	// Archive Member Vars
	arc.ArchiveObject      ( &_wander       );
	arc.ArchiveSafePointer ( &_strafeTarget );
	arc.ArchiveVector      ( &_lastPosition );
	arc.ArchiveInteger     ( &_moveAttempts );
	arc.ArchiveVector      ( &_holdAngles   );
	arc.ArchiveBool        ( &_failed       );
	arc.ArchiveFloat       ( &_recheckTime  );

	arc.ArchiveFloat( &_startWanderTime );
}




//------------------------- CLASS ------------------------------
//
// Name:          MoveToDistanceFromEnemy
// Base Class:    Behavior
//
// Description:   Takes information from all the enemies in the
//                actors hate list and uses them to get the
//                best vector away from them.
//
// Method of Use: State Machine or other Behaviors
//--------------------------------------------------------------
class MoveToDistanceFromEnemy : public Behavior
   {
	public: // States		
		typedef enum
			{
			MOVE_TO_DISTANCE_STATE_SEARCHING_FOR_SPOT,        
			MOVE_TO_DISTANCE_STATE_FOUND_SPOT,                
			MOVE_TO_DISTANCE_STATE_SEARCHING_FOR_NODE,
			MOVE_TO_DISTANCE_STATE_FOUND_NODE,                
			MOVE_TO_DISTANCE_STATE_NO_SPOT,
			MOVE_TO_DISTANCE_NUMBER_OF_STATES
			} MoveToDistanceStates_t;

   private:
      str   _anim;
      float _distance;

	public:
      CLASS_PROTOTYPE( MoveToDistanceFromEnemy );

		void						SetArgs     ( Event *ev     );		
		void						Begin       ( Actor &self   );
		BehaviorReturnCode_t	Evaluate    ( Actor &self   );
		void						End         ( Actor &self   );
	   virtual void         Archive     ( Archiver &arc );

      // Accessors
      void                 SetAnim     ( const str &anim );
      void                 SetDistance ( float distance  );
		

	protected:
		void                 _checkParameters ( Event *ev   );
      PathNode            *_FindNode        ( Actor &self );      

	private:
      // Components
      FollowPathToPoint		_chase;

      // Member Vars
		int						_state;
		float						_nextsearch;
      Vector               _away;
      Vector               _toTeam;

   };

inline void MoveToDistanceFromEnemy::Archive( Archiver &arc )
   {
   Behavior::Archive( arc );

	// Archive Parameters
   arc.ArchiveString ( &_anim );
   arc.ArchiveFloat  ( &_distance );
   
   // Archive Components
   arc.ArchiveObject ( &_chase      );

	// Archive Member Vars   
   arc.ArchiveInteger( &_state      );
   arc.ArchiveFloat  ( &_nextsearch );	
   arc.ArchiveVector ( &_away       );
   arc.ArchiveVector ( &_toTeam     );
   }




//Bleh
#include "MoveRandomDirection.hpp"


//------------------------- CLASS ------------------------------
//
// Name:          BackAwayFromEnemy
// Base Class:    Behavior
//
// Description:   Template that can be copied and pasted to
//                generate new behavior
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------

class BackAwayFromEnemy : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public:  
		typedef enum
		{
		BAFE_SELECT_STATE,
		BAFE_BACK_AWAY,
		BAFE_BACK_AWAY_FAILED,
		BAFE_BACK_AWAY_SUCCESS,
		BAFE_NUMBER_OF_STATES
		} BAFEStates_t;


	//------------------------------------
	// Parameters
	//------------------------------------
	private: 
		str							_anim;		
		float						_dist;
		float						_minDist;

	public:
		CLASS_PROTOTYPE( BackAwayFromEnemy );

		void						SetArgs              ( Event *ev      );		
		void						AnimDone			 ( Event *ev      );
		void						Begin                ( Actor &self    );
		BehaviorReturnCode_t		Evaluate             ( Actor &self    );
		void						End                  ( Actor &self    );
		virtual void		        Archive              ( Archiver &arc  );

		// Mutators       
		void						SetAnim              ( const str &anim );
		void						SetDist				 ( float dist      );
		void						SetMinDist			 ( float minDist   );
		
	
	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:		
		void						selectState			( Actor &self );
		void						setupMoveRandom		( Actor &self );
		void						moveRandom			( Actor &self );
		void						moveRandomFailed    ( Actor &self );

	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private:
		// Component Behaviors
		MoveRandomDirection			_moveRandom;     //-- Behavior that will steer us to our desired position

		// Member Vars
		int							_state;          //-- Maintains our Behavior's current State

	};


inline void BackAwayFromEnemy::Archive( Archiver &arc	)
{
	Behavior::Archive( arc );

	// Archive Parameters
	arc.ArchiveString  ( &_anim           );
	arc.ArchiveFloat   ( &_dist			  );
	arc.ArchiveFloat   ( &_minDist		  );

	// Archive Components
	arc.ArchiveObject  ( &_moveRandom     );

	// Archive Member Variables
	arc.ArchiveInteger ( &_state          );

}

inline void BackAwayFromEnemy::SetAnim( const str &anim )
{
	_anim = anim;
}

inline void BackAwayFromEnemy::SetDist( float dist )
{
	_dist = dist;
}

inline void BackAwayFromEnemy::SetMinDist( float dist )
{
	_minDist = dist;
}





//------------------------- CLASS ------------------------------
//
// Name:          DoBeamAttack
// Base Class:    Behavior
//
// Description:   Rotates the Actor towards its enemy then
//                plays the specified attack animation
//                Similar to the Do Attack Behavior,
//                This one is setup to use and do beam/laser
//                types of attacks
//                
//
// Method of Use: State machine or called from another behavior
//--------------------------------------------------------------
class DoBeamAttack : public Behavior
	{
	private: // Parameters
		str								tagName;
		str								beamShader;
		str								impactModel;
		str								flashModel;
		str								anim;      
		float							damage;
		float							time;
		float							turnspeed;       
		bool							trackEnemy;
		int								beamCount;
		bool							useRotation;
      

	public: // States
		enum
			{
			BEAMATTACK_SETUP,
			BEAMATTACK_ROTATE,
			BEAMATTACK_START_ANIM,
			BEAMATTACK_START_ATTACK,
			BEAMATTACK_ATTACKING,
			BEAMATTACK_COMPLETE,
			BEAMATTACK_FAILED,
			};

	protected:
		void							_setupRotate	( Actor &self );
		void							_rotate			( Actor &self );
		void							_playAttackAnim	( Actor &self );
		void							_startAttack	( Actor &self );      
		void							_createBeam		( Actor &self );
		void							_updateBeam		( Actor &self );
		void							_attackFailed	( Actor &self );

		bool							_canAttack		( Actor &self );
		trace_t							_beamAttackTrace( Actor &self , const Vector &startPos );

	public:
		CLASS_PROTOTYPE( DoBeamAttack );

		void							SetArgs		( Event *ev     );      
		void							AnimDone	( Event *ev     );
		void							Begin		( Actor &self   );		
		BehaviorReturnCode_t			Evaluate	( Actor &self   );
		void							End			( Actor &self   );
		virtual void					Archive		( Archiver &arc );

	private:
		unsigned int					_state;
		RotateToEntity					_rotateBehavior;
		float							_endTime;
		bool							_initialRotationComplete;
		//EntityPtr						_beam;
		Vector							_beamEndPos;
		Container<EntityPtr>			_beamList;
      

	static const float					BEAMATTACK_SPREADFACTOR;
       
	};

inline void DoBeamAttack::Archive( Archiver &arc	)
{
	int num , i;
	Behavior::Archive( arc );	    
	EntityPtr beam;

	// Archive Parameters
	arc.ArchiveString		( &tagName					);
	arc.ArchiveString		( &beamShader				);
	arc.ArchiveString		( &impactModel				);
	arc.ArchiveString		( &flashModel				);
	arc.ArchiveString		( &anim						);
	arc.ArchiveFloat		( &damage					);
	arc.ArchiveFloat		( &time						);
	arc.ArchiveFloat		( &turnspeed				);   
	arc.ArchiveBool			( &trackEnemy				);
	arc.ArchiveInteger		( &beamCount				);
	arc.ArchiveBool			( &useRotation				);
   

   // Archive Components

	// Archive Member Vars
	arc.ArchiveUnsigned		( &_state					);
	arc.ArchiveObject		( &_rotateBehavior			);
	arc.ArchiveFloat		( &_endTime					);
	arc.ArchiveBool			( &_initialRotationComplete	);	

	//arc.ArchiveSafePointer( &_beam	);

	arc.ArchiveVector		( &_beamEndPos				);

	if ( arc.Saving() )
		{
		num = _beamList.NumObjects();
		arc.ArchiveInteger( &num );


		for ( i = 1 ; i <= num; i++ )
			{
			beam = _beamList.ObjectAt( i );
			arc.ArchiveSafePointer( &beam );
			}
		}
	else
		{
		EntityPtr *beamPtr;

		arc.ArchiveInteger( &num );

		_beamList.ClearObjectList();
		_beamList.Resize( num );

		for ( i = 1 ; i <= num ; i++ )
			{
			_beamList.AddObject( beam );

			beamPtr = &_beamList.ObjectAt( i );

			arc.ArchiveSafePointer( beamPtr );
			}

		}

}

//------------------------- CLASS ------------------------------
//
// Name:          FireWeapon
// Base Class:    Behavior
//
// Description:   Behavior that plays the specified Fire Animation                
//
// Method of Use: Called From StateMachine or another behavior
//--------------------------------------------------------------
class FireWeapon : public Behavior
   {
   private: //Parameters
      str                  _anim;      
      
   public:
      CLASS_PROTOTYPE( FireWeapon );

							FireWeapon();

		void						SetArgs  ( Event *ev       );		
		void						Begin    ( Actor &self     );
		BehaviorReturnCode_t	Evaluate ( Actor &self     );
		void						End      ( Actor &self     );
	   virtual void         Archive  ( Archiver &arc   );
      void                 SetAnim  ( const str &anim );
	  void					SetTarget ( Entity *target ) { _target = target; }
	  void					SetTargetPosition( const Vector &targetPos );
	  
      

   protected:      
      void                 _stopFire ( Actor &self );
   
   private: //Member Vars
      int                  _totalShots;
      int                  _frameCount;      
      float                _currentYaw;
      float                _currentPitch;
      Vector               _aimAngles;
      Vector               _targetPosition;      
      EntityPtr            _target;	  
      qboolean             _attacking;
	  bool				   _havePosition;

      
      

   };

inline void FireWeapon::Archive( Archiver &arc )
   {
   Behavior::Archive ( arc );
   
   // Archive Parameters
   arc.ArchiveString      ( &_anim );      
   
   // Archive Components

   // Archive Member Vars
   arc.ArchiveInteger     ( &_totalShots     );
   arc.ArchiveInteger     ( &_frameCount     );
   arc.ArchiveFloat       ( &_currentYaw     );
   arc.ArchiveFloat       ( &_currentPitch   );
   arc.ArchiveVector      ( &_aimAngles      );
   arc.ArchiveVector      ( &_targetPosition );
   arc.ArchiveSafePointer ( &_target         );
   arc.ArchiveBoolean     ( &_attacking      );
   arc.ArchiveBool		  ( &_havePosition   );
   
   }



//
// Sigh
//
#include "closeInOnEnemy.hpp"
//
// ========================================================================
// MetaBehaviors 
// New ( Larger Scope ) Behaviors like "UseCover" or "GeneralCombat"
// The reason for these is that constraints with the state machine are 
// preventing me from achieving the kinds of results that we need.
//
// I am shooting for a "building block" methodolgy here, I hope to utilize
// many of the behaviors we already have ( likely with a few accessor/mutator
// additions ) to build up these large meta behaviors
// ========================================================================
//


//------------------------- CLASS ------------------------------
//
// Name:          SimpleMelee
// Base Class:    Behavior
//
// Description:   The Actor will rush at the enemy until it
//                is within the specified melee range.  Then
//                it will do melee attacks until it can't
//                see the enemy.  If it can't see the enemy or
//                can't get to the enemy, it will attempt to
//                circle strafe until it can get in range 
//
// Method of Use: Statemachine or another behavior
//
// Required Animations:
//				 -- Component Requirements
				 
// Component Behaviors:
//				 -- CloseInOnEnemy
//				 --	CircleStrafeEntity
//				 -- DoAttack
//
//--------------------------------------------------------------
class SimpleMelee : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public: 
		enum
			{
			SIMPLE_MELEE_SELECT_STATE,
			SIMPLE_MELEE_RUSH_ENEMY,
			SIMPLE_MELEE_CIRCLE_STRAFE,
			SIMPLE_MELEE_ATTACK,		 
			SIMPLE_MELEE_HOLD
			};

	//------------------------------------
	// Parameters
	//------------------------------------
	private: // Parameters
		str                              rushAnim;
		str                              attackAnim;
		float                            meleeDist;
		float                            turnSpeed;

	public:
		CLASS_PROTOTYPE( SimpleMelee );

		void							SetArgs       ( Event *ev       );      
		void							AnimDone      ( Event *ev       );
		void							Begin         ( Actor &self     );		
		BehaviorReturnCode_t			Evaluate      ( Actor &self     );
		void							End           ( Actor &self     );
		void							SetRushAnim   ( const str& anim );
		void							SetAttackAnim ( const str& anim );
		void							SetMeleeDist  ( float dist      );
		void							SetTurnSpeed  ( float turnspeed );

		virtual void					Archive       ( Archiver &arc   );

	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:
		void                             _init             ( Actor &self );
		void                             _selectState      ( Actor &self );

		void                             _setupRush        ( Actor &self );
		void                             _rush             ( Actor &self );

		void                             _setupStrafe      ( Actor &self );
		void                             _strafe           ( Actor &self );

		void                             _setupMeleeAttack ( Actor &self );
		void                             _meleeAttack      ( Actor &self );

		void                             _setupHold        ( Actor &self );
		void                             _hold             ( Actor &self );


	//-------------------------------------
	// Member Variables
	//-------------------------------------

	private: 
		// Component Behaviors
		CloseInOnEnemy                  _rushEnemy;
		CircleStrafeEntity              _circleStrafe;
		DoAttack                        _attack;

		// Member Variables
		unsigned int					_state; 
		float							_holdTime;
		int								_holdCount;
		bool							_strafeClockwise;
		int								_strafeAttempts;
		float							_nextStrafeTime;
		float							_nextEnemyCheckTime;
		SafePtr<Actor> _self;

   };


inline void SimpleMelee::Archive( Archiver &arc	)
   {
   Behavior::Archive ( arc );
   
   // Archive Parameters
   arc.ArchiveString        ( &rushAnim               );
   arc.ArchiveString        ( &attackAnim             );
   arc.ArchiveFloat         ( &meleeDist              );
   arc.ArchiveFloat         ( &turnSpeed              );

   // Archive Components
   arc.ArchiveObject        ( &_rushEnemy             );
   arc.ArchiveObject        ( &_circleStrafe          );
   arc.ArchiveObject        ( &_attack                );

   // Archive Member Vars
   arc.ArchiveUnsigned      ( &_state                 );
   arc.ArchiveFloat			( &_holdTime			  );
   arc.ArchiveInteger       ( &_holdCount             );
   arc.ArchiveBool          ( &_strafeClockwise       );
   arc.ArchiveInteger       ( &_strafeAttempts        );
   arc.ArchiveFloat         ( &_nextStrafeTime        );
   arc.ArchiveFloat         ( &_nextEnemyCheckTime    );
   
   arc.ArchiveSafePointer( &_self );
   
   }





#endif /* __BEHAVIORS_COMBAT_ASSIST_H__ */
