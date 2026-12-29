/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from sentient.cpp (Sentient health, armor, damage thresholds, gibs and immunities)

#include "_pch_cpp.h"
#include "entity.h"
#include "sentient.h"
#include "weapon.h"
#include "WeaponDualWield.h"
#include "weaputils.h"
#include "scriptmaster.h"
#include "ammo.h"
#include "armor.h"
#include "misc.h"
#include "inventoryitem.h"
#include "player.h"
#include "actor.h"
#include <qcommon/gameplaymanager.h>
#include "decals.h"

void Sentient::EventGiveHealth( Event *ev )
{
	health = ev->GetFloat( 1 );
}

void Sentient::AddHealth( Event *ev )
{
	float health_to_add;
	float maxhealth;


	health_to_add = ev->GetFloat( 1 );

	if ( ev->NumArgs() > 1 )
		maxhealth = ev->GetFloat( 2 );
	else
		maxhealth = max_health;

	AddHealth( health_to_add, maxhealth );
}

void Sentient::AddHealth( float healthToAdd, float maxHealth )
{
	float tempMaxHealth;
	float newHealth;

	if ( maxHealth )
		tempMaxHealth = maxHealth;
	else
		tempMaxHealth = max_health;

	newHealth = health + healthToAdd;

	// See if the health is already above the max (don't do anything if it is)

	if ( health >= tempMaxHealth )
		return;
	
	if ( newHealth > tempMaxHealth )
		SetHealth(tempMaxHealth);
	else
		SetHealth(newHealth);
	
}

void Sentient::SetBloodModel( Event *ev )
{
	str name;
	str cache_name;
	str models_dir = "models/";
	
	if ( ev->NumArgs() < 1 )
		return;
	
	blood_model = ev->GetString( 1 );
	cache_name = models_dir + blood_model;
	CacheResource( cache_name.c_str(), this );
	
	name = GetBloodSpurtName();
	if ( name.length() )
	{
		cache_name = models_dir + name;
		CacheResource( cache_name.c_str(), this );
	}
	
	name = GetBloodSplatName();
	if ( name.length() )
		CacheResource( name.c_str(), this );
	
	name = GetGibName();
	if ( name.length() )
	{
		cache_name = models_dir + name;
		CacheResource( cache_name.c_str(), this );
	}
}

void Sentient::EventGiveArmor ( Event *ev )
{
	const char *type;
	Item* currentArmor;
	float amount;
	bool pickedup;
	
	currentArmor = NULL;
	currentArmor = FindBaseArmor();
	
	//We can only have 1 base armor
	//if ( currentArmor )
	//	RemoveItem( currentArmor );
	
	// Do the giveItem to put the armor in inventory
	// and to get it instantiated
	type = ev->GetString( 1 );
	
	if ( stricmp(type , "none" ) == 0 )
	{
		currentArmor = NULL;
		currentBaseArmor = NULL;
		return;
	}
	
	if ( ev->NumArgs() > 1 )
		amount = ev->GetFloat( 2 );
	else
		amount = 0;
	
	if ( ev->NumArgs() > 2 )
		pickedup = ev->GetBoolean( 3 );
	else
		pickedup = false;
	
	giveItem( type , amount );
	
	currentArmor = NULL;
	currentArmor = FindBaseArmor();

	if ( pickedup && this->isSubclassOf( Player ) && currentArmor )
	{
		int iconIndex;

		iconIndex = gi.imageindex( "sysimg/icons/items/armor" );
		
		((Player *)this)->setItemText( iconIndex, va( "$$PickedUp$$ %d $$Item-Armor$$", (int)amount ) );
		//gi.centerprintf ( edict, CENTERPRINT_IMPORTANCE_NORMAL, "$$PickedUp$$ %d armor", (int)amount );
	}
	
	// Cast is safe because FindBaseArmor will only return
	// items of type armor
	if ( currentArmor )
		currentBaseArmor = (Armor*)currentArmor;
}

qboolean Sentient::DoGib( int meansofdeath )
{
	if ( !com_blood->integer )
	{
		return false;
	}
	
	if (
		( meansofdeath == MOD_TELEFRAG ) ||
		( meansofdeath == MOD_LAVA )
		)
	{
		return true;
	}
	
	if ( health > -75.0f )
	{
		return false;
	}
	
	// Impact and Crush < -75 health
	if ( ( meansofdeath == MOD_IMPACT ) || ( meansofdeath == MOD_CRUSH ) )
	{
		return true;
	}
	
	return false;
}

//#define WATER_CONVERSION_FACTOR 1.0f

void Sentient::ArmorDamage( ::Damage &damage )
{
	CheckDamageThreshold( damage.damage );

	if ( damageModSystem )
		damageModSystem->resolveDamage(damage);

	ArmorDamage( 
		damage.damage, 
		damage.inflictor, 
		damage.attacker,
		damage.position, 
		damage.direction, 
		damage.normal, 
		damage.knockback, 
		damage.dflags, 
		damage.meansofdeath, 
		damage.surfaceNumber,
		damage.boneNumber,
		damage.weapon,
		damage.showPain
		);
}

void Sentient::ArmorDamage( Event *ev )
{
	float		damage;
	Entity		*inflictor;
	Entity		*attacker;
	Entity		*weapon = 0;
	Vector		position;
	Vector		direction;
	Vector		normal;
	int			knockback;
	int			dflags;
	int			meansofdeath;
	int			surfaceNumber = -1;
	int			boneNumber = -1;

	damage		   = ev->GetFloat  ( 1 );
	inflictor	   = ev->GetEntity ( 2 );
	attacker	   = ev->GetEntity ( 3 );
	position       = ev->GetVector ( 4 );
	direction      = ev->GetVector ( 5 );
	normal         = ev->GetVector ( 6 );
	knockback      = ev->GetInteger( 7 );
	dflags         = ev->GetInteger( 8 );
	meansofdeath   = ev->GetInteger( 9 );

	if ( ev->NumArgs() > 9 )
		surfaceNumber = ev->GetInteger( 10 );

	if ( ev->NumArgs() > 10 )
		boneNumber = ev->GetInteger( 11 );

	if ( ev->NumArgs() > 11 )
		weapon = ev->GetEntity( 12 );

	ArmorDamage( damage, inflictor, attacker, position, direction, normal, knockback, dflags, meansofdeath, surfaceNumber,
			boneNumber, weapon , false );
}

