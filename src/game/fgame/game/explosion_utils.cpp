/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from weaputils.cpp (Explosion entity and weapon attack utilities)

#include "_pch_cpp.h"
#include "weaputils.h"
#include "specialfx.h"
#include "sentient.h"
#include "actor.h"
#include "decals.h"
#include "weapon.h"
#include "player.h"
#include <qcommon/gameplaymanager.h>

void FlashPlayers
(
	const Vector   &org,
	float    r,
	float    g,
	float    b,
	float    a,
	float    minradius,
	float    radius,
	float	minTime,
	float    time,
	int      type
);

qboolean MeleeAttack
(
	const Vector &pos,
	const Vector &original_end,
	float damage,
	Entity *attacker,
	meansOfDeath_t means_of_death,
	float attack_width,
	float attack_min_height,
	float attack_max_height,
	float knockback,
	qboolean hit_dead,
	Container<EntityPtr>*victimlist,
	Weapon *weapon,
	bool	critical
)
{
	trace_t trace;
	Entity *victim;
	Vector dir;
	float world_dist;
	Vector new_pos;
	Entity *skip_ent;
	qboolean hit_something = false;
	Vector mins;
	Vector maxs;
	Container<Entity *> potential_victimlist;
	int i;
	int num_traces;
	Vector end;
	
	end = original_end;
	
	/* if ( attack_width == 0 )
	attack_width = 15;
	if ( attack_min_height == 0 )
	attack_min_height = -15;
	if ( attack_max_height == 0 )
	attack_max_height = 15; */

	if ( attacker && attacker->isSubclassOf( Player ) && ( means_of_death != MOD_FIRE ) && ( means_of_death != MOD_ON_FIRE ) )
	{
		Player *player = (Player *)attacker;
		player->shotFired();
	}
	
	// See how far the world is away
	
	dir = end - pos;
	world_dist = dir.length();
	
	new_pos = pos;
	
	skip_ent = attacker;
	
	num_traces = 0;
	
	while( new_pos != end )
	{
		trace = G_Trace( pos, vec_zero, vec_zero, end, skip_ent, MASK_SOLID, false, "MeleeAttack - World test" );
		
		num_traces++;
		
		if ( trace.fraction < 1.0f )
		{
			if ( attacker->isSubclassOf( Actor ) )
			{
				Actor *act = (Actor*)attacker;
				
				if ( trace.entityNum == ENTITYNUM_WORLD )
					act->SetActorFlag ( "meleehitworld" , true );
				else
					act->SetActorFlag ( "meleehitworld" , false );
			}			
			
			if ( ( trace.entityNum == ENTITYNUM_WORLD ) || ( trace.ent && trace.ent->entity && !trace.ent->entity->takedamage ) )
			{
				dir = trace.endpos - pos;
				world_dist = dir.length();
				break;
			}
			else
			{
				// Make sure we don't go backwards any in our trace
				if ( ( Vector( new_pos - pos ).length() + 0.001f ) >= Vector( trace.endpos - pos ).length() )
					break;
				
				if ( num_traces > 10 )
				{
					// We have done too many traces, stop here
					dir = trace.endpos - pos;
					world_dist = dir.length();
					break;
				}
				
				new_pos = trace.endpos;
				
				if ( trace.ent )
					skip_ent = trace.ent->entity;
			}
		}
		else
		{
			break;
		}
	}
	
	// Find things hit
	
	dir = end - pos;
	dir.normalize();
	end = pos + ( dir * world_dist );
	
	victim = NULL;
	
	mins = Vector( -attack_width, -attack_width, attack_min_height );
	maxs = Vector( attack_width, attack_width, attack_max_height );
	
	if ( g_showbullettrace->integer )
		{
		G_DebugBBox(pos, mins, maxs, 1.0f, 0.0f, 0.0f, 1.0f );
		}

	G_TraceEntities( pos, mins, maxs, end, &potential_victimlist, MASK_MELEE );
	
	for( i = 1 ; i <= potential_victimlist.NumObjects() ; i++ )
	{
		victim = potential_victimlist.ObjectAt( i );
		
		if ( victimlist && victimlist->ObjectInList(victim) )
			continue;
		
		if ( victim && victim->takedamage && ( victim != attacker ) )
		{
			dir = end - pos;
			dir.normalize();
			
			if ( dir == vec_zero )
			{
				dir = victim->centroid - pos;
				dir.normalize();
			}
			
			if ( victim->isSubclassOf( Sentient ) && ( victim->health > 0.0f ) )
				hit_something = true;
			
			
			if ( ( victim->health > 0 ) || hit_dead )
			{
				if ( victimlist && victim->isSubclassOf( Sentient ) && ( victim->health > 0 ) )
					victimlist->AddObject( victim );
				
				// Override damage if we're using the GameplayManager system
				//	 Comes from From --
				//		Actor::MeleeAttack
				//		Player::AdvancedMeleeAttack
				//		
				GameplayManager *gpm = GameplayManager::getTheGameplayManager();
				if ( weapon && gpm->hasObject(weapon->getArchetype()) )
				{
					str attacktype = "";
					if ( attacker->isSubclassOf( Player ) )
					{
						Player *player = (Player*)attacker;
						attacktype = player->getAttackType();
					}
					GameplayFormulaData fd(attacker, 0, weapon, attacktype);
					switch ( weapon->GetCurMode() )
					{
					case FIRE_MODE1: 
						if ( gpm->hasFormula("DamageMode1") )
							damage = gpm->calculate("DamageMode1", fd);
						break;
					case FIRE_MODE2:
						if ( gpm->hasFormula("DamageMode2") )
							damage = gpm->calculate("DamageMode2", fd);
						break;
					default:
						break;
					}
					if ( critical && !victim->deadflag )
					{
						damage *= 2.0f ;
						str snd = gpm->getStringValue( "Criticals.Use", "wav");
						if ( snd.length() )
						{
							int channel = CHAN_BODY;
							float volume = -1.0f;
							float mindist = -1.0f;
							if ( gpm->hasProperty( "Criticals.Use","channel") )
								channel = (int)gpm->getFloatValue( "Criticals.Use", "channel");
							if ( gpm->hasProperty( "Criticals.Use","volume") )
								volume = (int)gpm->getFloatValue( "Criticals.Use", "volume");
							if ( gpm->hasProperty( "Criticals.Use","mindist") )
								mindist = (int)gpm->getFloatValue( "Criticals.Use", "mindist");
							weapon->Sound(snd, channel, volume, mindist);
						}
						
						str effect = gpm->getStringValue("Criticals.Use", "tikifx");
						if ( effect.length() )
						{
							Vector pos, pos2, fxpos;
							weapon->GetActorMuzzlePosition(&pos, NULL, NULL, NULL, "tag_swipe1");
							weapon->GetActorMuzzlePosition(&pos2, NULL, NULL, NULL, "tag_swipe2");
							fxpos = (pos + pos2) / 2.0f; // Spark is halfway between the two points
							weapon->SpawnEffect(effect, fxpos, Vector(0.0f,0.0f,0.0f), 2.0f); 
						}
					}
					
					if ( gpm->hasFormula("Knockback") )
						knockback = gpm->calculate("Knockback", fd);
				}
				
				Vector painDir;

				painDir = victim->centroid - pos;
				painDir.normalize();
				
				victim->Damage( attacker, attacker, damage, pos, painDir, vec_zero, knockback, 0, means_of_death, -1, -1, weapon );
			}
		}
	}
	
	if ( hit_something && attacker && attacker->isSubclassOf( Player ) && ( means_of_death != MOD_FIRE ) && ( means_of_death != MOD_ON_FIRE ) )
	{
		Player *player = (Player *)attacker;
		player->shotHit();
	}

	return hit_something;
}

