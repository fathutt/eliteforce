// GAME-11: Decomposed from behaviors_general.h
#ifndef __BEHAVIORS_MOVEMENT_H__
#define __BEHAVIORS_MOVEMENT_H__

#include "behavior.h"
#include "helper_node.h"
#include "actor.h"
#include "GoDirectlyToPoint.h"

//------------------------- CLASS ------------------------------
//
// Name:          WarpToPosition
// Base Class:    Behavior
//
// Description:   Attempts to Warp the Actor to the specified
//                position
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------

class WarpToPosition : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public:  
		typedef enum
		{
		WARP_TO_POSITION_CHECK_POSITION,
		WARP_TO_POSITION_WARP,
		WARP_TO_POSITION_FAILED,
		WARP_TO_POSITION_SUCCESS,
		WARP_TO_POSITION_NUMBER_OF_STATES
		} WarpToPosStates_t;


	//------------------------------------
	// Parameters
	//------------------------------------
	private: 
		Vector                      _position;

	public:
		CLASS_PROTOTYPE( WarpToPosition );

		void						SetArgs              ( Event *ev      );		
		void						Begin                ( Actor &self    );
		BehaviorReturnCode_t		Evaluate             ( Actor &self    );
		void						End                  ( Actor &self    );
		virtual void		        Archive              ( Archiver &arc  );

		// Mutators       
		void						SetPosition              ( const Vector &position );
		
	
	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:		
		void                        checkPosition        ( Actor &self );
		void                        checkPositionFailed  ( Actor &self );
		void                        warpToPosition       ( Actor &self );
		

	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private:
		// Member Vars
		int							_state;          //-- Maintains our Behavior's current State

	};

inline void WarpToPosition::SetPosition( const Vector &position )
	{
	_position = position;
	}

inline void WarpToPosition::Archive( Archiver &arc	)
	{
	Behavior::Archive( arc );

	// Archive Parameters
	arc.ArchiveVector  ( &_position           );

	// Archive Member Variables
	arc.ArchiveInteger ( &_state          );

	}


//------------------------- CLASS ------------------------------
//
// Name:          WarpToEntity
// Base Class:    Behavior
//
// Description:   Attempts to Warp the actor to the specified entity
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------

class WarpToEntity : public Behavior
	{
	//------------------------------------
	// States
	//------------------------------------
	public:  
		typedef enum
		{
		WARP_TO_ENTITY_SELECT_POSITION,		
		WARP_TO_ENTITY_WARP,
		WARP_TO_ENTITY_FAILED,
		WARP_TO_ENTITY_SUCCESS,
		WARP_TO_ENTITY_NUMBER_OF_STATES
		} WarpToEntStates_t;


		typedef enum
		{
		POSITION_REAR,
		POSITION_LEFT,
		POSITION_RIGHT,
		POSITION_FRONT,	
		POSITION_NUMBER_OF_POSITIONS
		} WarpToEntPositions_t;

	//------------------------------------
	// Parameters
	//------------------------------------
	private: 
		EntityPtr                      _entity;

	public:
		CLASS_PROTOTYPE( WarpToEntity );

		void						SetArgs               ( Event *ev      );		
		void						Begin                 ( Actor &self    );
		BehaviorReturnCode_t		Evaluate              ( Actor &self    );
		void						End                   ( Actor &self    );
		virtual void		        Archive               ( Archiver &arc  );

		// Mutators       
		void						SetEntity             ( Entity *ent );
		
	
	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:		
		void                        selectPosition        ( Actor &self );		
		void                        setupWarp             ( Actor &self );
		void                        warpToPosition        ( Actor &self );
		void                        warpToPositionFailed  ( Actor &self );
		

	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private:
		// Components      
		WarpToPosition							 _warp;

		// Member Vars
		unsigned int							 _state;          
		unsigned int							 _position;
		Vector									 _destination;

		// Static Constants
		static const float						 DIST_TO_ENTITY;
	};

inline void WarpToEntity::SetEntity( Entity *ent )
	{
	_entity = ent;
	}

inline void WarpToEntity::Archive( Archiver &arc )
	{
	Behavior::Archive( arc );

	// Archive Parameters
	arc.ArchiveSafePointer ( &_entity         );

	// Archive Components
	arc.ArchiveObject      ( &_warp           );

	// Archive Member Variables
	arc.ArchiveUnsigned    ( &_state          );
	arc.ArchiveUnsigned    ( &_position       );
	arc.ArchiveVector      ( &_destination    );

	}



//------------------------- CLASS ------------------------------
//
// Name:          GotoEntity
// Base Class:    Behavior
//
// Description:   Makes the Actor move to the specified entity
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------
class GotoEntity : public Behavior
{
	//------------------------------------
	// Parameters
	//------------------------------------
	private: 
		str                              _anim;  
		float                            _dist;
		EntityPtr                        _entity;
      