void Sentient::ArmorDamage( float damage, Entity *inflictor, Entity *attacker, const Vector &position, const Vector &direction, 
		const Vector &, int knockback, int dflags, int meansofdeath, int surfaceNumber, int boneNumber, Entity *weapon , bool showPain )
{
	Vector			momentum;
	Event			*event;
	Event			*injuredEvent;
	float			damage_red;
	float			damage_green;
	float			damage_time;
	float			resistance_modifier;
	qboolean		blocked = false;
	qboolean		set_means_of_death;
	Vector			normalizedDirection;
	

	if ( ( takedamage == DAMAGE_NO ) || ( movetype == MOVETYPE_NOCLIP ) )
	   {
		return;
		}
	
	// See if we should set means of death
	
	set_means_of_death = true;
	
	if ( this->isSubclassOf( Actor ) )
	{
		Actor *act = (Actor *)this;
		
		if ( ( act->state_flags & STATE_FLAG_SMALL_PAIN ) && ( meansofdeath == MOD_ON_FIRE || Immune( meansofdeath ) ) )
			set_means_of_death = false;
	}
	
	// See if sentient is immune to this type of damage
	
	if ( Immune ( meansofdeath ) )
	{		
		if ( set_means_of_death )
			means_of_death = meansofdeath;
		
		// Send pain event
		event = new Event( EV_Pain );
		event->AddFloat( 0.0f );
		event->AddEntity( attacker );
		event->AddInteger( meansofdeath );
		event->AddVector( position );
		event->AddVector( direction );
		ProcessEvent( event );
		return;
	}
	
	// Apply any resistances if any
	resistance_modifier = GetResistanceModifier( meansofdeath );
	
	if( resistance_modifier )
	{
		resistance_modifier /= 100.0f;
		float damagemod = resistance_modifier * damage;
		damage -= damagemod;	
	}
	
	// See if the damage is melee and high enough on actor
	
	if ( this->isSubclassOf( Actor ) )
	{
		Actor *act = ( Actor * )this;
		
		// Check the attack if it is melee
		
		if ( ( meansofdeath == MOD_SWORD ) || ( meansofdeath == MOD_CHAINSWORD ) || ( meansofdeath == MOD_AXE ) || 
			( meansofdeath == MOD_FIRESWORD ) || ( meansofdeath == MOD_ELECTRICSWORD ) || ( meansofdeath == MOD_LIGHTSWORD ) )
		{
			// Make sure attack is high enough
			
			if ( position.z - origin.z < act->minimum_melee_height )
			{
				Entity::SpawnEffect("fx/fx-sparkblock.tik", position, vec_zero, 2.0f);
				return;
			}
			
			// Make sure attack is within the damage angles
			
			if ( act->damage_angles )
			{
				Vector attack_angle;
				float yaw_diff;
				
				attack_angle = direction.toAngles();
				
				yaw_diff = angles[YAW] - attack_angle[YAW] + 180.0f;
				
				yaw_diff = AngleNormalize180( yaw_diff );
				
				if ( ( yaw_diff < -act->damage_angles ) || ( yaw_diff > act->damage_angles ) )
				{
					Entity::SpawnEffect("fx_sparkblock.tik", position, vec_zero, 2.0f);
					return;
				}
			}
		}
	}
	
	if ( deadflag )
	{
		// Spawn a blood spurt if this model has one
		if ( ShouldBleed( meansofdeath, true ) )
		{
			AddBloodSpurt( position, direction, boneNumber );
			
			if ( ShouldGib( meansofdeath, damage ) )
				ProcessEvent( EV_Sentient_SpawnBloodyGibs );
		}
		
		if ( set_means_of_death )
			means_of_death = meansofdeath;
		
		if ( ( meansofdeath == MOD_FIRE ) || ( meansofdeath == MOD_FIRESWORD ) || ( meansofdeath == MOD_FIRE_BLOCKABLE ) )
		{
			if ( GetResistanceModifier(meansofdeath) < 100 )
				TryLightOnFire( meansofdeath, attacker );
		}
		
		
		if ( damage > 0.0f )
		{
			// Send pain event
			event = new Event( EV_Pain );
			event->AddFloat( damage );
			event->AddEntity( attacker );
			event->AddInteger( meansofdeath );
			event->AddVector( position );
			event->AddVector( direction );
			event->AddInteger( showPain );
			ProcessEvent( event );
		}
		
		return;
	}
	
	if ( flags & FL_GODMODE )
	{
		return;
	}
	
	if ( currentBaseArmor )
	{
		if ( this->isSubclassOf(Actor) )
		{
			Actor *act;
			qboolean resolveDamage;
			
			act = (Actor*)this;
			
			if (  act->GetActorFlag( ACTOR_FLAG_DISABLED ) || act->GetActorFlag( ACTOR_FLAG_CRIPPLED ) )
				resolveDamage = false;
			else
				resolveDamage = true;
			
			if ( resolveDamage )
				damage = currentBaseArmor->ResolveDamage( damage , meansofdeath , direction , position, attacker );	
		}
		else
			damage = currentBaseArmor->ResolveDamage( damage , meansofdeath , direction , position , attacker );	
	}
	
	if ( this->isSubclassOf( Player ) )
	{
		Vector attack_angle;
		Vector player_angle;
		float yaw_diff;
		Player *player;		
		
		player = ( Player * )this;
		
		
		player_angle = player->GetTorsoAngles();
		attack_angle = direction.toAngles();
		yaw_diff     = player_angle[YAW] - attack_angle[YAW] + 180.0f;
		yaw_diff     = AngleNormalize180( yaw_diff );
		
		// Get real knockback value
		knockback = player->GetKnockback( knockback, blocked );

		// If we don't have a ground entity, cut knockback in half.
		if ( !player->groundentity )
			knockback*=0.5;
		
	}
	
	// Do the kick
	if (!(dflags & DAMAGE_NO_KNOCKBACK))
	{
		if ((knockback) &&
			(movetype != MOVETYPE_NONE) &&
			(movetype != MOVETYPE_STATIONARY) &&
			(movetype != MOVETYPE_BOUNCE) &&
			(movetype != MOVETYPE_PUSH) &&
			(movetype != MOVETYPE_STOP))
		{
			float	m;
			Event *immunity_event;
			Event *resistance_event;
			
			if (mass < 50)
				m = 50;
			else
				m = mass;
			
			normalizedDirection = direction;
			normalizedDirection.normalize();
			momentum = normalizedDirection * ( 500.0f * ( float )knockback / m );
			
			if ( dflags & DAMAGE_BULLET )
            {
				// Clip the z velocity for bullet weapons
				if ( momentum.z > 75.0f )
					momentum.z = 75.0f;
            }
			velocity += momentum;
			
			// Make this sentient vulnerable to falling damage now
			
			if ( Immune( MOD_FALLING ) )
			{
				immunity_event = new Event( EV_Sentient_RemoveImmunity );
				immunity_event->AddString( "falling" );
				ProcessEvent( immunity_event );
			}
			
			if ( Resistant( MOD_FALLING ) )
			{
				resistance_event = new Event( EV_Sentient_RemoveResistance );
				resistance_event->AddString( "falling" );
				ProcessEvent( resistance_event );
			}
			
			
		}
	}
	
	Vector attack_angle;
	float yaw_diff;
	attack_angle = attacker->angles;
	yaw_diff = angles[YAW] - attack_angle[YAW] + 180.0f;
	yaw_diff = AngleNormalize180( yaw_diff );
	
	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	float clashchance = 0.0f;
	if ( gpm->isDefined("clash_chance") )
		clashchance = Q_atof(gpm->getDefine("clash_chance"));
	
	// Consider attacker == inflictor, so we don't clash vs. projectiles.
	if ( in_melee_attack && G_Random() < clashchance && attacker == inflictor)
	{
		if ( ( yaw_diff > -45.0f ) && ( yaw_diff < 45.0f ) )
		{
			if ( attacker->isSubclassOf( Sentient ) )
			{
				Sentient *sent = ( Sentient * )attacker;
				sent->SetAttackBlocked( true );
			}
			
			SetAttackBlocked( true );
			WeaponEffectsAndSound( weapon, "Clash", position );
			means_of_death = meansofdeath;
			return;
		}
	}
	
	// Blocking of the attack by an enemy.
	if ( in_block && ( meansofdeath != MOD_ON_FIRE ) && ( meansofdeath != MOD_EXPLOSION ) )
	{
		if ( ( yaw_diff > -45.0f ) && ( yaw_diff < 45.0f ) )
		{
			if ( ( meansofdeath != MOD_FIRE ) && ( meansofdeath != MOD_LIFEDRAIN ) )
			{
				if ( attacker->isSubclassOf( Sentient ) )
				{
					Sentient *sent = ( Sentient * )attacker;
					sent->SetAttackBlocked( true );
				}
				if ( this->isSubclassOf( Actor ) )
				{
					Actor *act = ( Actor * )this;
					act->AddStateFlag( STATE_FLAG_BLOCKED_HIT );
				}
				
				WeaponEffectsAndSound( weapon, "Blocked", position );
			}
			
			means_of_death = meansofdeath;
			return;
		}
		
		in_block = false;
	}
	
	if ( g_debugdamage->integer )
		G_DebugDamage( damage, this, attacker, inflictor );
	
	// Handle statis damage
	
	if ( meansofdeath == MOD_STASIS )
	{

		if ( damage > 0.0f )
		{
			//Stupid last minute hack to make sure we can't stasis people who will break
			if ( this->isSubclassOf(Actor) )
				{
				Actor *me;
				me = (Actor*)this;
				if ( me->GetActorFlag(ACTOR_FLAG_CANNOT_FREEZE ) )
					{
					return;
					}
				}

			startStasis();
			PostEvent( EV_StopStasis, damage );
		}
		
		return;
	}
	
	if ( meansofdeath != MOD_LIFEDRAIN )
	{
		if ( damage < 0 )
		{
			//Because a resistance of over 100 will Add to health, need to make
			//sure that the health doesn't go over the max
			if( health < max_health ) 
			{
				health -= damage;
				
				if ( health > max_health ) 
					health = max_health;
			}
		}
		else
		{
			health -= damage;
		}
	}
	
	if ( ( damage > 0.0f ) && ( surfaceNumber != -1 ) )
	{
		if ( this->isSubclassOf( Actor ) )
		{
			Actor* theActor = (Actor*)this;
			if( theActor->GetActorFlag(ACTOR_FLAG_USE_DAMAGESKINS) )
			{
				if ( !edict->s.surfaces[ surfaceNumber ] )
					edict->s.surfaces[ surfaceNumber ]++;
				
			}
		}
	}
	
	// Do all of the regional damage stuff
	
	SetRegionalDamage( surfaceNumber, boneNumber, direction );
	
	if ( ( ( meansofdeath == MOD_FIRE ) || ( meansofdeath == MOD_FIRESWORD ) || ( meansofdeath == MOD_FIRE_BLOCKABLE ) ) && !blocked )
	{
		if ( GetResistanceModifier(meansofdeath) < 100 )
			TryLightOnFire( meansofdeath, attacker );
	}
	
	
	// Set means of death
	
	if ( set_means_of_death )
		means_of_death = meansofdeath;
	
	// Spawn a blood spurt if this model has one
	if ( ( damage > 0.0f ) && ShouldBleed( meansofdeath, false ) && !blocked )
	{
		AddBloodSpurt( position, direction, boneNumber );
		
		if ( ( this->isSubclassOf( Actor ) || ( damage > 10.0f ) ) && ShouldGib( meansofdeath, damage ) )
			ProcessEvent( EV_Sentient_SpawnBloodyGibs );
	}
	
	if ( health < 0.1f )
	{
		// See if we can kill this actor or not
		
		if ( this->isSubclassOf( Actor ) )
		{
			Actor *act = ( Actor * )this;
			
			if ( act->IsImmortal() )
				health = 1;
		}
	}
	
	
	if ( health < 0.1f )
	{
		// Recalculate damage so that it is only damage needed to kill
		
		damage += health;
		
		// Make sure health is now 0
		
		health = 0;
		
		if ( ( meansofdeath == MOD_VAPORIZE ) || ( meansofdeath == MOD_VAPORIZE_COMP ) || 
			 ( meansofdeath == MOD_VAPORIZE_DISRUPTOR ) || ( meansofdeath == MOD_VAPORIZE_PHOTON ) || 
			 ( meansofdeath == MOD_SNIPER ) )
		{
			bool canDisintegrate = true;

			//YAY!!! ANOTHER SPECIAL CASE!! WOOPEE!! YEE-HAW!!! MY EXCITEMENT KNOWS NO BOUNDS!!!
			Actor *stupidSpecialCaseActor;
			if ( isSubclassOf( Actor ) )
				{
				//YAY!!!! I get to cast myself!!! YAY!!!!
				stupidSpecialCaseActor = ( Actor* )this;
				if(stupidSpecialCaseActor->GetActorFlag(ACTOR_FLAG_CANNOT_DISINTEGRATE) )
					canDisintegrate = false;
				}

			if ( canDisintegrate )
				{
				event = new Event( EV_DisplayEffect );
				
				event->AddString( "FadeOut" );
				
				if ( meansofdeath == MOD_VAPORIZE_DISRUPTOR )
					event->AddString( "Disruptor" );
				else if ( meansofdeath == MOD_VAPORIZE_PHOTON )
					event->AddString( "Photon" );
				else if ( meansofdeath == MOD_SNIPER )
					event->AddString( "Sniper" );
				else
					event->AddString( "Phaser" );
				
				ProcessEvent( event );

				edict->s.renderfx |= RF_CHILDREN_DONT_INHERIT_ALPHA;
							
				if ( !isSubclassOf( Player ) )
					PostEvent( EV_Remove, 5.0f );
				}
		}
		
		event = new Event( EV_Killed );
		event->AddEntity( attacker );
		event->AddFloat( damage );
		event->AddEntity( inflictor );
		event->AddInteger( meansofdeath );
		event->AddInteger( false );
		event->AddEntity( weapon );
		event->AddVector( direction );
		ProcessEvent( event );
	}
	
	if (
		( meansofdeath == MOD_GAS ) ||
		( meansofdeath == MOD_GAS_BLOCKABLE ) ||
		( meansofdeath == MOD_SLIME ) ||
		( meansofdeath == MOD_POISON )
		)
	{
		damage_green = damage / 50.0f;
		if ( damage_green > 1.0f )
			damage_green = 1.0f;
		if ( ( damage_green < 0.2f ) && ( damage_green > 0.0f ) )
			damage_green = 0.2f;
		damage_red = 0.0f;
	}
	else
	{
		damage_red = damage / 50.0f;
		if ( damage_red > 0.5f )
			damage_red = 0.5f;
		if ( ( damage_red < 0.2f ) && ( damage_red > 0.0f ) )
			damage_red = 0.2f;
		damage_green = 0.0f;
	}
	
	damage_time = damage / 50.0f;
	
	if ( damage_time > 0.5f )
		damage_time = 0.5f;
	
	if ( sv_showdamagecolors->integer && !this->isSubclassOf( Player ) )
	{
		SetOffsetColor( damage_red, damage_green, 0.0f, damage_time );
	}
	
	if ( health > 0.0f && damage > 0.0f )
	{
		// Send pain event
		event = new Event( EV_Pain );
		event->AddFloat( damage );
		event->AddEntity( attacker );
		event->AddInteger( meansofdeath );
		event->AddVector( position );
		event->AddVector( direction );
		event->AddInteger( showPain );
		ProcessEvent( event );
	}
	
	// Send the injured event to our group if we are at or below our critical health and
	// we can send the event;
	if ( _canSendInjuredEvent && ( health / max_health ) < GetCriticalHealthPercentage() )
	{
		injuredEvent = new Event (EV_Sentient_GroupMemberInjured);
		injuredEvent->AddInteger( 1 );
		groupcoordinator->SendEventToGroup(injuredEvent , GetGroupID());
		_canSendInjuredEvent = false;
	}
	
	
	return;
}