Event EV_Explosion_Radius
(
	"radius",
	EV_DEFAULT,
	"f",
	"projectileRadius",
	"set the radius for the explosion"
);
Event EV_Explosion_ConstantDamage
(
	"constantdamage",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Makes the explosion do constant damage over the radius"
);
Event EV_Explosion_DamageEveryFrame
(
	"damageeveryframe",
	EV_TIKIONLY,
	NULL,
	NULL,
	"Makes the explosion damage every frame"
);
Event EV_Explosion_DamageAgain
(
	"damageagain",
	EV_CODEONLY,
	NULL,
	NULL,
	"This event is generated each frame if explosion is set to damage each frame"
);
Event EV_Explosion_Flash
(
	"flash",
	EV_TIKIONLY,
	"fffffff",
	"mintime time color_red color_green color_blue minradius radius",
	"Flash player screens"
);
Event EV_Explosion_RadiusDamage
(
	"radiusdamage",
	EV_TIKIONLY,
	"f",
	"radiusDamage",
	"set the radius damage an explosion does"
);

CLASS_DECLARATION( Projectile, Explosion, NULL )
{
	{ &EV_Explosion_Radius,						&Explosion::SetRadius },
	{ &EV_Explosion_ConstantDamage,				&Explosion::SetConstantDamage },
	{ &EV_Explosion_DamageEveryFrame,			&Explosion::SetDamageEveryFrame },
	{ &EV_Explosion_DamageAgain,				&Explosion::DamageAgain },
	{ &EV_Explosion_Flash,			 	      	&Explosion::SetFlash },
	{ &EV_Explosion_RadiusDamage,		      	&Explosion::SetRadiusDamage },
	{ &EV_Explosion_RadiusDamage,		      	&Explosion::SetRadiusDamage },

	{ NULL, NULL }
};