	public:
		CLASS_PROTOTYPE( GotoEntity );

										GotoEntity();

		void							SetArgs     ( Event *ev           );      
		void							Begin       ( Actor &self         );		
		BehaviorReturnCode_t			Evaluate    ( Actor &self         );
		void							End         ( Actor &self         );
		virtual void					Archive     ( Archiver &arc       );
      
		// Accessors
		void							SetEntity   ( Actor &self, Entity *ent         );
		void							SetAnim     ( const str &animName );
		void							SetDistance ( float distance      );
		Entity*							GetEntity	();

   private:      
      // Components      
      FollowPathToEntity               _chase;	  
};

inline Entity* GotoEntity::GetEntity()
{
	return _entity;
}

inline void GotoEntity::SetEntity( Actor &self, Entity *ent )
{
	if ( ent )
	{
		_entity = ent;
		_chase.SetGoal( ent, _dist,  self );
		_chase.Begin( self );
	}
}

inline void GotoEntity::SetAnim( const str &animName )
{
	_anim = animName;   
}

inline void GotoEntity::SetDistance( float distance )
{
	_dist = distance;
}

inline void GotoEntity::Archive( Archiver &arc	)
{
	Behavior::Archive      ( arc );

   // Archive Paramters
	arc.ArchiveString      ( &_anim );
	arc.ArchiveFloat       ( &_dist );
	arc.ArchiveSafePointer ( &_entity );

   // Archive Components
	arc.ArchiveObject      ( &_chase );	

   // Archive Member Variables
}


//------------------------- CLASS ------------------------------
//
// Name:          GotoPoint
// Base Class:    Behavior
//
// Description:   Makes the Actor move to the specified position
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------
class GotoPoint : public Behavior
{
	private: // Parameters
		str                              anim;  
		float                            dist;
		Vector                           point;

   protected:
      
   public:
      CLASS_PROTOTYPE( GotoPoint );

		void						            SetArgs     ( Event *ev              );      
		void						            Begin       ( Actor &self            );		
		BehaviorReturnCode_t					Evaluate    ( Actor &self            );
		void						            End         ( Actor &self            );
		virtual void                     Archive     ( Archiver &arc          );
      
      // Accessors
      void                             SetPoint    ( const Vector &position );
      void                             SetAnim     ( const str &animName    );
      void                             SetDistance ( float distance         );

   private:      
      // Components      
      FollowPathToPoint               _chase;
	  bool							  _chaseFailed;

};

inline void GotoPoint::Archive( Archiver &arc	)
{
	Behavior::Archive      ( arc );

   // Archive Paramters
	arc.ArchiveString      ( &anim  );
	arc.ArchiveFloat       ( &dist  );
	arc.ArchiveVector      ( &point );

   // Archive Components
	arc.ArchiveObject      ( &_chase );
	arc.ArchiveBool			( &_chaseFailed );
	

   // Archive Member Variables
}


#include "MoveRandomDirection.hpp"

//------------------------- CLASS ------------------------------
//
// Name:          MoveDirectlyToPoint
// Base Class:    Behavior
//
// Description:   Makes the Actor move to the specified position
//				  without regard for obstacle or worl avoidance
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------
class MoveDirectlyToPoint : public Behavior
{
public:
	CLASS_PROTOTYPE( MoveDirectlyToPoint );
	
	void							SetArgs     ( Event *ev              );      
	void							Begin       ( Actor &self            );		
	BehaviorReturnCode_t			Evaluate    ( Actor &self            );
	void							End         ( Actor &self            );
	virtual void					Archive     ( Archiver &arc          );
	
	// Accessors
	void							SetAnim     ( const str &animName    );
	void							SetPoint    ( const Vector &position );
	void							SetDistance ( const float distance   );
	
private:      
	str                             _anim;  
	float							_dist;
	// Components					
	GoDirectlyToPoint				_motion;
};

inline void MoveDirectlyToPoint::Archive( Archiver &arc	)
{
	Behavior::Archive      ( arc );

   // Archive Parameters
	arc.ArchiveString      ( &_anim  );
	arc.ArchiveFloat       ( &_dist  );

   // Archive Components
	arc.ArchiveObject      ( &_motion );

}


//------------------------- CLASS ------------------------------
//
// Name:          GotoSpecified
// Base Class:    Behavior
//
// Description:   Behavior that will the actor to a specified
//                entity, or pathnode.  This will mostly
//                be called from script, and will be a replacement
//                for the GotoPathNode Behavior
//
// Method of Use: State machine or another behavior
//--------------------------------------------------------------
class GotoSpecified : public Behavior
{
	//------------------------------------
	// States
	//------------------------------------
	public:  
		typedef enum
			{
			GOTO_SPEC_CHASE_TARGET,			
			GOTO_SPEC_HOLD,
			GOTO_SPEC_WARP_TO_PATH,
			GOTO_SPEC_WARP_TO_DESTINATION,
			GOTO_SPEC_SUCCESS,			
			GOTO_SPEC_FAILED,
			GOTO_SPEC_NUMBER_OF_STATES
			} GotoSpecifiedStates_t;