void Sentient::SetRegionalDamage( int surface_number, int bone_number, Vector direction )
{
	Vector attack_angle;
	float yaw_diff;
	
	// Save the last surface that was hit
	
	last_surface_hit = surface_number;
	
	// Save the last bone that was hit
	
	last_bone_hit = bone_number;
	
	// Save the last general region that was hit
	
	last_region_hit = 0;
	
	attack_angle = direction.toAngles();
	
	yaw_diff = angles[YAW] - attack_angle[YAW] + 180.0f;
	
	yaw_diff = AngleNormalize180( yaw_diff );
	
	if ( ( yaw_diff < -90.0f ) || ( yaw_diff > 90.0f ) )
		last_region_hit |= REGIONAL_DAMAGE_BACK;
	else
		last_region_hit |= REGIONAL_DAMAGE_FRONT;
}

qboolean Sentient::CanBlock( int meansofdeath, qboolean full_block )
{
	
	// Check to see what a full block can't even block
	
	switch ( meansofdeath )
	{
	case MOD_DROWN :
	case MOD_TELEFRAG :
	case MOD_SLIME :
	case MOD_LAVA :
	case MOD_FALLING :
	case MOD_RADIATION :
	case MOD_IMPALE :
	case MOD_ON_FIRE :
	case MOD_ELECTRICWATER :
	case MOD_EAT :
		return false;
	}
	
	// Full blocks block everything else
	
	if ( full_block )
		return true;
	
	// Check to see what a small block can't block
	
	switch ( meansofdeath )
	{
	case MOD_FIRE :
	case MOD_GAS :
	case MOD_CRUSH_EVERY_FRAME :
		return false;
	}
	
	// Everything else is blocked
	
	return true;
}