Explosion::Explosion()
{
	if ( LoadingSavegame )
	{
		// Archive function will setup all necessary data
		return;
	}
	
	radius               = 0;
	radius_damage			= 0.0f;
	constant_damage      = false;
	damage_every_frame   = false;
	flash_mintime           = 0;
	flash_time           = 0;
	flash_type           = 0;

	mins = Vector( -1.0f, -1.0f, -1.0f );
	maxs = Vector( 1.0f, 1.0f, 1.0f );
}

void Explosion::SetFlash( Event *ev )
{
	flash_mintime  = ev->GetFloat( 1 );
	flash_time     = ev->GetFloat( 2 );
	flash_r        = ev->GetFloat( 3 );
	flash_g        = ev->GetFloat( 4 );
	flash_b        = ev->GetFloat( 5 );
	flash_a        = ev->GetFloat( 6 );
	flash_minradius = ev->GetFloat( 7 );
	flash_radius	= ev->GetFloat( 8 );
	flash_type		= 0;
	
	if ( ev->NumArgs() > 8 )
	{
		str t = ev->GetString( 9 );
		
		if ( !t.icmp( "addblend" ) )
			flash_type = 1;
		else if ( !t.icmp( "alphablend" ) )
			flash_type = 0;
	}
}

void Explosion::SetRadius( Event *ev )
{
	radius = ev->GetFloat( 1 );
}

void Explosion::SetRadiusDamage( Event *ev )
{
	radius_damage = ev->GetFloat( 1 );
}

void Explosion::SetConstantDamage( Event * )
{
	constant_damage = true;
}

void Explosion::SetDamageEveryFrame( Event * )
{
	damage_every_frame = true;
}

void Explosion::DamageAgain( Event * )
{
	Entity *owner_ent;
	
	owner_ent = G_GetEntity( owner );
	RadiusDamage( this, owner_ent, radius_damage, NULL, meansofdeath, radius, knockback, constant_damage );
	
	PostEvent( EV_Explosion_DamageAgain, FRAMETIME );
}

