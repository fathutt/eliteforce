// GAME-11: Decomposed from behavior.h
#ifndef __BEHAVIOR_WATCH_H__
#define __BEHAVIOR_WATCH_H__

#include "behavior.h"

class Watch : public Behavior
	{
	private:
		EntityPtr				ent_to_watch;
		float						turn_speed;
		float						old_turn_speed;

	public:
      CLASS_PROTOTYPE( Watch );

									Watch();
		void						SetArgs(	Event *ev );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
		virtual void         Archive( Archiver &arc );
	};

inline void Watch::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveSafePointer( &ent_to_watch );
   arc.ArchiveFloat( &turn_speed );
	arc.ArchiveFloat( &old_turn_speed );
   }

class Turn : public Behavior
	{
	private:
		float						turn_speed;

	public:
      CLASS_PROTOTYPE( Turn );

									Turn();
		void						SetArgs(	Event *ev );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
		virtual void         Archive( Archiver &arc );
	};

inline void Turn::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveFloat( &turn_speed );
   }

class Aim : public Behavior
	{
	private:
		EntityPtr				target;

	public:
      CLASS_PROTOTYPE( Aim );

		void						SetTarget( Entity *ent );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void Aim::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveSafePointer( &target );
   }

class TurnTo : public Behavior
	{
	private:
		EntityPtr				ent;
		Vector					dir;
		float						yaw;
		int						mode;
		qboolean					anim_done;
		bool					useTurnAnim;
		int						extraFrames;
		bool					_useAnims;

	public:
      CLASS_PROTOTYPE( TurnTo );

									TurnTo();
		void						SetDirection( float yaw );
		void						SetTarget( Entity *ent );
		void						AnimDone( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
		void						SetUseTurnAnim( bool useAnim );
		void						useAnims( bool useAnims );
	   virtual void         Archive( Archiver &arc );
	};

inline void TurnTo::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

   arc.ArchiveSafePointer( &ent );
   arc.ArchiveVector( &dir );
   arc.ArchiveFloat( &yaw );
   arc.ArchiveInteger( &mode );
	arc.ArchiveBoolean( &anim_done );
	arc.ArchiveBool( &useTurnAnim );
	arc.ArchiveInteger ( &extraFrames );
	arc.ArchiveBool( &_useAnims );
   }

class HeadWatch : public Behavior
	{
	private:
		EntityPtr				ent_to_watch;
		Vector					current_head_angles;
		float						max_speed;
		qboolean					forever;		
		qboolean             usingEyes;


	public:
      CLASS_PROTOTYPE( HeadWatch );

									HeadWatch();
		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
		void                 useEyes( qboolean moveEyes );
	};

inline void HeadWatch::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

	arc.ArchiveSafePointer( &ent_to_watch );
	arc.ArchiveVector( &current_head_angles );
	arc.ArchiveFloat( &max_speed );
   arc.ArchiveBoolean( &forever );
	arc.ArchiveBoolean( &usingEyes );
   }

class EyeWatch : public Behavior
   {
	private:
		EntityPtr				ent_to_watch;
		Vector					current_left_eye_angles;
		Vector               current_right_eye_angles;
		float						max_speed;
		qboolean					forever;
		float                threshold;

	public:
      CLASS_PROTOTYPE( EyeWatch );

									EyeWatch();
		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void EyeWatch::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

	arc.ArchiveSafePointer( &ent_to_watch );
	arc.ArchiveVector( &current_left_eye_angles );
	arc.ArchiveVector( &current_right_eye_angles );
	arc.ArchiveFloat( &max_speed );
   arc.ArchiveBoolean( &forever );
	arc.ArchiveFloat( &threshold );
   }

class HeadAndEyeWatch : public Behavior
   {
	private:
		HeadWatch      headWatch;
		EyeWatch       eyeWatch;

	public:
      CLASS_PROTOTYPE( HeadAndEyeWatch );

									HeadAndEyeWatch();
		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );
	};

inline void HeadAndEyeWatch::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );
	
	arc.ArchiveObject(&headWatch);
	arc.ArchiveObject(&eyeWatch);
   }

class TorsoTurn : public Behavior
	{
	private:
		int						turn_towards_enemy;
		float						speed;
		int						forever;
		qboolean             use_pitch;
		float						current_yaw;
		float						current_pitch;
		str						tag_name;
		float						tolerance;
		float                offset;

	public:
      CLASS_PROTOTYPE( TorsoTurn );

		void						SetArgs( Event *ev );
      void                 ShowInfo( Actor &self );
		void						Begin( Actor &self );
		BehaviorReturnCode_t					Evaluate( Actor &self );
		void						End( Actor &self );
	   virtual void         Archive( Archiver &arc );

		void SetRequiredParameters( int TurnTowardsEnemy, int Speed, int Forever );		
	};

inline void TorsoTurn::Archive
	(
	Archiver &arc
	)
   {
   Behavior::Archive( arc );

	arc.ArchiveInteger( &turn_towards_enemy );
	arc.ArchiveFloat( &speed );
	arc.ArchiveInteger( &forever );
	arc.ArchiveBoolean( &use_pitch);
	arc.ArchiveFloat( &current_yaw );
	arc.ArchiveFloat( &current_pitch );
	arc.ArchiveString( &tag_name );
	arc.ArchiveFloat( &tolerance );
	arc.ArchiveFloat( &offset );
   }


#endif /* __BEHAVIOR_WATCH_H__ */