void Sentient::AddBloodSpurt( const Vector &position, const Vector &direction, int bone_number )
{
	Entity *blood;
	Vector dir;
	Event *event;
	str blood_splat_name;
	float blood_splat_size;
	float length;
	trace_t trace;
	float scale;
	
	
	if ( !com_blood->integer )
		return;
	
	next_bleed_time = level.time + .5f;
	
	// Calculate a good scale for the blood
	
	if ( mass < 50 )
		scale = .5f;
	else if ( mass > 300 )
		scale = 1.5f;
	else if ( mass >= 200 )
		scale = mass / 200.0;
	else
		scale = .5f + ( (float)mass - 50.0f ) / 300.0f;
	
	// Add blood spurt
	
	blood = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	blood->setModel( blood_model );

	if ( !isSubclassOf( Player ) )
	{
		// Network optimization

		dir[0] = -direction[0];
		dir[1] = -direction[1];
		dir[2] = -direction[2];
		blood->angles = dir.toAngles();

		blood->setAngles( blood->angles );
	}
	
	// Make the blood come from the centroid of the bone if possible
	
	if ( bone_number >= 0 )
	{
		int parent_bone_number;
		Vector bone_pos;
		Vector parent_bone_pos;
		Vector bone_centroid;
		
		parent_bone_number = gi.Bone_GetParentNum( edict->s.modelindex, bone_number );
		
		if ( parent_bone_number >= 0 )
		{
			GetTag( bone_number, &bone_pos );
			GetTag( parent_bone_number, &parent_bone_pos );
			
			bone_centroid = (bone_pos + parent_bone_pos ) * 0.5f;
			
			blood->setOrigin( bone_centroid );
		}
	}
	else
	{
		// Default the blood spurt to the position where the trace stopped
	
		blood->setOrigin( position );
	}

	
	//blood->origin.copyTo( blood->edict->s.origin2 );
	blood->setSolidType( SOLID_NOT );
	blood->setScale( scale );
	
	event = new Event( EV_Remove );
	blood->PostEvent( event, 1.0f );
	
	// Add blood splats near feet
	
	blood_splat_name = GetBloodSplatName();
	blood_splat_size = GetBloodSplatSize();
	
	if ( blood_splat_name.length() && G_Random() < 0.5f )
	{
		dir = origin - centroid;
		dir.z -= 50.0f;
		dir.x += G_CRandom( 20.0f );
		dir.y += G_CRandom( 20.0f );
		
		length = dir.length();
		
		dir.normalize();
		
		dir = dir * ( length + 10.0f );
		
		trace = G_Trace( centroid, vec_zero, vec_zero, centroid + dir, NULL, MASK_DEADSOLID, false, "AddBloodSpurt" );
		
		if ( trace.fraction < 1.0f )
		{
			Decal *decal = new Decal;
			decal->setShader( blood_splat_name );
			decal->setOrigin( Vector( trace.endpos ) + ( Vector( trace.plane.normal ) * 0.2f ) );
			decal->setDirection( trace.plane.normal );
			decal->setOrientation( "random" );
			decal->setRadius( blood_splat_size + G_Random( blood_splat_size ) );
		}
	}
}