Projectile *ProjectileAttack( const Vector &start, Vector &dir, Entity *owner, const str &projectileModel, float fraction,
		float real_speed )
{
	Event          *ev;
	Projectile     *proj=NULL;
	float          newspeed,newlife;
	SpawnArgs      args;
	Entity         *obj;
	float          dot=0;
	
	if ( !projectileModel.length() )
	{
		gi.WDPrintf( "ProjectileAttack : No model specified for ProjectileAttack" );
		return NULL;
	}
	
	args.setArg( "model", projectileModel );
	obj = args.Spawn();
	
	if ( !obj )
	{
		gi.WDPrintf( "projectile model '%s' not found\n", projectileModel.c_str() );
		return NULL;
	}
	
	if ( obj->isSubclassOf( Projectile ) )
		proj = ( Projectile * )obj;
	else
		gi.WDPrintf( "%s is not of class projectile\n", projectileModel.c_str() );
	
	if ( !proj )
		return NULL;

	if ( owner && owner->isSubclassOf( Player ) )
	{
		Player *player = (Player *)owner;
		player->shotFired();
	}
	
	// Create a new projectile entity and set it off
	proj->setModel( projectileModel );
	proj->setMoveType( MOVETYPE_BOUNCE );
	proj->CancelEventsOfType( EV_ProcessInitCommands );
	proj->ProcessInitCommands( proj->edict->s.modelindex );
	proj->owner             = owner->entnum;
	proj->edict->ownerNum   = owner->entnum;
	
	proj->angles            = dir.toAngles();
	proj->charge_fraction   = fraction;
	
	if ( proj->_scaleByCharge )
	{
		proj->edict->s.scale = proj->_minScaleFromCharge + ( proj->_maxScaleFromCharge - proj->_minScaleFromCharge ) * fraction;
		
		proj->damage *= proj->edict->s.scale;
	}
	
	if ( proj->projFlags & P_CHARGE_SPEED )
	{
		newspeed = (proj->speed - proj->minspeed ) * fraction + proj->minspeed;
	}
	else
	{
		newspeed = proj->speed;
	}
	
	if ( real_speed )
		newspeed = real_speed;
	
	if ( proj->addownervelocity )
	{
		dot = DotProduct( owner->velocity, dir );
		if ( dot < 0.0f )
			dot = 0;
	}
	
	Player *player = NULL;
	Vector newAngles = proj->angles;
	Vector newVelocity = dir * ( newspeed + dot );
	newVelocity += proj->addvelocity;
	
	if ( owner->isSubclassOf( Player ) )
	{
		player = static_cast<Player *>(owner);
		if ( player->GetTarget() && player->GetTargetEnemyLocked() )
		{
			Vector anglesToTarget;
			if ( player->GetProjectileLaunchAngles( anglesToTarget, start, newspeed, proj->gravity ) )
			{
				newAngles = anglesToTarget;
				anglesToTarget.AngleVectors( &newVelocity );
				newVelocity *= newspeed;
			}
			else
			{
				anglesToTarget = Vector::Identity();
			}
		}
	}
	
	
	Actor *actor = NULL;
	if ( owner->isSubclassOf( Actor ) )
	{
		actor = static_cast<Actor *>(owner);
		
		if ( actor->combatSubsystem->shouldArcProjectile() )
		{
			Vector anglesToTarget;
			Entity *enemy = actor->enemyManager->GetCurrentEnemy();
			
			if ( enemy )
			{
				Vector ActorToTarget = actor->centroid - enemy->centroid;
				float distToTarget = ActorToTarget.length();
				
				if ( distToTarget > actor->combatSubsystem->GetLowArcRange() )
				{
					if ( actor->combatSubsystem->GetProjectileLaunchAngles( anglesToTarget, start, newspeed, proj->gravity , true ) )
					{
						newAngles = anglesToTarget;
						anglesToTarget.AngleVectors( &newVelocity );
						newVelocity *= newspeed;
					}
					else
					{
						anglesToTarget = Vector::Identity();
					}
				}
				else
				{
					if ( actor->combatSubsystem->GetProjectileLaunchAngles( anglesToTarget, start, newspeed, proj->gravity , false ) )
					{
						newAngles = anglesToTarget;
						anglesToTarget.AngleVectors( &newVelocity );
						newVelocity *= newspeed;
					}
					else
					{
						anglesToTarget = Vector::Identity();
					}
				}
			}			
		}
	}
	
	proj->velocity = newVelocity;
	proj->setAngles( newAngles );

	if ( proj->_notShootable )
	{
		proj->setSolidType( SOLID_BBOX );
		proj->setContents( 0 );
		proj->edict->clipmask = MASK_PROJECTILE_NOTSHOOTABLE;
	}
	else
	{
		proj->setSolidType( SOLID_BBOX );

		if ( proj->_hitsProjectiles )
			proj->edict->clipmask = MASK_PROJECTILE;
		else
			proj->edict->clipmask = MASK_PROJECTILE_NOTSHOOTABLE;
	}
	
	proj->setSize( proj->mins, proj->maxs );
	proj->setOrigin( start );
	//proj->origin.copyTo( proj->edict->s.origin2 );
	
	if ( proj->m_beam )
	{
		proj->m_beam->setOrigin( start );
		proj->m_beam->origin.copyTo( proj->m_beam->edict->s.origin2 );
	}
	
	if ( proj->dlight_radius )
	{
		G_SetConstantLight( &proj->edict->s.constantLight,
			&proj->dlight_color[0],
			&proj->dlight_color[1],
			&proj->dlight_color[2],
			&proj->dlight_radius
			);
	}
	
	// Calc the life of the projectile
	if ( proj->projFlags & P_CHARGE_LIFE )
	{
		newlife = proj->life * fraction;
		
		if ( newlife < proj->minlife )
			newlife = proj->minlife;
	}
	else
	{
		newlife = proj->life;
	}
	
	// Remove the projectile after it's life expires
	ev = new Event( EV_Projectile_Explode );
	proj->PostEvent( ev, newlife );
	
	proj->animate->RandomAnimate( "idle", EV_StopAnimating );
	
	// If can hit owner clear the owner of this projectile in a second
	
	if ( proj->can_hit_owner )
		proj->PostEvent( EV_Projectile_ClearOwner, 1.0f );
	
	// Notify any actor that is in way of projectile
	Vector end_pos;
	trace_t trace;
	Event *event;
	Entity *victim;
	
	end_pos = ( dir * 1000.0f ) + start;
	trace = G_Trace( start, vec_zero, vec_zero, end_pos, owner, MASK_PROJECTILE, false, "ProjectileAttack" );
	
	if ( trace.entityNum != ENTITYNUM_NONE )
	{
		event = new Event( EV_ActorIncomingProjectile );
		event->AddEntity( proj );
		victim = G_GetEntity( trace.entityNum );
		victim->PostEvent( event, 0.0f );
	}

	if ( owner && proj->triggerdetonate )
	{
		Event *newEvent = new Event( EV_Player_Weapon );
		newEvent->AddString( "dual" );
		newEvent->AddString( "nextSwitchTime" );
		newEvent->AddFloat( newlife );
		owner->ProcessEvent( newEvent );
	}
	
	return proj;
}

