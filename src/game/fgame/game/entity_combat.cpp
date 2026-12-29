/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from entity.cpp (Entity damage, health, projectiles, flags and masks)

#include "_pch_cpp.h"
#include "entity.h"
#include "worldspawn.h"
#include "scriptmaster.h"
#include "sentient.h"
#include "specialfx.h"
#include "misc.h"
#include "object.h"
#include "player.h"
#include "weaputils.h"
#include "soundman.h"
#include "earthquake.h"
#include <qcommon/qfiles.h>
#include <qcommon/gameplaymanager.h>

void Entity::Damage
   (
   Entity *inflictor,
   Entity *attacker,
   float damage,
   const Vector &position,
   const Vector &direction,
   const Vector &normal,
   int knockback,
   int dflags,
   int meansofdeath,
	int surface_number,
	int bone_number,
	Entity *weapon
   )

   {
	Event	*ev;

   // if our damage types do not match, return
   if ( !MOD_matches( meansofdeath, damage_type ) )
      {
      return;
      }

	if ( !attacker )
		{
		attacker = world;
		}
	if ( !inflictor )
		{
		inflictor = world;
		}

	// ENG-02: report exact world impact ray for client-side skinned DFO scorch marks.
	if ( gi.RecordHitMark && damage > 0.0f && entnum >= 0 && takedamage != DAMAGE_NO )
		{
		vec3_t hitPos = { position.x, position.y, position.z };
		vec3_t hitDir = { direction.x, direction.y, direction.z };
		if ( hitDir[0] == 0.0f && hitDir[1] == 0.0f && hitDir[2] == 0.0f )
			{
			hitDir[0] = -normal.x;
			hitDir[1] = -normal.y;
			hitDir[2] = -normal.z;
			}
		gi.RecordHitMark( entnum, hitPos, hitDir, damage, meansofdeath );
		}

	ev = new Event( EV_Damage );
	ev->AddFloat( damage );
	ev->AddEntity ( inflictor );
	ev->AddEntity ( attacker );
   ev->AddVector ( position );
   ev->AddVector ( direction );
   ev->AddVector ( normal );
   ev->AddInteger( knockback );
   ev->AddInteger( dflags );
   ev->AddInteger( meansofdeath );
	ev->AddInteger( surface_number );
	ev->AddInteger( bone_number );
	ev->AddEntity( weapon );
   ProcessEvent  ( ev );
   }

void Entity::DamageEvent
	(
	Event *ev
	)

	{
	Entity	*inflictor;
	Entity	*attacker;
	float		damage;
	Vector	dir;
	Vector	momentum;
	Event		*event;
	float		m;

	if ( ( takedamage == DAMAGE_NO ) || ( movetype == MOVETYPE_NOCLIP ) )
		{
		return;
		}

	damage		= ev->GetFloat( 1 );
	inflictor	= ev->GetEntity( 2 );
	attacker		= ev->GetEntity( 3 );

	if ( !inflictor || !attacker )
		return;

	// figure momentum add
	if ( ( inflictor != world ) &&
		( movetype != MOVETYPE_NONE ) &&
		( movetype != MOVETYPE_STATIONARY ) &&
		( movetype != MOVETYPE_BOUNCE ) &&
		( movetype != MOVETYPE_PUSH ) &&
		( movetype != MOVETYPE_STOP ) )
		{
      dir = origin - ( inflictor->origin + ( inflictor->mins + inflictor->maxs ) * 0.5f );
		dir.normalize();

		if ( mass < 50 )
			{
			m = 50;
			}
		else
			{
			m = mass;
			}

		momentum = dir * damage * ( 1700.0f / (float)m );
		velocity += momentum;
		}

	// check for godmode or invincibility
	if ( flags & FL_GODMODE )
		{
		return;
		}

	// team play damage avoidance
	//if ( ( global->teamplay == 1 ) && ( edict->team > 0 ) && ( edict->team == attacker->edict->team ) )
	//	{
	//	return;
	//	}

	if ( isSubclassOf( Player ) )
		{
		damage *= 0.15f;
		}

   if ( deadflag )
      {
      // Check for gib.
      if ( inflictor->isSubclassOf( Projectile ) )
         {
         Event *gibEv;

         health -= damage;

         gibEv = new Event( EV_Gib );
         gibEv->AddEntity( this );
         gibEv->AddFloat( health );
         ProcessEvent( gibEv );
         }
      return;
      }

	// do the damage
	health -= damage;
	if ( health <= 0.0f )
		{
      if ( attacker )
         {
		   event = new Event( EV_GotKill );
		   event->AddEntity( this );
		   event->AddFloat( damage );
		   event->AddEntity( inflictor );
         event->AddInteger( ev->GetInteger( 9 ) );
         event->AddInteger( 0 );
		   attacker->ProcessEvent( event );
         }

		event = new Event( EV_Killed );
		event->AddEntity( attacker );
		event->AddFloat( damage );
		event->AddEntity( inflictor );
		ProcessEvent( event );
		return;
		}

	event = new Event( EV_Pain );
	event->AddFloat( damage );
	event->AddEntity( attacker );
	ProcessEvent( event );
	}