qboolean Sentient::ShouldBleed( int meansofdeath, qboolean dead	)
{
	// Make sure we have a blood model
	
	if ( !blood_model.length() )
		return false;
	
	// Don't let the player bleed in single player

	if ( isSubclassOf( Player ) )
		return false;

	// Make sure if we are dead we are allowed to bleed after death
	
	if ( dead && this->isSubclassOf( Actor ) )
	{
		Actor *act = (Actor *)this;
		
		if ( !act->GetActorFlag( ACTOR_FLAG_BLEED_AFTER_DEATH ) )
			return false;
	}
	
	// See if we can bleed now based on means of death
	
	switch ( meansofdeath )
	{
		// Sometimes bleed (based on time)
		
	case MOD_BULLET :
	case MOD_STING :
	case MOD_STING2 :
	case MOD_VORTEX :
	case MOD_CHAINSWORD :
	case MOD_PLASMABEAM :
	case MOD_CRUSH_EVERY_FRAME :
	case MOD_POISON :
	case MOD_ELECTRICWATER :
	case MOD_EAT :
	case MOD_CIRCLEOFPROTECTION :
		
		if ( next_bleed_time > level.time )
			return false;
		
		break;
		
		// Sometimes bleed (based on chance)
		
	case MOD_PLASMASHOTGUN :
		
		if ( next_bleed_time < level.time )
			return true;

		if ( G_Random() > 0.1f )
			return false;
		
		break;
		
		// Never bleed
		
	case MOD_LIFEDRAIN :
	case MOD_SLIME :
	case MOD_LAVA :
	case MOD_GAS :
	case MOD_GAS_BLOCKABLE :
	case MOD_FIRE :
	case MOD_FIRE_BLOCKABLE :
	case MOD_SLING :
	case MOD_DROWN :
	case MOD_FLASHBANG :
	case MOD_ON_FIRE :
	case MOD_FALLING :
	case MOD_RADIATION :
	case MOD_DEATH_QUAD :
		return false;
	}
	
	// Always bleed by default
	
	return true;
}

// ShouldGib assumes that ShouldBleed has already been called

qboolean Sentient::ShouldGib( int meansofdeath, float damage )
{
	// See if we can gib based on means of death
	
	switch ( meansofdeath )
	{
		// Always gib
		
	case MOD_CHAINSWORD :
	case MOD_CRUSH_EVERY_FRAME :
	case MOD_PLASMASHOTGUN :
	case MOD_EAT :
	case MOD_EXPLOSION :
		return true;
		
		break;
		
		// Sometimes gib
		
	case MOD_BULLET :
	case MOD_STING :
	case MOD_STING2 :
		
		if ( G_Random( 100.0f ) < damage * 10.0f )
			return true;
		
		break;
		
	case MOD_PLASMABEAM :
		
		if ( G_Random( 100.0f ) < damage * 5.0f )
			return true;
		
		break;
		
		// Never gib
		
	case MOD_LIFEDRAIN :
	case MOD_SLIME :
	case MOD_LAVA :
	case MOD_GAS :
	case MOD_GAS_BLOCKABLE :
	case MOD_POISON :
	case MOD_FIRE :
	case MOD_FIRE_BLOCKABLE :
	case MOD_SLING :
	case MOD_DROWN :
	case MOD_FLASHBANG :
	case MOD_ON_FIRE :
	case MOD_FALLING :
	case MOD_RADIATION :
	case MOD_VORTEX :
	case MOD_ELECTRICWATER :		
		return false;
	}
	
	// Default is random based on how much damage done
	
	if ( G_Random( 100.0f ) < damage * 2.0f )
		return true;
	
	return false;
}

str Sentient::GetBloodSpurtName( void )
{
	str blood_spurt_name;
	
	if ( blood_model == "fx/fx_bspurt.tik" )
		blood_spurt_name = "fx/fx_bspurt2.tik";
	else if ( blood_model == "fx/fx_gspurt.tik" )
		blood_spurt_name = "fx/fx_gspurt2.tik";
	else if ( blood_model == "fx/fx_bspurt_blue.tik" )
		blood_spurt_name = "fx/fx_bspurt2_blue.tik";
	
	return blood_spurt_name;
}

str Sentient::GetBloodSplatName( void )
{
	str blood_splat_name;
	
	if ( blood_model == "fx/fx_bspurt.tik" )
		blood_splat_name = "bloodsplat.spr";
	else if ( blood_model == "fx/fx_gspurt.tik" )
		blood_splat_name = "greensplat.spr";
	else if ( blood_model == "fx/fx_bspurt_blue.tik" )
		blood_splat_name = "bluesplat.spr";
	
	return blood_splat_name;
}

float Sentient::GetBloodSplatSize( void )
{
	float m;
	
	m = (int)mass;
	
	if ( m < 50.0f )
		m = 50.0f;
	else if ( m > 250.0f )
		m = 250.0f;
	
	return ( 10.0f + ( m - 50.0f ) / 200.0f * 6.0f );
}

str Sentient::GetGibName( void )
{
	str gib_name;
	
	if ( blood_model == "fx/fx_bspurt.tik" )
		gib_name = "fx/fx_rgib";
	else if ( blood_model == "fx/fx_gspurt.tik" )
		gib_name = "fx/fx_ggib";
	else if ( blood_model == "fx/fx_bspurt_green.tik" )
		gib_name = "fx/fx_ggib";
	
	return gib_name;
}

