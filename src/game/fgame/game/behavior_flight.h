// GAME-11: Decomposed from behavior.h
#ifndef __BEHAVIOR_FLIGHT_H__
#define __BEHAVIOR_FLIGHT_H__

#include "behavior.h"

class FlyToPoint : public Behavior
	{
	private:
      float                avoidtime;
		Vector					target_angle;
		float						turn_speed;
		float						old_turn_speed;
		float						speed;
		float						old_forward_speed;
		Vector					goal;
		qboolean					random_allowed;
		qboolean					force_goal;
		int						stuck;
		Vector					temp_goal;
		qboolean					use_temp_goal;
		qboolean					adjustYawAndRoll;
		qboolean             offsetOrigin;
		
	public:
      CLASS_PROTOTYPE( FlyToPoint );

									FlyToPoint();

		void						SetTurnSpeed( float new_turn_speed );
		void						SetGoalPoint( const Vector &goal_point );
		void						SetRandomAllowed( qboolean allowed );
		void						SetSpeed( float speed_value );
		void						ForceGoal( void );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		float						LerpAngle( float old_angle, float new_angle, float lerp_amount );
		void						End( Actor &self );
		virtual void         Archive( Archiver &arc );
		void						setAdjustYawAndRoll( bool adjust ) { adjustYawAndRoll = adjust; }					
		void						setOffsetOrigin( bool setOffset ) { offsetOrigin = setOffset;		}
	};

inline void FlyToPoint::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveFloat( &avoidtime );
   arc.ArchiveVector( &target_angle );
	arc.ArchiveFloat( &turn_speed );
	arc.ArchiveFloat( &old_turn_speed );
	arc.ArchiveFloat( &speed );
	arc.ArchiveFloat( &old_forward_speed );
   arc.ArchiveVector( &goal );
	arc.ArchiveBoolean( &random_allowed );
	arc.ArchiveBoolean( &force_goal );
	arc.ArchiveInteger( &stuck );
	arc.ArchiveVector( &temp_goal );
	arc.ArchiveBoolean( &use_temp_goal );
	arc.ArchiveBoolean( &adjustYawAndRoll );
	arc.ArchiveBoolean( &offsetOrigin );	
   }

class FlyCircle : public Behavior
	{
	private:
		str						anim;
		FlyToPoint				fly;
		float						original_z;
		qboolean					fly_clockwise;
		qboolean             circle_player;			

	public:
      CLASS_PROTOTYPE( FlyCircle );

									FlyCircle();

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void FlyCircle::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveString( &anim );
	arc.ArchiveObject( &fly );
	arc.ArchiveFloat( &original_z );
	arc.ArchiveBoolean( &fly_clockwise );
	arc.ArchiveBoolean( &circle_player );	
   }

class Land : public Behavior
	{
	private:
		str						anim;

	public:
      CLASS_PROTOTYPE( Land );

									Land();

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void Land::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveString( &anim );
   }

class Hover : public Behavior
	{
	private:
		str						anim;
		FlyToPoint				fly;
		Vector					goal;

	public:
      CLASS_PROTOTYPE( Hover );

									Hover();

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void Hover::Archive( Archiver &arc )
{
	Behavior::Archive( arc );

	arc.ArchiveString( &anim );
	arc.ArchiveObject( &fly );
	arc.ArchiveVector( &goal );
}


// Fixme / don't think this works right now

#endif /* __BEHAVIOR_FLIGHT_H__ */