void Entity::Stun
   (
   float time
   )

   {
   Event *ev = new Event( EV_Stun );
   ev->AddFloat( time );
   ProcessEvent( ev );
   }

/*
============
CanDamage

Returns true if the inflictor can directly damage the target.  Used for
explosions and melee attacks.
============
*/
qboolean Entity::CanDamage
	(
	const Entity *target,
	const Entity *skip_ent
	)

	{
	trace_t	trace;
	Vector	pos;
	const Entity *skip_entity;
	//int maskToUse = MASK_SHOT;
	int maskToUse = CONTENTS_SOLID;

	if ( skip_ent )
		skip_entity = skip_ent;
	else
		skip_entity = this;

   trace = G_Trace( origin, vec_origin, vec_origin, target->centroid, skip_entity, maskToUse, false, "Entity::CanDamage 1" );
	if ( ( trace.fraction == 1.0f ) || ( trace.ent == target->edict ) )
		{
		return true;
		}
	pos = target->centroid + Vector( 15.0f, 15.0f, 0.0f );
   trace = G_Trace( origin, vec_origin, vec_origin, pos, skip_entity, maskToUse, false, "Entity::CanDamage 3" );
	if ( ( trace.fraction == 1.0f ) || ( trace.ent == target->edict ) )
		{
		return true;
		}
	pos = target->centroid + Vector( -15.0f, 15.0f, 0.0f );
   trace = G_Trace( origin, vec_zero, vec_zero, pos, skip_entity, maskToUse, false, "Entity::CanDamage 4" );
	if ( ( trace.fraction == 1.0f ) || ( trace.ent == target->edict ) )
		{
		return true;
		}
	pos = target->centroid + Vector( 15.0f, -15.0f, 0.0f );
   trace = G_Trace( origin, vec_zero, vec_zero, pos, skip_entity, maskToUse, false, "Entity::CanDamage 5" );
	if ( ( trace.fraction == 1.0f ) || ( trace.ent == target->edict ) )
		{
		return true;
		}
  	pos = target->centroid + Vector( -15.0f, -15.0f, 0.0f );
   trace = G_Trace( origin, vec_zero, vec_zero, pos, skip_entity, maskToUse, false, "Entity::CanDamage 6" );
	if ( ( trace.fraction == 1.0f ) || ( trace.ent == target->edict ) )
		{
		return true;
		}

	return false;
	}

void Entity::SetHealth
	(
	Event *ev
	)

	{
	health = ev->GetFloat( 1 );
   if( max_health < health )
		{
		max_health = health;
		}
	
	}


//--------------------------------------------------------------
//
// Name:			setGameplayHealth
// Class:			Entity
//
// Description:		This function acts as a filter to the real function.
//					It gets data from the database, and then passes it
//					along to the original event.  This is here as an attempt
//					to sway people into using the database standard instead of
//					hardcoded numbers.
//
// Parameters:		Event *ev
//						str -- The value keyword from the database (low, medium, high, etc).
//
// Returns:			None
//
//--------------------------------------------------------------
void Entity::setGameplayHealth( Event *ev )
{
	if ( ev->NumArgs() < 1 )
		return;

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();	
	if ( !gpm->hasFormula("Health") )
		return;

	str healthstr = ev->GetString( 1 );
	float healthmod = 1.0f;
	if ( gpm->getDefine(healthstr) != "" )
		healthmod = Q_atof(gpm->getDefine(healthstr));
	GameplayFormulaData fd(this);
	float finalhealth = gpm->calculate("Health", fd, healthmod);
	Event *newev = new Event(EV_SetHealth);
	newev->AddFloat(finalhealth);
	ProcessEvent(newev);
}

//----------------------------------------------------------------
// Name:			addHealth
// Class:			Entity
//
// Description:		Adds health to the entity up to the max health of the entity or the
//					max health specified (if its not 0) 
//
// Parameters:		float healthToAdd				- health we are going to add to the entity
//					float maxHealth					- if not 0, the max health the entity can have
//
// Returns:			none
//----------------------------------------------------------------

void Entity::addHealth( float healthToAdd, float maxHealth )
{
	float tempMaxHealth;
	float newHealth;

	// Get the max health

	if ( maxHealth )
		tempMaxHealth = maxHealth;
	else
		tempMaxHealth = max_health;

	// Calculate the new health

	newHealth = health + healthToAdd;

	// Set the new health
	
	if ( newHealth > tempMaxHealth )
		setHealth( tempMaxHealth );
	else
		setHealth( newHealth );
}

void Entity::GetHealth
	(
	Event *ev
	)

	{
	ev->ReturnFloat( health );
	}

void Entity::SetMaxHealth 
	(
	Event *ev
	)
	{
	max_health = ev->GetFloat( 1 );
	}