void Sentient::AddImmunity( Event *ev )
{
	str immune_string;
	int new_immunity;
	int number_of_immunities;
	int i;
	
	// No Longer using Immunities.  Now using Resistances
	// A resistance of 100 is immune.  However due to a large 
	// amount of legacy code, the immunity functions will still
	// be inplace, however, they will instead be used as wrappers
	// for the resistance functions
	/*
	number_of_immunities = ev->NumArgs();
	
	for ( i = 1 ; i <= number_of_immunities ; i++ )
	{
		immune_string = ev->GetString( i );

		new_immunity = MOD_NameToNum( immune_string );

		if ( new_immunity != -1 )
			immunities.AddUniqueObject( new_immunity );
	}
	*/
	
	Resistance *new_resistance;
	number_of_immunities = ev->NumArgs();
	
	for ( i = 1 ; i <= number_of_immunities ; i ++ )
	{
		immune_string = ev->GetString( i );
		
		new_immunity = MOD_NameToNum( immune_string );
		
		if ( new_immunity != -1 )
		{
			new_resistance = new Resistance;
			new_resistance->MODIndex = new_immunity;
			new_resistance->ResistanceAmount = 100;
			resistances.AddUniqueObject( new_resistance );
		}
		
	}
}

void Sentient::AddResistance( Event *ev )
{
	Resistance *new_resistance = new Resistance;
	
	if(new_resistance)
	{
		new_resistance->MODIndex = MOD_NameToNum(ev->GetString(1));
		new_resistance->ResistanceAmount = ev->GetInteger(2);
		resistances.AddUniqueObject( new_resistance );
	}
}

void Sentient::RemoveImmunity( Event *ev )
{
	str immune_string;
	int old_immunity;
	int number_of_immunities;
	int i;
	
	Resistance *old_resistance;
	// No Longer using Immunities.  Now using Resistances
	// A resistance of 100 is immune.  However due to a large 
	// amount of legacy code, the immunity functions will still
	// be inplace, however, they will instead be used as wrappers
	// for the resistance functions
	
	/*
	number_of_immunities = ev->NumArgs();
	
	for ( i = 1 ; i <= number_of_immunities ; i++ )
	{
		immune_string = ev->GetString( i );
	  
		old_immunity = MOD_NameToNum( immune_string );
		
		if ( old_immunity != -1 && immunities.ObjectInList( old_immunity ) )
			immunities.RemoveObject( old_immunity );
	}*/
	
	number_of_immunities = ev->NumArgs();
	
	for ( i = 1 ; i <= number_of_immunities ; i++ )
	{
		immune_string = ev->GetString( i );
		
		old_immunity = MOD_NameToNum( immune_string );
		
		for ( int x = resistances.NumObjects(); x > 0 ; x-- )
		{
			old_resistance = resistances.ObjectAt(i);
			if( old_resistance->MODIndex == old_immunity )
			{
				resistances.RemoveObjectAt( x );
				delete old_resistance;
				old_resistance = 0;
			}
		}
	}
}

void Sentient::RemoveResistance( Event *ev )
{
	Resistance *old_resistance;
	int resistance_idx;
	
	resistance_idx = MOD_NameToNum( ev->GetString(1) );
	
	for ( int i = resistances.NumObjects(); i > 0 ; i-- )
	{
		old_resistance = resistances.ObjectAt(i);
		if( old_resistance->MODIndex == resistance_idx )
		{
			resistances.RemoveObjectAt( i );
			delete old_resistance;
			old_resistance = 0;
		}
	}
	
}

qboolean Sentient::Immune( int meansofdeath )
{
	int number_of_immunities, i;
	
	number_of_immunities = immunities.NumObjects();
	
	for( i = 1 ; i <= number_of_immunities ; i++ )
	{
		if ( meansofdeath == immunities.ObjectAt( i ) )
			return true;
	}
	
	return false;
}

qboolean Sentient::Resistant( int meansofdeath )
{
	int number_of_resistances = resistances.NumObjects();
	Resistance *checkResistance;
	
	for( int i = 1; i <= number_of_resistances; i++ )
	{
		checkResistance = resistances.ObjectAt(i);
		
		if( meansofdeath == checkResistance->MODIndex )
			return true;
	}
	
	return false;
	
}

int Sentient::GetResistanceModifier( int meansofdeath )
{
	int number_of_resistances = resistances.NumObjects();
	Resistance *checkResistance;
	
	for( int i = 1; i <= number_of_resistances; i++ )
	{
		checkResistance = resistances.ObjectAt(i);
		
		if( meansofdeath == checkResistance->MODIndex )
			return checkResistance->ResistanceAmount;
	}
	
	return 0;
	
}

void Sentient::TryLightOnFire( int meansofdeath, Entity *attacker )
{
	float chance;
	float min_time;
	float add_time;
	
	
	if ( !com_blood->integer )
		return;
	
	// Get the base chance of catching on fire
	
	if ( meansofdeath == MOD_FIRESWORD )
		chance = .5f;
	else
		chance = .05f;
	
	// Get some values based on whether or not the sentient is a player or an actor
	
	if ( this->isSubclassOf( Player ) )
	{
		chance = chance / 2.0f;
		min_time = 4.0f;
		add_time = 2.0f;
	}
	else
	{
		min_time = 8.0f;
		add_time = 4.0f;
		
		// Going to use MOD_FIRE to force fire on Actors - not players
		if ( meansofdeath == MOD_FIRE )
			chance = 1.0f;
	}
	
	// Make sure not immune to on_fire
	
	if ( Immune( MOD_ON_FIRE ) )
		return;
	
	// See if we should catch the victim on fire
	
	if ( G_Random() < chance )
	{
		Event *event;
		int number_of_tags;
		int i;
		const char *tag_name;
		int number_of_fires_to_add;
		float scale;
		float chanceToChange;
		
		if ( !on_fire )
		{
			on_fire_tagnums[0] = -1;
			on_fire_tagnums[1] = -1;
			on_fire_tagnums[2] = -1;
		}
		
		if ( mass >= 200 )
			number_of_fires_to_add = 3;
		else if ( mass >= 100 )
			number_of_fires_to_add = 2;
		else
			number_of_fires_to_add = 1;
		
		if ( mass > 200 )
			scale = 1.25f;
		else if ( mass >= 300 )
			scale = 1.75f;
		else
			scale = 1.00f;
		
		chanceToChange = 0.05f;
		
		number_of_tags = gi.NumTags( edict->s.modelindex );
		
		if ( number_of_tags )
		{
			for ( i = 0 ; i < number_of_fires_to_add ; i++ )
			{
				if ( !on_fire || ( G_Random() < chanceToChange ) )
				{
					if ( on_fire && ( on_fire_tagnums[i] >= 0 ) )
					{
						tag_name = gi.Tag_NameForNum( edict->s.modelindex, on_fire_tagnums[i] );
						
						if ( _displayFireEffect )
						{
							event = new Event( EV_RemoveAttachedModel );
							event->AddString( tag_name );
							event->AddFloat( 0.0f );
							event->AddString( "models/fx_catchfire.tik" );
							ProcessEvent( event );
						}
					}
					
					on_fire_tagnums[i] = G_Random( number_of_tags );
					tag_name = gi.Tag_NameForNum( edict->s.modelindex, on_fire_tagnums[i] );
					
					if ( _displayFireEffect )
					{
						event = new Event( EV_AttachModel );
						event->AddString( "fx_catchfire.tik" );
						event->AddString( tag_name );
						event->AddFloat( scale );
						ProcessEvent( event );
					}
				}
			}
			
			if ( !on_fire )
			{
				on_fire = true;
				fire_owner = attacker;
				PostEvent( EV_Sentient_OnFire, FRAMETIME );
				next_catch_on_fire_time = level.time + .15f + G_Random( .2f );
				on_fire_stop_time = level.time + min_time + G_Random( add_time );
			}
		}
	}
}