float BulletAttack(
	const Vector	&start,
	const Vector	&dir,
	const Vector   &right,
	const Vector   &up,
	float    range,
	float  	damage,
	float    knockback,
	int      dflags,
	int      meansofdeath,
	const Vector   &spread,
	int      count,
	Entity   *owner,
	Entity	*weap )
{
	Vector   end;
	int      i;
	trace_t  trace;
	Entity   *ent;
	Player   *player;
	float    damage_total = 0.0f;
	float		original_value;
	float		new_value;
	
	ent = NULL;
	
	if ( owner->isSubclassOf( Player ) )
	{
		player = (Player *)owner;
		
		meansofdeath = (int)player->changetMeansOfDeath( (meansOfDeath_t)meansofdeath );
		
		damage = player->getDamageDone( damage, meansofdeath, false );
		
		player->shotFired();
	}
	
	for ( i=0; i<count; i++ )
	{
		end = start + ( dir * range ) +
			( right * G_CRandom() * spread.x ) +
            ( up    * G_CRandom() * spread.y );
		
		trace = G_FullTrace( start, vec_zero, vec_zero, end, owner, MASK_SHOT, false, "BulletAttack" );
		
		// Do a bloodsplat for debugging
		/*Decal *decal = new Decal;
		decal->setShader( "bloodsplat.spr" );
		decal->setOrigin( Vector( trace.endpos ) + ( Vector( trace.plane.normal ) * 0.2 ) );
		decal->setDirection( trace.plane.normal );
		decal->setOrientation( "random" );
		decal->setRadius( 8 );*/
		
		if ( trace.ent )
			ent = trace.ent->entity;

		/*if ( trace.ent )
		{
			ent = trace.ent->entity;
			
			//Let Entity know a hitscan hit has been registered
			if ( ent->isSubclassOf( Actor ) )
			{
				Actor *act = (Actor *)ent;
				act->SetActorFlag( "incominghitscan" , true );
			}
			
			// See if bullet should bounce off of entity
			
			if ( ent->isSubclassOf( Actor ) )
			{
				Actor *act = (Actor *)ent;
				Vector	real_dir;
				Vector	bounce_start;
				Vector angles;
				Vector left;
				Vector up;
				
				if ( act->GetActorFlag( ACTOR_FLAG_BOUNCE_OFF ) && ( act->Immune( meansofdeath ) || act->takedamage == DAMAGE_NO ) )
				{
					// Play sound
					
					if ( owner )
						owner->Sound( "snd_ricochet", 0 );
					
					real_dir = trace.endpos - start;
					
					real_dir = real_dir * -1.0f;
					
					angles = real_dir.toAngles();
					
					angles.AngleVectors( NULL, &left, &up );
					
					real_dir.normalize();
					real_dir *= range;
					
					real_dir += ( left * G_CRandom() * 100.0f ) + ( up * G_CRandom() * 100.0f );
					
					bounce_start = trace.endpos;
					
					trace = G_Trace( bounce_start, vec_zero, vec_zero, bounce_start + real_dir, NULL, MASK_SHOT, false, "BulletAttack2" );
					
					// Add tracer
					
					//No tracer this time around...  Too many beam weapons

					//if ( G_Random( 1.0f ) < .2f )
					//{
					//	FuncBeam *beam = CreateBeam( NULL, "tracer", bounce_start, trace.endpos, 1, 1.0f, .1f, 0.f );
					//	beam->PostEvent( EV_Remove, 1.0f );
					//}
					
					if ( trace.ent )
					{
						ent = trace.ent->entity;
						
						if ( ent == world )
						{
							// Add bullet hole
							Decal *decal = new Decal;
							decal->setShader( "bullethole" );
							decal->setOrigin( trace.endpos );
							decal->setDirection( trace.plane.normal );
							decal->setOrientation( "random" );
							decal->setRadius( 2.0f );
							
							// Add smoke
							Entity *smoke = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
							
							smoke->setModel( "fx_bulletsmoke.tik" );
							smoke->setOrigin( trace.endpos );
							smoke->animate->RandomAnimate( "idle" );
							smoke->PostEvent( EV_Remove, 2.0f );
						}
					}
					else
					{
						ent = NULL;
					}
				}
			}
		}
		else
		{
			ent = NULL;
		}
		*/
		if ( ent && ent->takedamage )
		{
			
			// Override damage if we're using the GameplayManager system
			//	 Comes from From --
			//		Weapon::Shoot
			//	
			/*
			GameplayManager *gpm = GameplayManager::getTheGameplayManager();
			float bulletDamage;
			
			  if ( weap && gpm->hasObject(weap->getArchetype()) )
			  {
			  str attacktype = "";
			  if ( owner->isSubclassOf( Player ) )
			  {
			  Player *player = (Player*)owner;
			  attacktype = player->getAttackType();
			  }
			  GameplayFormulaData fd(owner, 0, weap, attacktype);
			  Weapon *weapon = (Weapon*)weap;
			  switch ( weapon->GetCurMode() )
			  {
			  case FIRE_MODE1:
			  bulletDamage = gpm->getFloatValue(weapon->getArchetype() + ".Mode1", "bulletdamage");
			  if ( gpm->hasFormula("DamageMode1") )
			  damage = gpm->calculate("DamageMode1", fd, bulletDamage);
			  break;
			  case FIRE_MODE2:
			  bulletDamage = gpm->getFloatValue(weapon->getArchetype() + ".Mode2", "bulletdamage");
			  if ( gpm->hasFormula("DamageMode2") )
			  damage = gpm->calculate("DamageMode2", fd, bulletDamage);
			  break;
			  }
			  if ( gpm->hasFormula("Knockback") )
			  knockback = gpm->calculate("Knockback", fd);
			  }
			*/
			
			original_value = ent->health;
			ent->Damage( NULL,
				owner,
				damage,
				trace.endpos,
				dir,
				trace.plane.normal,
				knockback,
				dflags,
				meansofdeath,
				trace.intersect.surface,
				trace.intersect.bone,
				weap);
			
			new_value = ent->health;
			damage_total += original_value - new_value;
		}
		else 
		{
		Weapon *theWeapon;
		theWeapon = (Weapon*)weap;

		if ( theWeapon && theWeapon->shouldPlayMissSound() )
			{
			theWeapon->SpawnSound( "snd_ricochet" , trace.endpos , -1 , 1.0 );
			}
		}
		
		// Draw a debug trace line to show bullet fire
		if ( g_showbullettrace->integer )
			G_DebugLine( start, end, 1.0f, 1.0f, 1.0f, 1.0f );
	}
	  
	if ( damage_total > 0.0f )
	{
		if ( owner && owner->isSubclassOf( Player ) )
		{
			Player *player = (Player *)owner;
			player->shotHit();
		}
		
		return damage_total;
	}
	else
	{
		return 0;
	}
}