void Entity::Flags( Event *ev )
   {
   const char *flag;
   int mask;
   int action;
   int i;

   for ( i = 1; i <= ev->NumArgs(); i++ )
      {
      action = FLAG_IGNORE;
      flag = ev->GetString( i );
      switch( flag[0] )
         {
         case '+':
            action = FLAG_ADD;
            flag++;
            break;
         case '-':
            action = FLAG_CLEAR;
            flag++;
            break;
         default:
            ev->Error( "Entity::Flags", "First character is not '+' or '-', assuming '+'\n" );
            action = FLAG_ADD;
            break;
         }

      //
      // WARNING: please change the Event decleration,
      // to match this function, if flags are added or
      // deleted the event must be updated.
      //
      if ( !stricmp( flag, "blood" ) )
         mask = FL_BLOOD;
      else if ( !stricmp( flag, "explode" ) )
         mask = FL_DIE_EXPLODE;
      else if ( !stricmp( flag, "die_gibs" ) )
         mask = FL_DIE_GIBS;
      else if ( !stricmp( flag, "autoaim" ) )
         mask = FL_AUTOAIM;
      else if ( !stricmp( flag, "god" ) )
         mask = FL_GODMODE;
		else if ( !stricmp( flag, "notarget" ) )
			mask = FL_NOTARGET;
      else
         {
         mask = 0;
         action = FLAG_IGNORE;
         ev->Error( "Unknown flag '%s'", flag );
         }
      switch (action)
         {
         case FLAG_ADD:
            flags |= mask;
            break;
         case FLAG_CLEAR:
            flags &= ~mask;
            break;
         case FLAG_IGNORE:
            break;
         }
      }
   if ( !com_blood->integer )
      {
      if ( flags & (FL_BLOOD|FL_DIE_GIBS) )
         {
         flags &= ~FL_BLOOD;
         flags &= ~FL_DIE_GIBS;
         }
      }
   }


void Entity::Effects( Event *ev )
   {
   const char *flag;
   int mask=0;
   int action;
   int i;

   for ( i = 1; i <= ev->NumArgs(); i++ )
      {
      action = 0;
      flag = ev->GetString( i );
      switch( flag[0] )
         {
         case '+':
            action = FLAG_ADD;
            flag++;
            break;
         case '-':
            action = FLAG_CLEAR;
            flag++;
            break;
         default:
            ev->Error( "Entity::Effects", "First character is not '+' or '-', assuming '+'\n" );
            action = FLAG_ADD;
            break;
         }

      //
      // WARNING: please change the Event decleration,
      // to match this function, if flags are added or
      // deleted the event must be updated.
      //
      if ( !stricmp( flag, "everyframe" ) )
         mask = EF_EVERYFRAME;
      else
         {
         action = FLAG_IGNORE;
         ev->Error( "Unknown token %s.", flag );
         }

      switch (action)
         {
         case FLAG_ADD:
            edict->s.eFlags |= mask;
            break;
         case FLAG_CLEAR:
            edict->s.eFlags &= ~mask;
            break;
         case FLAG_IGNORE:
            break;
         }
      }
   }

void Entity::RenderEffects( Event *ev )
   {
   const char *flag;
   int mask=0;
   int action;
   int i;

   for ( i = 1; i <= ev->NumArgs(); i++ )
      {
      action = 0;
      flag = ev->GetString( i );
      switch( flag[0] )
         {
         case '+':
            action = FLAG_ADD;
            flag++;
            break;
         case '-':
            action = FLAG_CLEAR;
            flag++;
            break;
         default:
            ev->Error( "Entity::RenderEffects", "First character is not '+' or '-', assuming '+'\n" );
            action = FLAG_ADD;
            break;
         }

      //
      // WARNING: please change the Event decleration,
      // to match this function, if flags are added or
      // deleted the event must be updated.
      //
      if ( !stricmp( flag, "dontdraw" ) )
         mask = RF_DONTDRAW;
      else if ( !stricmp( flag, "betterlighting" ) )
         mask = RF_EXTRALIGHT;
      else if ( !stricmp ( flag, "lensflare" ) )
         mask = RF_LENSFLARE;
      else if ( !stricmp ( flag, "viewlensflare" ) )
         mask = RF_VIEWLENSFLARE;
      else if ( !stricmp ( flag, "lightoffset" ) )
         mask = RF_LIGHTOFFSET;
      else if ( !stricmp( flag, "skyorigin" ) )
         mask = RF_SKYORIGIN;
      else if ( !stricmp( flag, "fullbright" ) )
         mask = RF_FULLBRIGHT;
      else if ( !stricmp( flag, "minlight" ) )
         mask = RF_MINLIGHT;
      else if ( !stricmp( flag, "additivedynamiclight" ) )
         mask = RF_ADDITIVE_DLIGHT;
      else if ( !stricmp( flag, "lightstyledynamiclight" ) )
         mask = RF_LIGHTSTYLE_DLIGHT;
      else if ( !stricmp( flag, "shadow" ) )
         mask = RF_SHADOW;
	  else if ( !stricmp( flag, "shadowFromBip01" ) )
         mask = RF_SHADOW_FROM_BIP01;
      else if ( !stricmp( flag, "preciseshadow" ) )
         mask = RF_SHADOW_PRECISE;
	  else if ( !stricmp( flag, "dontInheritAlpha" ) )
         mask = RF_CHILDREN_DONT_INHERIT_ALPHA;
      else if ( !stricmp( flag, "invisible" ) )
         mask = RF_INVISIBLE;
	  else if ( !stricmp( flag, "depthhack" ) )
         mask = RF_DEPTHHACK;
      else
         {
         action = FLAG_IGNORE;
         ev->Error( "Unknown token %s.", flag );
         }

      switch (action)
         {
         case FLAG_ADD:
            edict->s.renderfx |= mask;
            break;
         case FLAG_CLEAR:
            edict->s.renderfx &= ~mask;
            break;
         case FLAG_IGNORE:
            break;
         }
      }
   }

