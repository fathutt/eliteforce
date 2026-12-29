// GAME-11: Decomposed from behavior.h
#ifndef __BEHAVIOR_SPECIAL_H__
#define __BEHAVIOR_SPECIAL_H__

#include "behavior.h"
#include "behavior_combat.h"

class Teleport : public Behavior
	{
	private:
	public:
      CLASS_PROTOTYPE( Teleport );

      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		qboolean					TestPosition( Actor &self, int test_pos, Vector &good_position, qboolean use_enemy_dir );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	};

class TeleportToPlayer : public Behavior
	{
	private:
	public:
		CLASS_PROTOTYPE( TeleportToPlayer );

      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		qboolean					TestPosition( Actor &self, int test_pos, Vector &good_position, Entity* player, qboolean use_player_dir );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );		
	};

class TeleportToPosition : public Behavior
	{
	private:
		str						teleport_position_name;
		int						number_of_teleport_positions;
	public:
      CLASS_PROTOTYPE( TeleportToPosition );

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		//qboolean					TestPosition( Actor &self, int test_pos, const Vector &good_position );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
		virtual void         Archive( Archiver &arc );
	};

inline void TeleportToPosition::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

	arc.ArchiveString( &teleport_position_name );
	arc.ArchiveInteger( &number_of_teleport_positions );
   }

class GotoWayPoint : public Behavior
	{
	private:
		str						anim;
		str                  path_name;
		str                  start_point;
		FollowPathToPoint		chase;
		Wander					wander;
		str                  current_waypoint_name;
		WayPointNodePtr        current_waypoint;
		float						next_think_time;


	public:
      CLASS_PROTOTYPE( GotoWayPoint );

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
		WayPointNode*        GetWayPoint( const str& waypoint_name );		

	   virtual void         Archive( Archiver &arc );
	};

inline void GotoWayPoint::Archive( Archiver &arc )
{
	Behavior::Archive( arc );

	arc.ArchiveString( &anim );
	arc.ArchiveString( &path_name );
	arc.ArchiveString( &start_point );
	arc.ArchiveObject( &chase );
	arc.ArchiveObject( &wander );	
	arc.ArchiveString( &current_waypoint_name );
	arc.ArchiveSafePointer( &current_waypoint );
	arc.ArchiveFloat( &next_think_time );
}

//=============================================

#endif /* __BEHAVIOR_SPECIAL_H__ */