void ExplosionAttack(
   const Vector   &pos,
   Entity   *owner,
   const str      &explosionModel,
   Vector   dir,
   Entity   *ignore,
   float    scale )
{
	Explosion   *explosion;
	Event			*ev;
	float damageMult = 1.0;
	float damage;
	int meansofdeath;
	float damageDone;
	
	
	if ( !owner )
		owner = world;
	
	if ( explosionModel.length() )
	{
		explosion = new Explosion;
		
		// Create a new explosion entity and set it off
		explosion->setModel( explosionModel );
		
		explosion->mins = Vector( -1.0f, -1.0f, -1.0f );
		explosion->maxs = Vector( 1.0f, 1.0f, 1.0f );

		explosion->setSolidType( SOLID_NOT );
		explosion->CancelEventsOfType( EV_ProcessInitCommands );
		
		// Process the INIT commands right away
		explosion->ProcessInitCommands( explosion->edict->s.modelindex );
		
		explosion->owner             = owner->entnum;
		
		explosion->edict->ownerNum   = owner->entnum;
		
		if ( explosion->can_hit_owner )
			explosion->PostEvent( EV_Projectile_ClearOwner, 0.1f );
		
		explosion->angles            = dir.toAngles();
		explosion->velocity          = dir * explosion->speed;
		explosion->edict->s.scale    = scale;
		explosion->setAngles( explosion->angles );
		
		//explosion->setMoveType( MOVETYPE_FLYMISSILE );

		explosion->setMoveType( MOVETYPE_NONE );

		explosion->edict->clipmask = MASK_PROJECTILE;
		explosion->setSize( explosion->mins, explosion->maxs );
		explosion->setOrigin( pos );
		explosion->origin.copyTo( explosion->edict->s.origin2 );
		
		if ( explosion->dlight_radius )
		{
			G_SetConstantLight( &explosion->edict->s.constantLight,
				&explosion->dlight_color[0],
				&explosion->dlight_color[1],
				&explosion->dlight_color[2],
				&explosion->dlight_radius
				);
		}
		
		explosion->BroadcastSound();
		explosion->animate->RandomAnimate( "idle", EV_StopAnimating );
		
		damage = explosion->radius_damage * scale * damageMult;
		meansofdeath = explosion->meansofdeath;
		
		if ( owner->isSubclassOf( Player ) )
		{
			Player *player = (Player *)owner;
			
			meansofdeath = (int)player->changetMeansOfDeath( (meansOfDeath_t)meansofdeath );
			
			damage = player->getDamageDone( damage, explosion->meansofdeath, false );
		}
		
		damageDone = RadiusDamage( explosion,
			owner,
			damage,
			ignore,
			meansofdeath,
			explosion->radius * scale,
			explosion->knockback,
				        explosion->constant_damage
						);

		if ( damageDone && owner && owner->isSubclassOf( Player ) )
		{
			Player *player = (Player *)owner;
			player->shotHit();
		}
		
		if ( explosion->flash_radius )
		{
			FlashPlayers( explosion->origin,
				explosion->flash_r,
				explosion->flash_g,
				explosion->flash_b,
				explosion->flash_a,
				explosion->flash_minradius * scale,
				explosion->flash_radius * scale,
				explosion->flash_mintime,
				explosion->flash_time,
				explosion->flash_type
				);
		}
		
		if ( explosion->damage_every_frame )
		{
			explosion->PostEvent( EV_Explosion_DamageAgain, FRAMETIME );
		}
		
		// Remove explosion after the life has expired
		
		if ( explosion->life )
		{
			if ( explosion->explosionmodel.length() > 0 )
			{
				ev = new Event( EV_Projectile_Explode );
				explosion->PostEvent( ev, explosion->life );
			}
			else
			{
				ev = new Event( EV_Remove );
				explosion->PostEvent( ev, explosion->life );
			}
		}
	}
}