void Entity::SVFlags
   (
   Event *ev
   )

   {
   const char *flag;
   int mask=0;
   int action;
   int i;

   for ( i = 1; i <= ev->NumArgs(); i++ )
      {
      action = 0;
      flag = ev->GetString( i );
      switch( flag[0] )
         {
         case '+':
            action = FLAG_ADD;
            flag++;
            break;
         case '-':
            action = FLAG_CLEAR;
            flag++;
            break;
         default:
            ev->Error( "Entity::SVFlags", "First character is not '+' or '-', assuming '+'\n" );
            action = FLAG_ADD;
            break;
         }

      //
      // WARNING: please change the Event decleration,
      // to match this function, if flags are added or
      // deleted the event must be updated.
      //
      if ( !stricmp( flag, "broadcast" ) )
         mask = SVF_BROADCAST;
      else if ( !stricmp( flag, "sendonce" ) )
         mask = SVF_SENDONCE;
      else
         {
         action = FLAG_IGNORE;
         ev->Error( "Unknown token %s.", flag );
         }

      switch (action)
         {
         case FLAG_ADD:
            edict->svflags |= mask;
            break;
         case FLAG_CLEAR:
            edict->svflags &= ~mask;
            break;
         case FLAG_IGNORE:
            break;
         }
      }

   if ( edict->svflags & SVF_SENDONCE )
      {
      // Turn this entity into an event if the SENDONCE flag is sent
      edict->s.eType = ET_EVENTS;
		edict->svflags &= ~SVF_SENT;
      }
   }

void Entity::Kill
	(
	Event *
	)

	{
	health = 0.0f;
   Damage( this, this, 10.0f, origin, vec_zero, vec_zero, 0, 0, MOD_SUICIDE );
	}

void Entity::TakeDamageEvent
	(
	Event *
	)
	{
   takedamage = DAMAGE_YES;
   }

void Entity::NoDamageEvent
	(
	Event *
	)
	{
   takedamage = DAMAGE_NO;
   }

void Entity::HurtEvent
   (
   Event *ev
   )
   {
   Vector normal;
   float dmg;
	int means_of_death;
	Vector direction;

   if ( ev->NumArgs() < 1 )
      {
      dmg = 50.0f;
      }
   else
      {
      dmg = ev->GetFloat( 1 );
      }

	if ( ev->NumArgs() > 1 )
		means_of_death = MOD_NameToNum( ev->GetString( 2 ) );
	else
		means_of_death = MOD_CRUSH;

	if ( ev->NumArgs() > 2 )
		{
		direction = ev->GetVector( 3 );
		direction.normalize();
		}
	else
		{
		direction = vec_zero;
		}

   normal = Vector( orientation[ 0 ] );
   Damage( world, world, dmg, centroid, direction, normal, (int)dmg, 0, means_of_death );
   }

//----------------------------------------------------------------
// Name:			DoRadiusDamage
// Class:			Entity
//
// Description:		Does radius damage from entity origin,
//					optionally re-posting itself to some future time
//
// Parameters:		Event *ev
// Event params:	(1) float damage
//					(2) const char * means of death string
//					(3) float radius
//					(4) float knockback
//					(5) (optional) bool constant damage over distance
//					(6) (optional) float forward re-posting time
//
// Returns:			NULL
//----------------------------------------------------------------