	public:
		typedef enum
			{
			GOTO_SPEC_CHASE_POSITION,
			GOTO_SPEC_CHASE_ENTITY,
			GOTO_SPEC_CHASE_NUMBER_OF_MODES,
			} GotoSpecifiedModes_t;

	//------------------------------------
	// Parameters
	//------------------------------------
	private: 
		str								_anim;  
		EntityPtr						_targetEntity;
		Vector							_targetPosition;
		EntityPtr						_headwatchTarget;
		bool							_forceToTarget;
		bool							_turnAtEnd ;
		int								_maxFailures;
      
	public:
		CLASS_PROTOTYPE( GotoSpecified );

		void							SetArgs			   ( Event *ev              );      
		void                            AnimDone		   ( Event *ev              );
		void							Begin			   ( Actor &self            );		
		BehaviorReturnCode_t			Evaluate		   ( Actor &self            );
		void							End				   ( Actor &self            );
		virtual void					Archive            ( Archiver &arc          );
      
		// Accessors		
		void							SetAnim			   ( const str &animName    );
		void                            SetEntity		   ( Entity *ent            );
		void                            SetPosition		   ( const Vector &pos      );
		void                            SetHeadwatchTarget ( Entity *ent            );
		void                            SetForce           ( bool force             );
		

	//-------------------------------------
	// Internal Functionality
	//-------------------------------------
	protected:
		void							setupChasePosition     ( Actor &self );
		void                            setupChaseEntity       ( Actor &self );
		void                            setupWarpToPathNode    ( Actor &self );
		void                            setupWarpToDestination ( Actor &self );
		void                            setupHold              ( Actor &self );

		void                            chasePosition          ( Actor &self );
		void                            chaseEntity            ( Actor &self );
		void                            warpToNearestPathNode  ( Actor &self );
		void                            warpToDestination      ( Actor &self );
		void                            hold                   ( Actor &self );
		void							setAngles			   ( Actor &self );

		void                            chaseFailed            ( Actor &self );



	//-------------------------------------
	// Member Variables
	//-------------------------------------
	private:      
		// Components      
		GotoPoint					_chasePosition;
		GotoEntity					_chaseEntity;
		WarpToEntity                _warpToEntity;
		WarpToPosition              _warpToPosition;

		// Member Variables
		unsigned int	            _state;
		unsigned int                _mode;		
		int                         _moveFailures;
		float                       _holdTime;
		bool                        _attemptedPathWarp;
		Vector						_endAngles;

		// Constants
		static const float          DIST_TO_TARGET_POSITION;
		static const float          DIST_TO_TARGET_ENTITY;
};

inline void GotoSpecified::SetAnim ( const str &animName )
{
	_anim = animName;
}

inline void GotoSpecified::SetEntity ( Entity *ent )
{
	_targetEntity = ent;
	_mode = GOTO_SPEC_CHASE_ENTITY;
}

inline void GotoSpecified::SetPosition ( const Vector &pos )
{
	_targetPosition = pos;
	_mode = GOTO_SPEC_CHASE_POSITION;
}

inline void GotoSpecified::SetHeadwatchTarget( Entity *ent )
{
	_headwatchTarget = ent;
}

inline void GotoSpecified::SetForce ( bool force )
{
	_forceToTarget = force;
}

inline void GotoSpecified::Archive( Archiver &arc	)
{
	Behavior::Archive      ( arc );

   // Archive Paramters
	arc.ArchiveString      ( &_anim              );
	arc.ArchiveSafePointer ( &_targetEntity      );
	arc.ArchiveVector      ( &_targetPosition    );
	arc.ArchiveSafePointer ( &_headwatchTarget   );
	arc.ArchiveBool        ( &_forceToTarget     );
	arc.ArchiveBool		   ( &_turnAtEnd		 );

   // Archive Components
	arc.ArchiveObject      ( &_chasePosition     );
	arc.ArchiveObject      ( &_chaseEntity       );
	arc.ArchiveObject      ( &_warpToEntity      );
	arc.ArchiveObject      ( &_warpToPosition    );

   // Archive Member Variables
	arc.ArchiveUnsigned    ( &_state             );	
	arc.ArchiveUnsigned    ( &_mode              );
	arc.ArchiveInteger     ( &_moveFailures      );
	arc.ArchiveFloat       ( &_holdTime          );
	arc.ArchiveBool        ( &_attemptedPathWarp );
	arc.ArchiveVector	   ( &_endAngles         );
	arc.ArchiveInteger	   ( &_maxFailures		 );
}

#endif /* __BEHAVIORS_MOVEMENT_H__ */