void StunAttack(
   const Vector   &,
   Entity   *attacker,
   Entity   *inflictor,
   float    radius,
   float    time,
   Entity   *ignore )
{
	Entity *ent;
	
	ent = findradius( NULL, inflictor->origin, radius );
	
	while( ent )
	{
		if ( ( ent != ignore ) && ( ( ent->takedamage ) || ent->isSubclassOf( Actor ) ) )
		{
			if ( inflictor->CanDamage( ent, attacker ) )
			{
				// Fixme : Add in knockback
				ent->Stun( time );
			}
		}
		ent = findradius( ent, inflictor->origin, radius );
	}
}

float RadiusDamage(
	Entity   *inflictor,
	Entity   *attacker,
	float      damage,
	Entity   *ignore,
	int      mod,
	float		radius,
	float		knockback,
	qboolean	constant_damage)
{
	float		points;
	Entity	*ent;
	Vector	org;
	Vector	dir;
	float		dist;
	float		rad;
	float totalDamage;
	
	if ( radius )
		rad = radius;
	else
		rad = damage + 60.0f;

	totalDamage = 0.0f;
	
	ent = findradius( NULL, inflictor->origin, rad );
	
	while( ent )
	{
		if ( ( ent != ignore ) && ( ent->takedamage ) && ( ent->edict->solid != SOLID_NOT ) )
		{
			org = ent->centroid;
			dir = org - inflictor->origin;
			dist = dir.length();
			
			if ( dist > rad )
			{
				ent = findradius( ent, inflictor->origin, rad );
				continue;
			}
			
			if ( constant_damage )
			{
				points = damage;
				
			}
			else
			{
				points = damage - ( damage * ( dist / rad ) );
				
				knockback -= knockback * ( dist / rad );
				
				if ( points < 0.0f )
					points = 0.0f;
				
				if ( knockback < 0.0f )
					knockback = 0.0f;
			}
			
			if ( ent == attacker  )
			{
				points *= 0.5f;
			}
			
			if ( points > 0.0f )
			{
				// Add this in for deathmatch maybe
				
				// Only players can use cover
				//if ( !ent->isSubclassOf( Player ) || inflictor->CanDamage( ent, attacker ) )
				if ( inflictor->CanDamage( ent, attacker ) )
				{
					org = ent->centroid;
					dir = org - inflictor->origin;
					ent->Damage( inflictor,
						attacker,
						points,
						org,
						dir,
						vec_zero,
						knockback,
						DAMAGE_RADIUS,
						mod
						);

					totalDamage += points;
				}
			}
		}
		ent = findradius( ent, inflictor->origin, rad );
	}

	return totalDamage;
}


