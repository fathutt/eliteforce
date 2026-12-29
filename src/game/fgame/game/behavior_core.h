// GAME-11: Decomposed from behavior.h
#ifndef __BEHAVIOR_CORE_H__
#define __BEHAVIOR_CORE_H__

#include "behavior.h"
#include "behavior_watch.h"

class Idle : public Behavior
	{
	private:
		float						nexttwitch;

	public:
      CLASS_PROTOTYPE( Idle );

      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t	Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void Idle::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveFloat( &nexttwitch );
   }

class Pain : public Behavior
	{
	private:
		int						current_pain_type;
		int						pain_anim_number;
		qboolean					anim_done;
		int						number_of_pains;
		int						max_pains;

	public:
      CLASS_PROTOTYPE( Pain );

		void						AnimDone( Event *ev );

		void						SetPainAnim( Actor &self, int new_pain_type, int new_anim_number );
		int						GetNumberOfPainAnims( Actor &self, int new_pain_type );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void Pain::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

	arc.ArchiveInteger( &current_pain_type );
	arc.ArchiveInteger( &pain_anim_number );
	arc.ArchiveBoolean( &anim_done );
	arc.ArchiveInteger( &number_of_pains );
	arc.ArchiveInteger( &max_pains );
   }

class FallToDeath : public Behavior
   {
   private:
		float forwardmove;
		float sidemove;
		float distance;
		float time;
		float speed;
		str   startAnim;
		str   fallAnim;
		str   deathAnim;
		Vector yaw_forward;
		Vector yaw_left;
		qboolean did_impulse;
		float  impulse_time;

		qboolean animdone;
		int state;
	
	public:
		CLASS_PROTOTYPE( FallToDeath );
		
		                     FallToDeath();
		void						SetArgs( Event *ev );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
      
	};

inline void FallToDeath::Archive
   (
	Archiver &arc
	)
	{
   Behavior::Archive( arc );

	arc.ArchiveFloat( &forwardmove );
	arc.ArchiveFloat( &sidemove );
	arc.ArchiveFloat( &distance );
	arc.ArchiveFloat( &time );
	arc.ArchiveFloat( &speed );
	arc.ArchiveString( &startAnim );
	arc.ArchiveString( &fallAnim );
	arc.ArchiveString( &deathAnim );
	arc.ArchiveVector( &yaw_forward );
	arc.ArchiveVector( &yaw_left );
	arc.ArchiveBoolean( &did_impulse );
	arc.ArchiveFloat( &impulse_time );
	arc.ArchiveBoolean( &animdone );
	arc.ArchiveInteger( &state );
	}

class GotoPathNode : public Behavior
	{
	private:
		TurnTo					turnto;
		FollowPath				*chase;
		int						state;
		qboolean					usevec;
		//float						time;
		str						anim;
		EntityPtr				goalent;
		Vector					goal;
		EntityPtr				entity_to_watch;
		HeadWatch				head_watch;
		bool					_followingEntity;

	public:
      CLASS_PROTOTYPE( GotoPathNode );

									GotoPathNode();
		void						SetArgs( Event *ev );
		void						SetGoal( PathNode *node );
		void						AnimDone( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void GotoPathNode::Archive( Archiver &arc )
{
	Behavior::Archive( arc );

	arc.ArchiveObject( &turnto );

	// Archive chase last

	arc.ArchiveInteger( &state );
	arc.ArchiveBoolean( &usevec );
	//arc.ArchiveFloat( &time );
	arc.ArchiveString( &anim );
	arc.ArchiveSafePointer( &goalent );
	arc.ArchiveVector( &goal );
	arc.ArchiveSafePointer( &entity_to_watch );
	arc.ArchiveObject( &head_watch );
	arc.ArchiveBool( &_followingEntity );

	if ( arc.Saving() )
	{
	   arc.ArchiveObject( chase );
	}
	else
	{
		if ( _followingEntity )
			chase = new FollowPathToEntity;
		else
			chase = new FollowPathToPoint;

	   arc.ArchiveObject( chase );
	}
}


class Flee : public Behavior
	{
	private:
		FollowPathToPoint		chase;
		str						anim;
		PathNodePtr				flee_node;

	public:
      CLASS_PROTOTYPE( Flee );

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		void						FindFleeNode( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void Flee::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

	arc.ArchiveObject( &chase );
   arc.ArchiveString( &anim );
	arc.ArchiveSafePointer( &flee_node );
   }

class AimAndMelee : public Behavior
	{
	private:
		Aim						aim;
		int						mode;
		int						maxshots;
		int						numshots;
		qboolean					animdone;
		str						anim_name;

	public:
      CLASS_PROTOTYPE( AimAndMelee );

									AimAndMelee();
		void						SetArgs( Event *ev );
		void						AnimDone( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void AimAndMelee::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveObject( &aim );
   arc.ArchiveInteger( &mode );
   arc.ArchiveInteger( &maxshots );
   arc.ArchiveInteger( &numshots );
   arc.ArchiveBoolean( &animdone );
	arc.ArchiveString( &anim_name );
   }

class JumpToPathNode : public Behavior
	{
	private:
		Jump						jump;
	public:
      CLASS_PROTOTYPE( JumpToPathNode );

		void						SetArgs( Event *ev );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void JumpToPathNode::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveObject( &jump );
   }

class LeapToEnemy : public Behavior
   {
	private:		
		Jump  jump;

	public:
      CLASS_PROTOTYPE( LeapToEnemy );

		void						SetArgs( Event *ev );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void LeapToEnemy::Archive
   (
	Archiver &arc
	)
	{
	Behavior::Archive( arc );
	arc.ArchiveObject(&jump );

	}

#endif /* __BEHAVIOR_CORE_H__ */