void Entity::DoRadiusDamage( Event *ev )
{
	Entity *owner = this;
	float damage = ev->GetFloat(1);
	const char *modstring = ev->GetString(2);
	float radius = ev->GetFloat(3);
	float knockback = ev->GetFloat(4);
	bool constant_damage = false;
	float damageDone;

	if (ev->NumArgs() >= 5) // constant damage info is supplied
		constant_damage = ev->GetBoolean(5);

	if ( this->isSubclassOf( Projectile ) )
	{
		Projectile *projectile = (Projectile *)this;

		owner = projectile->getOwner();
	}

	if ( owner && owner->isSubclassOf( Player ) )
	{
		Player *player = (Player *)owner;
		
		damage = player->getDamageDone( damage, MOD_NameToNum( modstring ), false );
	}

	damageDone = RadiusDamage(	this,
					owner,
					damage,
					this,
					MOD_NameToNum(modstring),
					radius,
					knockback,
					constant_damage
					);

	if ( damageDone && this->isSubclassOf( Projectile ) )
	{
		Projectile *projectile = (Projectile *)this;

		projectile->didDamage();
	}

	if (ev->NumArgs() == 6)
	{
		// if repost time is set, re-post this event
		float postTime = ev->GetFloat(6);
		if (postTime >= FRAMETIME) 
		{
			Event *ev2 = new Event(ev);
			PostEvent(ev2,postTime);
		}	
	}
}

void Entity::SelfDetonate
   (
	Event *
	)
	{
	if ( explosionModel.length() == 0 )
		explosionModel = "fx/fx-sml-exp.tik";

	ExplosionAttack( origin , this , explosionModel );	
	}

void Entity::IncreaseShotCount 
   (
	Event *
	)
	{
	int parent_ent_num = edict->s.parent;
	Entity *parent = ( Entity * )G_GetEntity( parent_ent_num );

	if ( !parent->isSubclassOf(Actor) )
		return;
   
	Actor* act;
	act = (Actor*)parent;

	act->shotsFired++;	
	}

void Entity::DeathSinkStart
	(
	Event *
	)
	{
	float time;

	// Stop the sink when we can't be seen anymore

	if ( ( maxs[2] >= 0.0f ) && ( maxs[2] < 200.0f ) )
		time = maxs[2] / 20.0f;
	else
		time = 1.0f;

	PostEvent( EV_Remove, time );

	// Start the sinking

	ProcessEvent( EV_DeathSink );
	}

void Entity::DeathSink
	(
	Event *
	)
	{
	// Sink just a little

	origin[2] -= 20.0f * FRAMETIME;
	setOrigin( origin );

	// Make sure the sink happens again next frame

	PostEvent( EV_DeathSink, FRAMETIME );
	}


void Entity::SetEntityExplosionModel
   (
	Event *ev
	)
	{
	explosionModel = ev->GetString( 1 );
	}

//----------------------------------------------------------------
// Name:			ProjectileAtk
// Class:			Entity
//
// Description:		launches a projectile either from the player 
//					or from a tag
//
// Parameters:		event ev contains projectile name and an
//					optional tag name
//
// Returns:			None
//----------------------------------------------------------------
void Entity::ProjectileAtk( Event *ev )
{
	str projectileName = ev->GetString( 1 );
	
	Vector position;
	Vector direction;
	
	if ( ev->NumArgs() > 1 )
	{
		// Projectile name, tagName
		str tagName( ev->GetString( 2 ) );
		GetTag( tagName.c_str(), &position, &direction );
	}
	else
	{
		// Projectile name, Player is the target
		position = origin;
		gentity_t *ed;
		Entity* enemy = NULL;
		for( int i = 0 ; i < game.maxclients; i++ )
		{
			ed = &g_entities[ i ];
			
			if ( !ed->inuse || !ed->entity )
				continue;
			
			enemy = ed->entity;
		}
		if ( enemy )
		{
			direction = enemy->origin - origin;
			direction.normalize();
		}
		else
		{
			angles.AngleVectors( &direction, NULL, NULL );
		}
	}
	
	ProjectileAttack( position, direction, this, projectileName.c_str(), 1.0f, 0.0f );
}

//----------------------------------------------------------------
// Name:			ProjectileAttackPoint
// Class:			Entity
//
// Description:		launches a projectile towards the given point
//
// Parameters:		event ev contains projectile name and entity name
//
// Returns:			None
//----------------------------------------------------------------
void Entity::ProjectileAttackPoint( Event *ev )
{
	const str projectileName( ev->GetString( 1 ) );
	const Vector targetPosition( ev->GetVector( 2 ) );
	
	Vector direction( targetPosition - origin );
	direction.normalize();
	Projectile *projectile = ProjectileAttack( origin, direction, this, projectileName.c_str(), 1.0f, 0.0f );
	if ( ev->NumArgs() > 2 )
	{
		Angle launchAngle( ev->GetFloat( 3 ) );
		Trajectory trajectory( origin, targetPosition, launchAngle, projectile->gravity * sv_currentGravity->value );

		projectile->velocity = trajectory.GetInitialVelocity();
		Vector launchDirection( projectile->velocity );
		launchDirection.normalize();
		projectile->angles = launchDirection.toAngles();
		
		projectile->CancelEventsOfType( EV_Projectile_Explode );
		Event *event = new Event( EV_Projectile_Explode );
		if ( ev->NumArgs() > 3 )
		{
			projectile->PostEvent( event, ev->GetFloat( 4 ) );
		}
		else
		{
			projectile->PostEvent( event, trajectory.GetTravelTime() );
		}
	}
}