void Sentient::OnFire( Event * )
{
	float damage;
	
	// See if we should stop being on fire
	
	if ( !on_fire || ( on_fire_stop_time <= level.time ) || ( gi.pointcontents( origin, 0 ) & MASK_WATER ) )
	{
		// Stop the fire
		
		ProcessEvent( EV_Sentient_StopOnFire );
		return;
	}
	
	// Cause a little bit of damage
	
	if ( this->isSubclassOf( Player ) )
		damage = 0.05;
	else
		damage = 0.5;

	if ( fire_owner && fire_owner->isSubclassOf( Player ) )
	{
		Player *player = (Player *)(Entity *)fire_owner;
		
		damage = player->getDamageDone( damage, MOD_ON_FIRE, false );
	}
	
	Damage( fire_owner, fire_owner, damage, vec_zero, vec_zero, vec_zero, 0, 0, MOD_ON_FIRE );
	
	// Try to set other sentients on fire
	
	if ( next_catch_on_fire_time <= level.time )
	{
		MeleeAttack( centroid, centroid, 0.05f, fire_owner, MOD_FIRE, maxs[0] + 10, -maxs[2] / 2, maxs[2] / 2, 0.0f, false );
		next_catch_on_fire_time = level.time + .15f + G_Random( .2f );
	}
	
	// Call this event again next frame
	
	PostEvent( EV_Sentient_OnFire, FRAMETIME );
}

void Sentient::StopOnFire( Event * )
{
	int i;
	const char *tag_name;
	Event *event;
	
	
	for( i = 0 ; i < 3 ; i++ )
	{
		if ( ( on_fire_tagnums[i] >= 0 ) && ( on_fire_tagnums[i] < gi.NumTags( edict->s.modelindex ) ) )
		{
			tag_name = gi.Tag_NameForNum( edict->s.modelindex, on_fire_tagnums[i] );
	
			if ( _displayFireEffect )
			{
				event = new Event( EV_RemoveAttachedModel );
				event->AddString( tag_name );
				event->AddFloat( 0.0f );
				event->AddString( "models/fx_catchfire.tik" );
				ProcessEvent( event );
			}
		}
	}

	on_fire_tagnums[ 0 ] = -1;
	on_fire_tagnums[ 1 ] = -1;
	on_fire_tagnums[ 2 ] = -1;
	
	on_fire = false;

	CancelEventsOfType( EV_Sentient_OnFire );
}

void Sentient::SpawnBloodyGibs( Event *ev )
{
	str gib_name;
	int number_of_gibs;
	float scale;
	Entity *ent;
	str real_gib_name;
	
	if ( !com_blood->integer )
		return;
	
	//if ( GetActorFlag( ACTOR_FLAG_FADING_OUT ) )
	//	return;
	
	gib_name = GetGibName();
	
	if ( !gib_name.length() )
		return;
	
	// Determine the number of gibs to spawn
	
	if ( ev->NumArgs() > 0 )
	{
		number_of_gibs = ev->GetInteger( 1 );
	}
	else
	{
		if ( max_gibs == 0 )
			return;
		
		if ( deadflag )
			//number_of_gibs = G_Random( max_gibs / 2 ) + 1;
			number_of_gibs = max_gibs;
		else
			number_of_gibs = (int)G_Random( (float)max_gibs ) + 1;
	}
	
	// Make sure we don't have too few or too many gibs
	
	if ( ( number_of_gibs <= 0 ) || ( number_of_gibs > 9 ) )
		return;
	
	if ( ev->NumArgs() > 1 )
	{
		scale = ev->GetFloat( 2 );
	}
	else
	{
		// Calculate a good scale value
		
		if ( mass <= 50 )
			scale = 1.0;
		else if ( mass <= 100 )
			scale = 1.1;
		else if ( mass <= 250 )
			scale = 1.2;
		else
			scale = 1.3;
	}
	
	// Spawn the gibs
	
	real_gib_name = gib_name;
	real_gib_name += number_of_gibs;
	real_gib_name += ".tik";
	
	ent = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	ent->setModel( real_gib_name.c_str() );
	ent->setScale( scale );
	ent->setOrigin( centroid );
	ent->animate->RandomAnimate( "idle" );
	ent->PostEvent( EV_Remove, 1.0f );
	
	Sound( "snd_decap", CHAN_BODY, 1.0f, 300.0f );
}

void Sentient::SetMaxGibs( Event *ev )
{
	max_gibs = ev->GetInteger( 1 );
}

//
// Armor Stuff
//
void Sentient::SetArmorValue(int armorVal)
{
	if ( currentBaseArmor )
		currentBaseArmor->setAmount( armorVal );
	
}

int Sentient::GetArmorValue()
{
	if ( currentBaseArmor )
		return currentBaseArmor->getAmount();
	
	return 0;
}

//--------------------------------------------------------------
// Name:		AddHealthOverTime()
// Class:		Sentient
//
// Description:	Adds the specified percentage of health right away,
//				then posts an event to AddHealthAtInterval to
//				kick start a health regeneration event chain
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Sentient::AddHealthOverTime( Event *ev )
{
	float percentageToAdd	= ev->GetFloat( 1 );
	float percentageToRegen = ev->GetFloat( 2 );
	float interval			= ev->GetFloat( 3 );
	float maxPercentage		= ev->GetFloat( 4 );
	float addHealth;
	float maxHealth;
	Event *regenEvent;
	
	//Translate our percentages into real numbers
	addHealth = percentageToAdd * max_health;
	maxHealth = maxPercentage * max_health;
	
	//Check if adding the initial health will put us
	//over our maximum allowed
	if ( (addHealth + health) >= maxHealth )
	{
		health = maxHealth;
		return;
	}
	else
		health+= addHealth;
	
	//Now Generate our AddHealthAtInterval Event
	//which will continue the regeneration process
	regenEvent = new Event(EV_Sentient_HealAtInterval);
	
	if ( !regenEvent)
	{
		assert(regenEvent);
		return;
	}
	
	regenEvent->AddFloat(percentageToRegen);
	regenEvent->AddFloat(interval);
	regenEvent->AddFloat(maxPercentage);
	
	PostEvent( regenEvent, interval );	
}