void FlashPlayers(
   const Vector   &org,
   float    r,
   float    g,
   float    b,
   float    a,
   float    minradius,
   float    radius,
   float	mintime,
   float    time,
   int )
{
	trace_t     trace;
	Vector      delta;
	float       length;
	Player      *player;
	gentity_t   *ed;
	int         i;
	Entity      *ent;
	float       newa = 1;
	Vector		dirToExplosion;
	Vector		playerViewDir;
	Vector		playerViewAngles;
	float		dot;
	
	for( i = 0; i < game.maxclients; i++ )
	{
		ed = &g_entities[ i ];
		if ( !ed->inuse || !ed->entity )
			continue;
		
		ent = ed->entity;
		if ( !ent->isSubclassOf( Player ) )
			continue;
		
		player = ( Player * )ent;
		
		if ( !player->WithinDistance( org, radius ) )
			continue;
		
		trace = G_Trace( org, vec_zero, vec_zero, player->origin, player, MASK_OPAQUE, false, "FlashPlayers" );
		if ( trace.fraction != 1.0f )
			continue;
		
		delta = org - trace.endpos;
		length = delta.length();
		
		dirToExplosion = org - player->origin;
		
		playerViewAngles = player->GetVAngles();
		playerViewAngles.AngleVectors( &playerViewDir );
		
		dot = dirToExplosion * playerViewDir;
		
		if ( dot < 0.0f )
			continue;
		
		// If alpha is specified, then modify it by the amount of distance away from the flash the player is
		if ( a != -1.0f )
		{
			if ( length < minradius )
				newa = a;
			else if ( length < radius )
				newa = a * ( 1.0f - ( length - minradius ) / ( radius - minradius ) );
			else
				newa = 0.0f;
		}
		
	/* if ( g_gametype->integer == GT_SINGLE_PLAYER ) // Single player uses the global level variables for flashes
	{
		level.m_fade_alpha      = newa;
		level.m_fade_color[0]   = r;
		level.m_fade_color[1]   = g;
		level.m_fade_color[2]   = b;
		level.m_fade_time       = time;
		level.m_fade_time_start = time;
		
		if ( type == 1 )
			level.m_fade_style = additive;
		else
			level.m_fade_style = alphablend;
	}
	else
	{
		player->AddBlend( r,g,b,newa );
	} */
		
		player->setFlash( Vector( r, g, b ), newa, mintime, time );
	}
}