//----------------------------------------------------------------
// Name:			ProjectileAttackEntity
// Class:			Entity
//
// Description:		launches a projectile either from the named entity
//
// Parameters:		event ev contains projectile name and entity name
//
// Returns:			None
//----------------------------------------------------------------
void Entity::ProjectileAttackEntity( Event *ev )
{
	const str projectileName( ev->GetString( 1 ) );
	
	Entity *target = ev->GetEntity( 2 );
	if ( target )
	{
		Vector direction( target->origin - origin );
		direction.normalize();
		Projectile *projectile = ProjectileAttack( origin, direction, this, projectileName.c_str(), 1.0f, 0.0f );

		if ( !projectile )
			return;

		if ( ev->NumArgs() > 2 )
		{
			Angle launchAngle( ev->GetFloat( 3 ) );
			Trajectory trajectory( origin, target->centroid, launchAngle, projectile->gravity * -sv_currentGravity->value );

			projectile->velocity = trajectory.GetInitialVelocity();
			Vector launchDirection( projectile->velocity );
			launchDirection.normalize();
			projectile->angles = launchDirection.toAngles();
			
			projectile->CancelEventsOfType( EV_Projectile_Explode );
			Event *event = new Event( EV_Projectile_Explode );
			if ( ev->NumArgs() > 3 )
			{
				projectile->PostEvent( event, ev->GetFloat( 4 ) );
			}
			else
			{
				projectile->PostEvent( event, trajectory.GetTravelTime() );
			}
		}
	}
}

//----------------------------------------------------------------
// Name:			ProjectileAttackFromTag
// Class:			Entity
//
// Description:		launches a projectile either from the named tag
//
// Parameters:		event ev contains projectile name and tag name
//
// Returns:			None
//----------------------------------------------------------------
void Entity::ProjectileAttackFromTag( Event *ev )
{
	str projectileName( ev->GetString( 1 ) );
	str tagName( ev->GetString( 2 ) );
	
	Vector position;
	Vector direction;
	GetTag( tagName.c_str(), &position, &direction );
	
	float speed = 0.0f;
	if ( ev->NumArgs() > 3 )
	{
		speed = ev->GetFloat( 4 );
	}

	Projectile *projectile = ProjectileAttack( position, direction, this, projectileName.c_str(), 1.0f, speed );
	if ( ev->NumArgs() > 4 )
	{
		projectile->CancelEventsOfType( EV_Projectile_Explode );
		Event *event = new Event( EV_Projectile_Explode );
		projectile->PostEvent( event, ev->GetFloat( 5 ) );
	}
}

//----------------------------------------------------------------
// Name:			ProjectileAttackFromPoint
// Class:			Entity
//
// Description:		launches a projectile either from the desired
//					location facing the desired direction
//
// Parameters:		event ev contains projectile name, the 
//					position and direction for the new projectile
//
// Returns:			None
//----------------------------------------------------------------
void Entity::ProjectileAttackFromPoint( Event *ev )
{
	str projectileName( ev->GetString( 1 ) );

	Vector position( ev->GetVector( 2 ) );
	Vector direction( ev->GetVector( 3 ) );

	float speed = 0.0f;
	if ( ev->NumArgs() > 3 )
	{
		speed = ev->GetFloat( 4 );
	}

	Vector forward;
	direction.AngleVectors( &forward );
	Projectile *projectile = ProjectileAttack( origin + position, forward, this, projectileName.c_str(), 1.0f, speed );
	if ( ev->NumArgs() > 4 )
	{
		projectile->CancelEventsOfType( EV_Projectile_Explode );
		Event *event = new Event( EV_Projectile_Explode );
		projectile->PostEvent( event, ev->GetFloat( 5 ) );
	}
}

void Entity::TraceAtk
   (
	Event *ev
	)
	{
	Vector position;
	Vector forward;
	Vector right;
	Vector up;
	float range;
	float damage;
	float knockback = 0.0;
	str means_of_death_string = "bullet";
	int means_of_death;
	//int offsetPitch = 0;

	damage = ev->GetFloat( 1 );
	range  = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		means_of_death_string = ev->GetString( 3 );

	if ( ev->NumArgs() > 3 )
		knockback = ev->GetFloat( 4 );

	if ( ev->NumArgs() > 4 )
		{
		str tag_name;

		tag_name = ev->GetString( 5 );

		GetTag( tag_name.c_str(), &position, &forward, &right, &up );
		}
	else
		{
		position = origin;
		angles.AngleVectors( &forward, &right, &up );
		}

	means_of_death = MOD_NameToNum( means_of_death_string );
	
	/*
	if ( ev->NumArgs() > 5 )
		offsetPitch = ev->GetInteger( 6 );

	if ( offsetPitch )
		{
		Vector ForAngles;
		ForAngles = forward.toAngles();

		ForAngles[YAW] = AngleNormalize180( ForAngles[YAW] );
		ForAngles[PITCH] = AngleNormalize180( ForAngles[PITCH] );
		ForAngles[ROLL] = AngleNormalize180( ForAngles[ROLL] );
		offsetPitch = AngleNormalize180(offsetPitch);

		ForAngles[PITCH] += offsetPitch;


		ForAngles[YAW] = AngleNormalize360( ForAngles[YAW] );
		ForAngles[PITCH] = AngleNormalize360( ForAngles[PITCH] );
		ForAngles[ROLL] = AngleNormalize360( ForAngles[ROLL] );

		ForAngles.AngleVectors( &forward );
		}
   */

	BulletAttack( position, forward, right, up, range, damage, knockback, 0, means_of_death, vec_zero, 1, this );
	}