//--------------------------------------------------------------
// Name:		AddHealthAtInterval()
// Class:		Sentient
//
// Description:	Adds the regen percentage to the health
//				of the percentage... if the health is
//				still not the maxPercentage, then it
//				will generate a new event of its own
//				type
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Sentient::AddHealthAtInterval( Event *ev )
{
	float percentageToRegen = ev->GetFloat( 1 );
	float interval			= ev->GetFloat( 2 );
	float maxPercentage		= ev->GetFloat( 3 );
	float addHealth;
	float maxHealth;
	Event *regenEvent;
	
	//Translate our percentages into real numbers
	addHealth = percentageToRegen * max_health;
	maxHealth = maxPercentage * max_health;
	
	//Check if adding the initial health will put us
	//over our maximum allowed
	if ( (addHealth + health) >= maxHealth )
	{
		SetHealth(maxHealth);
		return;
	}
	else
		SetHealth(health + addHealth);
	
	//Now Generate a new AddHealthAtInterval Event
	//which will continue the regeneration process
	regenEvent = new Event(EV_Sentient_HealAtInterval);
	
	if ( !regenEvent)
	{
		assert(regenEvent);
		return;
	}
	
	regenEvent->AddFloat(percentageToRegen);
	regenEvent->AddFloat(interval);
	regenEvent->AddFloat(maxPercentage);
	
	PostEvent( regenEvent, interval );
}

void Sentient::SetHealth( float newHealth )
{
	health = newHealth;

	if ( ( health / max_health ) > GetCriticalHealthPercentage() )
		_canSendInjuredEvent = true;
}

//--------------------------------------------------------------
// Name:		SetDamageThreshold()
// Class:		Sentient
//
// Description:	Sets Values on our damageThreshold structure
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Sentient::SetDamageThreshold( Event *ev )
{
	_damageThreshold.maxDamage = ev->GetFloat( 1 );
	_damageThreshold.duration = ev->GetFloat( 2 );
	_damageThreshold.startTime = 0;
}

//--------------------------------------------------------------
// Name:		CheckDamageThreshold()
// Class:		Sentient
//
// Description:	Checks if we have hit our damageThreshold
//				meaning, we have taken at least X damage 
//				in Y amount of time.
//
// Parameters:	float damageValue
//
// Returns:		None
//--------------------------------------------------------------
void Sentient::CheckDamageThreshold( float damageValue )
{
	//First Check if we even need to bother doing further 
	//checks
	float timeDiff;
	
	if ( _damageThreshold.maxDamage < 0 )
		return;
	
	if( _damageThreshold.startTime == 0 )
		_damageThreshold.startTime = level.time;
	
	timeDiff = level.time - _damageThreshold.startTime;
	
	//Now we check if our timeDiff is greater than our 
	//damageThreshold's duration.  If it is, then obviously
	//we didn't hit our threshold, so we need to update 
	//our starttime and currentDamage;
	if ( _damageThreshold.duration >= 0 && timeDiff > _damageThreshold.duration )
	{
		_damageThreshold.startTime = level.time;
		_damageThreshold.currentDamage = damageValue;
		return;
	}
	
	//Well, we're still within our timeframe to hit our
	//threshold, so we'll add the damageValue to our 
	//damageThreshold's currentDamage and check to see
	//if we hit the wall.
	_damageThreshold.currentDamage += damageValue;
	
	if ( _damageThreshold.currentDamage >= _damageThreshold.maxDamage )
	{		
		//Yay, more casting... I'm so excited about this
		if ( this->isSubclassOf(Actor) )
		{
			Actor *actor;
			actor = (Actor*)this;			
			actor->AddStateFlag(STATE_FLAG_DAMAGE_THRESHOLD_EXCEEDED);
		}		
		
		//Clear out our structure
		ClearDamageThreshold();
	}
}

//--------------------------------------------------------------
// Name:		DisplayFireEffect
// Class:		Sentient
//
// Description:	Sets the flag to display the fire effect while this entity
//				is on fire.  Note: this doesn't prevent the "on fire" state,
//				nor does it prevent the damage from the fire.  It's just
//				the fire effect itself that's not displayed.
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Sentient::DisplayFireEffect( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		_displayFireEffect = ev->GetBoolean( 1 );
	else
		_displayFireEffect = true;
}

void Sentient::ClearDamageThreshold( Event * )
{
	ClearDamageThreshold();
}

void Sentient::ClearDamageThreshold()
{
	_damageThreshold.startTime = level.time;
	_damageThreshold.currentDamage = 0.0f;
}

void Sentient::SetArmorActiveStatus( Event *ev )
{
	bool status = ev->GetBoolean( 1 );

	SetArmorActiveStatus( status );
}

void Sentient::SetArmorActiveStatus(bool status)
{
	if ( currentBaseArmor )
	{
		Event* statusEvent;

		statusEvent = new Event ( EV_Armor_SetActiveStatus );
		statusEvent->AddInteger( status );
		currentBaseArmor->ProcessEvent ( statusEvent );
	}
}

void Sentient::SetArmorMultiplier( Event *ev )
{
	if ( currentBaseArmor )
	{
		float multiplier = ev->GetFloat( 1 );
		SetArmorMultiplier( multiplier );
	}
}

void Sentient::SetArmorMultiplier( float multiplier )
{
	Event* multiplierEvent;
	multiplierEvent = new Event ( EV_Armor_SetMultiplier );

	multiplierEvent->AddFloat( multiplier );

	if ( currentBaseArmor )
		currentBaseArmor->ProcessEvent ( multiplierEvent );
}


void Sentient::AddToMyArmor( Event *ev )
{
	AddToMyArmor( ev->GetFloat( 1 ) );
}

void Sentient::AddToMyArmor( float amountToAdd )
{
	if ( currentBaseArmor )
		currentBaseArmor->setAmount( currentBaseArmor->getAmount() + amountToAdd );
}

void Sentient::SetMyArmorAmount( Event *ev )
{
	SetMyArmorAmount( ev->GetFloat(1) );
}

void Sentient::SetMyArmorAmount( float amount )
{
	if ( currentBaseArmor )
		currentBaseArmor->setAmount( amount );

}

void Sentient::ArmorEvent( Event *ev )
{
	if ( !currentBaseArmor )
		return;
	
	Event *e;
	e = new Event( ev->GetToken( 1 ) );
	
	for( int i=2; i<=ev->NumArgs(); i++ )
		e->AddToken( ev->GetToken( i ) );
	
	currentBaseArmor->ProcessEvent( e );
}
