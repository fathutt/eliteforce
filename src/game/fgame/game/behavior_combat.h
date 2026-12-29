// GAME-11: Decomposed from behavior.h
#ifndef __BEHAVIOR_COMBAT_H__
#define __BEHAVIOR_COMBAT_H__

#include "behavior.h"
#include "behavior_watch.h"

class Shock : public Behavior
	{
	private:
		EntityPtr				beam;
		str						tag_name;
		float						damage;
		qboolean					already_started;
		float						random_angle;
		str                  beamShader;
		float                z_offset;

	public:
      CLASS_PROTOTYPE( Shock );

									Shock();
		void						SetArgs( Event *ev );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
		virtual void         Archive( Archiver &arc );
	};

inline void Shock::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveSafePointer( &beam );
	arc.ArchiveString( &tag_name );
	arc.ArchiveFloat( &damage );
	arc.ArchiveBoolean( &already_started );
	arc.ArchiveFloat( &random_angle );
	arc.ArchiveString( &beamShader );
	arc.ArchiveFloat( &z_offset );
   }

class PickupEntity : public Behavior
	{
	private:
		str						pickup_anim_name;
		qboolean					anim_done;
		EntityPtr				ent_to_pickup;

	public:
      CLASS_PROTOTYPE( PickupEntity );

		void						SetArgs( Event *ev );
		void						AnimDone( Event *ev );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void PickupEntity::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveString( &pickup_anim_name );
   arc.ArchiveBoolean( &anim_done );
   arc.ArchiveSafePointer( &ent_to_pickup );
   }

class ThrowEntity : public Behavior
	{
	private:
		str						throw_anim_name;
		qboolean					anim_done;

	public:
      CLASS_PROTOTYPE( ThrowEntity );

		void						SetArgs( Event *ev );
		void						AnimDone( Event *ev );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void ThrowEntity::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveString( &throw_anim_name );
   arc.ArchiveBoolean( &anim_done );
   }

class Wander : public Behavior
	{
	private:
		//ObstacleAvoidance    avoid;
		str						anim;
      float                avoidtime;
      Vector               avoidvec;

	public:
      CLASS_PROTOTYPE( Wander );

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void Wander::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   //arc.ArchiveObject( &avoid );
   arc.ArchiveString( &anim );
   arc.ArchiveFloat( &avoidtime );
   arc.ArchiveVector( &avoidvec );
   }

class GetCloseToPlayer : public Behavior
	{
	private:
		str						anim;
		FollowPathToEntity	chase;
		Wander					wander;
		qboolean					forever;
		float						next_think_time;
		float                speed;		

	public:
      CLASS_PROTOTYPE( GetCloseToPlayer );

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void GetCloseToPlayer::Archive
	(
	Archiver &arc
	)

   {
   Behavior::Archive( arc );

   arc.ArchiveString( &anim );
   arc.ArchiveObject( &chase );
	arc.ArchiveObject( &wander );
	arc.ArchiveBoolean( &forever );
	arc.ArchiveFloat( &next_think_time );
	arc.ArchiveFloat( &speed );	
   }

class Investigate : public Behavior
{
private:
	FollowPathToPoint		chase;
	str						moveanim;
	str						lookaroundanim;
	Vector					goal;
	float					curioustime;
	float					lookaroundtime;
	float					lookaroundtime_end;
	TurnTo					turnto;
	float					investigate_time;
	int						mode;
	Vector					start_pos;
	float					start_yaw;
	qboolean				return_to_original_location;
	
public:
	CLASS_PROTOTYPE( Investigate );
	Investigate();
	void					SetArgs( Event *ev );
	void					ShowInfo( Actor &self );
	void					Begin( Actor &self );
	BehaviorReturnCode_t	Evaluate( Actor &self );
	void					End( Actor &self );
	virtual void			Archive( Archiver &arc );
};

inline void Investigate::Archive
(
	Archiver &arc
	)
{
	Behavior::Archive( arc );
	
	arc.ArchiveObject( &chase );
	arc.ArchiveString( &moveanim );
	arc.ArchiveString( &lookaroundanim );
	arc.ArchiveVector( &goal );
	arc.ArchiveFloat( &curioustime );
	arc.ArchiveFloat( &lookaroundtime );
	arc.ArchiveFloat( &lookaroundtime_end );
	arc.ArchiveObject( &turnto );
	arc.ArchiveFloat( &investigate_time );
	arc.ArchiveInteger( &mode );
	arc.ArchiveVector( &start_pos );
	arc.ArchiveFloat( &start_yaw );
	arc.ArchiveBoolean( &return_to_original_location  );
}


#endif /* __BEHAVIOR_COMBAT_H__ */