#define CONTENTS_OPERATION_ADD			0
#define CONTENTS_OPERATION_SUBTRACT		1
#define CONTENTS_OPERATION_SET			2

void Entity::Contents
	(
	Event* ev
	)
	{
	if(ev == 0)
		return;

	int operation;
	const char* contentType;
	unsigned long contents = 0;
	unsigned long newFlags = 0;

	contents = getContents();

	for(int i = 1; i <= ev->NumArgs(); i++)
		{
		contentType = ev->GetString(i);

		if( ( contentType == 0 ) || ( strlen( contentType ) == 0 ) )
			continue;

		// Get operation type

		if(contentType[0] == '+')
			{
			operation = CONTENTS_OPERATION_ADD;
			contentType++;
			}
		else if(contentType[0] == '-')
			{
			operation = CONTENTS_OPERATION_SUBTRACT;
			contentType++;
			}
		else 
			operation = CONTENTS_OPERATION_SET;

		// Get contents type

		if(stricmp(contentType, "shootable") == 0)
			newFlags = CONTENTS_SHOOTABLE_ONLY;
		else if(stricmp(contentType, "targetable") == 0)
		{
			newFlags = CONTENTS_TARGETABLE;
			setSolidType(SOLID_BBOX);
		}
		else if(stricmp(contentType, "body") == 0)
			newFlags = CONTENTS_BODY;
		else if(stricmp(contentType, "solid") == 0)
			newFlags = CONTENTS_SOLID;
		else if(stricmp(contentType, "usable") == 0)
			newFlags = CONTENTS_USABLE;
		else if(stricmp(contentType, "setclip") == 0)
			newFlags = CONTENTS_SETCLIP;
		else if(stricmp(contentType, "playerclip") == 0)
			newFlags = CONTENTS_PLAYERCLIP;
		else if(stricmp(contentType, "monsterclip") == 0)
			newFlags = CONTENTS_MONSTERCLIP;
		else if(stricmp(contentType, "cameraclip") == 0)
			newFlags = CONTENTS_CAMERACLIP;
		else if(stricmp(contentType, "weaponclip") == 0)
			newFlags = CONTENTS_WEAPONCLIP;
		else if(stricmp(contentType, "corpse") == 0)
			newFlags = CONTENTS_CORPSE;
		else if(stricmp(contentType, "all") == 0)
			newFlags = 0xFFFFFFFF;

		// Change contents appropriatly

		if ( operation == CONTENTS_OPERATION_ADD )
			contents |= newFlags;
		else if ( operation == CONTENTS_OPERATION_SUBTRACT )
			contents &= ~newFlags;
		else if ( operation == CONTENTS_OPERATION_SET )
			contents = newFlags;
		}

		setContents(contents);
		link();
	}

void Entity::setMask( Event* ev )
{
	int i;
	int operation;
	const char* maskType;
	unsigned long currentMask;
	unsigned long newMask = 0;


	// Get the current mask

	currentMask = edict->clipmask;

	// Loop through all of the parms and change the mask appropriately

	for( i = 1 ; i <= ev->NumArgs() ; i++ )
	{
		maskType = ev->GetString( i );

		if( ( !maskType ) || ( strlen( maskType ) == 0 ) )
			continue;

		// Get operation type

		if ( maskType[0] == '+' )
		{
			operation = CONTENTS_OPERATION_ADD;
			maskType++;
		}
		else if ( maskType[0] == '-' )
		{
			operation = CONTENTS_OPERATION_SUBTRACT;
			maskType++;
		}
		else 
		{
			operation = CONTENTS_OPERATION_SET;
		}

		// Get contents type

		// Masks

		if ( stricmp( maskType, "solid" ) == 0 )
			newMask = MASK_SOLID;
		else if ( stricmp( maskType, "usable" ) == 0 )
			newMask = MASK_USABLE;
		else if ( stricmp( maskType, "playersolid" ) == 0 )
			newMask = MASK_PLAYERSOLID;
		else if ( stricmp( maskType, "deadsolid" ) == 0 )
			newMask = MASK_DEADSOLID;
		else if ( stricmp( maskType, "monstersolid" ) == 0 )
			newMask = MASK_MONSTERSOLID;
		else if ( stricmp( maskType, "water" ) == 0 )
			newMask = MASK_WATER;
		else if ( stricmp( maskType, "opaque" ) == 0 )
			newMask = MASK_OPAQUE;
		else if ( stricmp( maskType, "shot" ) == 0 )
			newMask = MASK_SHOT;
		else if ( stricmp( maskType, "projectile" ) == 0 )
			newMask = MASK_PROJECTILE;
		else if ( stricmp( maskType, "melee" ) == 0 )
			newMask = MASK_MELEE;
		else if ( stricmp( maskType, "pathsolid" ) == 0 )
			newMask = MASK_PATHSOLID;
		else if ( stricmp( maskType, "camerasolid" ) == 0 )
			newMask = MASK_CAMERASOLID;
		else if ( stricmp( maskType, "setclip" ) == 0 )
			newMask = MASK_SETCLIP;

		// Contents

		else if ( stricmp( maskType, "contents_solid" ) == 0 )
			newMask = CONTENTS_SOLID;
		else if ( stricmp( maskType, "contents_usable" ) == 0 )
			newMask = CONTENTS_USABLE;
		else if ( stricmp( maskType, "contents_setclip" ) == 0 )
			newMask = CONTENTS_SETCLIP;
		else if ( stricmp( maskType, "contents_targetable" ) == 0 )
			newMask = CONTENTS_TARGETABLE;
		else if ( stricmp( maskType, "contents_playerclip" ) == 0 )
			newMask = CONTENTS_PLAYERCLIP;
		else if ( stricmp( maskType, "contents_monsterclip" ) == 0 )
			newMask = CONTENTS_MONSTERCLIP;
		else if ( stricmp( maskType, "contents_cameraclip" ) == 0 )
			newMask = CONTENTS_CAMERACLIP;
		else if ( stricmp( maskType, "contents_weaponclip" ) == 0 )
			newMask = CONTENTS_WEAPONCLIP;
		else if ( stricmp( maskType, "contents_shootable" ) == 0 )
			newMask = CONTENTS_SHOOTABLE_ONLY;
		else if ( stricmp( maskType, "contents_body" ) == 0 )
			newMask = CONTENTS_BODY;
		else if ( stricmp( maskType, "contents_corpse" ) == 0 )
			newMask = CONTENTS_CORPSE;

		// All

		else if ( stricmp( maskType, "all" ) == 0 )
			newMask = 0xFFFFFFFF;

		// Change mask appropriately

		if ( operation == CONTENTS_OPERATION_ADD )
			currentMask |= newMask;
		else if ( operation == CONTENTS_OPERATION_SUBTRACT )
			currentMask &= ~newMask;
		else if ( operation == CONTENTS_OPERATION_SET )
			currentMask = newMask;
	}

	// Save the new mask

	edict->clipmask = currentMask;
}


//--------------------------------------------------------------
//
// Name:			AddDamageModifier
// Class:			Entity
//
// Description:		Adds a new damage modifier to this entities list
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Entity::AddDamageModifier( Event *ev )
{
	str damagemodtype, value;
	float multiplier, chance = 1.0f, painBaseLine = 50.0f;

	damagemodtype = ev->GetString( 1 );
	value = ev->GetString( 2 );
	multiplier = ev->GetFloat( 3 );
	if ( ev->NumArgs() > 3 )
		chance = ev->GetFloat( 4 );
	if ( ev->NumArgs() > 4 )
		painBaseLine = ev->GetFloat( 5 );

	if ( !damageModSystem )
		damageModSystem = new DamageModificationSystem;

	damageModSystem->addDamageModifier(damagemodtype, value, multiplier, chance, painBaseLine );
}

//--------------------------------------------------------------
//
// Name:			ResolveDamage
// Class:			Entity
//
// Description:		Calls the DamageModificationSystem to resolve damage
//
// Parameters:		Damage &damage -- Reference to damage to modifiy
//
// Returns:			
//
//--------------------------------------------------------------
void Entity::ResolveDamage( ::Damage &damage )
{
	if ( damageModSystem )
		damageModSystem->resolveDamage(damage);
}

void Entity::addHealthOverTime( Event *ev )
{
	Event *event;
	float healthToAdd;
	float healthToAddThisFrame;
	float timeLeft;
	int numFrames;

	healthToAdd = ev->GetFloat( 1 );
	timeLeft = ev->GetFloat( 2 );

	// Figure out how much health to add this frame

	if ( timeLeft < level.frametime )
		numFrames = 1;
	else
		numFrames = (int) (timeLeft / level.frametime);

	healthToAddThisFrame = healthToAdd / numFrames;

	// Actually add the health to the entity

	addHealth( healthToAddThisFrame );

	// Post the event for the next frame

	healthToAdd -= healthToAddThisFrame;
	timeLeft -= level.frametime;

	//CancelEventsOfType( EV_AddHealthOverTime );

	if ( timeLeft > 0.0f )
	{
		event = new Event( EV_AddHealthOverTime );
		event->AddFloat( healthToAdd );
		event->AddFloat( timeLeft );
		PostEvent( event, level.frametime );
	}
}
