/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from actor.cpp/actor_dialog.cpp (Actor death, gibs, finishing moves and limbo)

#include "_pch_cpp.h"
#include "actor.h"
#include "behavior.h"
#include "behaviors_specific.h"
#include "scriptmaster.h"
#include "doors.h"
#include "gibs.h"
#include "misc.h"
#include "specialfx.h"
#include "object.h"
#include "scriptslave.h"
#include "explosion.h"
#include "misc.h"
#include "player_start.h"
#include "characterstate.h"
#include "weaputils.h"
#include "player.h"
#include "armor.h"
#include "groupcoordinator.h"
#include "gameplaymanager.h"
#include "teammateroster.h"
#include "talk.h"
#include "equipment.h"
#include "cloak_system.h"
#include "holodeck_sim.h"
#include "phaser_modes.h"
#include "progression_system.h"
#include "squad_command.h"
#include "weapon_overheat.h"

void Actor::Dead( Event * )
	{
   Vector   min, max;

   // stop animating legs
   animate->StopAnimatingAtEnd();

	// Make sure we can walk through this guys corpse
	edict->clipmask = MASK_DEADSOLID;
	if ( edict->solid != SOLID_NOT )
		setContents( CONTENTS_CORPSE );

	if ( edict->s.torso_anim & ANIM_BLEND )
		animate->StopAnimatingAtEnd( torso );

	edict->s.eFlags |= EF_DONT_PROCESS_COMMANDS;

	if ( !groundentity && ( velocity != vec_zero ) && ( movetype != MOVETYPE_STATIONARY ) )
		{
		// wait until we hit the ground
		PostEvent( EV_Actor_Dead, FRAMETIME );
		return;
		}

	// don't allow them to fly, think, or swim anymore
	flags &= ~( FL_SWIM | FL_FLY );
	turnThinkOff();

   deadflag = DEAD_DEAD;
   setMoveType( MOVETYPE_NONE );
   setOrigin( origin );

	if ( trigger )
      {
		trigger->ProcessEvent( EV_Remove );
      }

	if ( spawnparent )
		PostEvent( EV_Actor_Fade, .5f );
	else
		PostEvent( EV_Actor_Fade, 5.0f );
	}

void Actor::KilledEffects( Entity *attacker )
   {
   Entity   *ent;
   Event    *event;
	str		target_name;

   if ( g_debugtargets->integer )
      {
      G_DebugTargets( this, "Actor::KilledEffects" );
      }

   //
   // kill the killtargets
   //
	target_name = KillTarget();
	if ( target_name && strcmp( target_name, "" ) )
		{
      ent = NULL;
		do
			{
			ent = G_FindTarget( ent, target_name );
			if ( !ent )
				{
				break;
				}
			ent->PostEvent( EV_Remove, 0.0f );
			}
		while ( 1 );
		}

   //
   // fire targets
   //
	target_name = Target();
	if ( target_name && strcmp( target_name, "" ) )
		{
      ent = NULL;
		do
			{
			ent = G_FindTarget( ent, target_name );
			if ( !ent )
				{
				break;
				}

			event = new Event( EV_Activate );
			event->AddEntity( attacker );
			ent->PostEvent( event, 0.0f );
			}
		while ( 1 );
		}
   //
   // see if we have a kill_thread
   //
	if ( kill_thread.length() > 1 )
      {
      CThread * thread;
      //
      // create the thread, but don't start it yet
      //
      thread = ExecuteThread( kill_thread, false, this );
      if ( !thread )
         warning( "Killed", "could not process kill_thread" );

      }
   }

void Actor::Killed( Event *ev )
   {
   Vector   position;
	ClassDef *cls;
	str deathanim;
	str newdeathanim;
   Entity *attacker;
	float damage;
	qboolean fallingDeath;
	Weapon *weapon = 0;

	attacker = ev->GetEntity( 1 );
	damage   = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 4 )
		fallingDeath = ev->GetBoolean( 5 );
	else
	   fallingDeath = false;

	if ( ev->NumArgs() > 5 )
		weapon = (Weapon *)ev->GetEntity( 6 );

	bool phaserStunHit = ( means_of_death == MOD_STASIS || hz_sim::IsStunDamageActive() );
	if ( !phaserStunHit && means_of_death == MOD_PHASER )
	{
		if ( weapon )
		{
			phaserStunHit = ( weapon->GetPhaserMode() == hz_sim::PhaserMode::Stun ) ||
							!Q_stricmp( weapon->getName().c_str(), "Phaser-stx" );
		}
		else if ( attacker && attacker->isSubclassOf( Sentient ) )
		{
			Sentient* s = static_cast<Sentient*>( attacker );
			const weaponhand_t hands[3] = { WEAPON_RIGHT, WEAPON_LEFT, WEAPON_DUAL };
			for ( weaponhand_t h : hands )
			{
				if ( Weapon* aw = s->GetActiveWeapon( h ) )
				{
					if ( aw->GetPhaserMode() == hz_sim::PhaserMode::Stun )
					{
						phaserStunHit = true;
						break;
					}
				}
			}
		}
	}

	if ( phaserStunHit || hz_sim::HolodeckSimManager::Get().IsEnemyHolographicNonLethal() )
	{
		EnterUnconsciousStun( 12.0f * hz_sim::ProgressionSystem::Get().GetStasisDurationMultiplier() );
		return;
	}

	if ( actortype == IS_TEAMMATE && !fallingDeath &&
		 means_of_death != MOD_SUICIDE && means_of_death != MOD_GIB &&
		 !_downedState && hz_sim::SquadCommandManager::Get().FindSlotByEntNum( entnum ) >= 0 )
	{
		EnterActorDowned();
		return;
	}

	{
		auto& cloak = hz_sim::CloakSystemManager::Get();
		cloak.SetCloaked( entnum, false );
		cloak.SetTachyonTagged( entnum, false );
		cloak.SyncEntityFlags( entnum, edict->s.eFlags, edict->s.renderfx, edict->s.alpha );
	}

	// Update boss health if necessary

	if ( GetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH ) && max_boss_health )
		{
		Player *pl = GetPlayer( 0 );
		if ( !pl || ( origin - pl->origin ).lengthSquared() <= 6000.0f * 6000.0f )
			{
			char bosshealth_string[20];
			snprintf( bosshealth_string, sizeof( bosshealth_string ), "%.5f", health / max_boss_health );
			gi.cvar_set( "bosshealth", bosshealth_string );
			}
		}

	//if the actor is a teammate, update the teammates killed #.
	//We dont who the attacker is. 
	if(actortype == IS_TEAMMATE)
	{
		Player* player = GetPlayer(0);
		if( player->client )
		{
			++player->client->ps.stats[ STAT_TEAMMATES_KILLED ];
		}
	}
	else
	{
		UnreserveCurrentHelperNode();
	}
	
	// Add to the players action level

	if ( damage && attacker && attacker->isSubclassOf( Player ) )
		{
		Player *player = (Player *)attacker;
	   
		//player->IncreaseActionLevel( damage / 4.0f );

		// Calculate the number of points for this kill (0, if we're not using,
		// the gameplay system).
		float points = 0.0f;
		GameplayManager *gpm = GameplayManager::getTheGameplayManager();
		GameplayFormulaData fd(player, this, weapon, player->getAttackType());
		if ( gpm->hasObject(player->getArchetype()) && gpm->hasFormula("Points"))
			points = gpm->calculate("Points", fd);
		player->AwardPoints((int)points);

		if(actortype == IS_ENEMY)
			{
			if( player->client )
				{
				++player->client->ps.stats[ STAT_ENEMIES_KILLED ];
				}
			}
		}

	if ( damage && attacker && attacker->isSubclassOf( Actor ) )
		{
		Actor *actor = (Actor*)attacker;

		actor->InContext( "killedenemy" , 0 );
		}

	// If we have a behavior going for some reason, kill it now.
//	if ( behavior )
//		{
//		behavior->End(*this);
//		behavior = NULL;
//		}

	if ( attacker )
		KilledEffects( attacker );

	if ( next_pain_sound_time <= level.time && !GetActorFlag( ACTOR_FLAG_NO_PAIN_SOUNDS ) )
		{
		next_pain_sound_time = level.time + 0.4f + G_Random( 0.2f );
		BroadcastSound();
		}

	if ( !GetActorFlag( ACTOR_FLAG_DIE_COMPLETELY ) )
		return;

	// See if means of death should be bumped up from MOD_BULLET to MOD_FAST_BULLET

	if ( means_of_death == MOD_BULLET )
		{
		if ( bullet_hits < 5 )
			bullet_hits = 0;

		if ( (int)G_Random( 100 ) < ( bullet_hits * 10 ) )
			means_of_death = MOD_FAST_BULLET;
		}

	if ( means_of_death == MOD_ELECTRIC )
	{
		Event *event;

		event = new Event( EV_DisplayEffect );
		event->AddString( "electric" );
		ProcessEvent( event );

		event = new Event( EV_DisplayEffect );
		event->AddString( "noelectric" );
		PostEvent( event, 3.0f + G_Random( 2.0f ) );
	}

	if	(
		means_of_death == MOD_EXPLOSION       ||
		means_of_death == MOD_SMALL_EXPLOSION ||
		means_of_death == MOD_PLASMASHOTGUN 
		)
		{
		float chance = G_Random();
		if ( chance >= .45 )
			{
			Vector attackerToSelf = origin - attacker->origin;
			attackerToSelf.z = deathKnockbackVerticalValue;
			attackerToSelf.normalize();
			attackerToSelf *= deathKnockbackHorizontalValue;
			velocity = attackerToSelf;
			}
		}

	// Make sure all bones are put back in their normal positions

	if ( edict->s.bone_tag[ ACTOR_MOUTH_TAG ] != -1 )
		SetControllerAngles( ACTOR_MOUTH_TAG, vec_zero );

	if ( edict->s.bone_tag[ ACTOR_HEAD_TAG ] != -1 )
		SetControllerAngles( ACTOR_HEAD_TAG, vec_zero );

	if ( edict->s.bone_tag[ ACTOR_TORSO_TAG ] != -1 )
		SetControllerAngles( ACTOR_TORSO_TAG, vec_zero );

	if ( edict->s.bone_tag[ ACTOR_LEYE_TAG ] != -1 )
		SetControllerAngles( ACTOR_LEYE_TAG, vec_zero );

	if ( edict->s.bone_tag[ ACTOR_REYE_TAG ] != -1 )
		SetControllerAngles( ACTOR_REYE_TAG, vec_zero );

	
	if ( !fallingDeath )
		{
		// Stop behavior
		cls = getClass( "idle" );
		SetBehavior( ( Behavior * )cls->newInstance() );
		}
	
	 //If the MissionFailed keeps coming up, make sure the tiki file is set correctly,
	if ( !GetActorFlag( ACTOR_FLAG_ALLOWED_TO_KILL ) && attacker && attacker->isSubclassOf( Player ) )
		G_MissionFailed( "CivilianKilled" ); 

	// don't allow them to fly or swim anymore
	flags &= ~( FL_SWIM | FL_FLY );

	deadflag = DEAD_DYING;

	groundentity = NULL;

	edict->svflags |= SVF_DEADMONSTER;

	stopStasis();

	if ( !GetActorFlag( ACTOR_FLAG_STAYSOLID ) )
		{
		edict->clipmask = MASK_DEADSOLID;

		if ( edict->solid != SOLID_NOT )
			setContents( CONTENTS_CORPSE );
		}

	// Stop the actor from talking

	if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
		{
		CancelEventsOfType( EV_SetControllerAngles );
		StopSound( CHAN_DIALOG );
		}
	
	// Remove the actor from it's group
	//groupcoordinator->RemoveEntityFromGroup( this , GetGroupID() );
	groupcoordinator->MemberDied( this , GetGroupID() );

	if ( !fallingDeath )
		{
		deathanim = "death";

      if ( GetActorFlag( ACTOR_FLAG_IN_ALCOVE ) )
         deathanim = "death_alcove";

		// See if this actor has a death state in its state machine

		if ( statemap )
			{
			int count = 0;
			State	*temp_state;
			State	*last_temp_state = NULL;
			str temp_anim;

			if ( behavior )
				{
				behavior->End( *this );
				delete behavior;
				behavior = NULL;
				}

			if ( torsoBehavior )
				{
				torsoBehavior->End( *this );
				delete torsoBehavior;
				torsoBehavior = NULL;
				}

			temp_state = statemap->FindState( "DEATH" );

			if ( temp_state )
				{
				do
					{
					count++;
					if ( count > 50 )
						{
						gi.Error( ERR_DROP, "Stopping due to possible infinite state loop in death state\n" );
						break;
						}

					// Process the current state
					if ( last_temp_state != temp_state )
						{
						// Get the new animation name

						temp_anim = temp_state->getLegAnim( *this, &conditionals );

						if ( temp_anim.length() )
							newdeathanim = temp_anim;

						// Process exit commands of the last state

						if ( last_temp_state )
							last_temp_state->ProcessExitCommands( this );

						// Process the entry commands of the new state

						temp_state->ProcessEntryCommands( this );
						}

					// Determine the next state to go to

					last_temp_state = temp_state;
					temp_state = temp_state->Evaluate( *this, &conditionals );
					}
					while ( last_temp_state != temp_state );
				}

			if ( newdeathanim.length() > 0 )
				deathanim = newdeathanim;
			}

		// Play the death animation
		
		if ( animate )
			{
			animate->ClearTorsoAnim();
         animate->ClearLegsAnim();
			}
		SetAnim( deathanim, EV_Actor_Dead , legs);

		ChangeAnim();
		}
	
	// See if we were spawned by another actor

	if ( spawnparent )
		{
		spawnparent->num_of_spawns--;
		}

	// See if we should notify others

	if ( GetActorFlag( ACTOR_FLAG_NOTIFY_OTHERS_AT_DEATH ) )
		NotifyOthersOfDeath();
	
	// Do Game Specific Death Stuff
	if ( gameComponent && attacker )
		gameComponent->HandleDeath( attacker );

	SpawnItems();
	DropItemsOnDeath();

	if ( actortype == IS_ENEMY || actortype == IS_MONSTER )
	{
		const Weapon* killerWeap = weapon;
		if ( !killerWeap && attacker && attacker->isSubclassOf( Sentient ) )
		{
			Sentient* sAtt = static_cast<Sentient*>( attacker );
			killerWeap = sAtt->GetActiveWeapon( WEAPON_DUAL );
			if ( !killerWeap )
			{
				killerWeap = sAtt->GetActiveWeapon( WEAPON_RIGHT );
			}
			if ( !killerWeap )
			{
				killerWeap = sAtt->GetActiveWeapon( WEAPON_LEFT );
			}
		}
		const float dropPos[3] = { centroid.x, centroid.y, centroid.z };
		hz_sim::TryDropSpecialChargeAmmo( killerWeap, dropPos );
	}

	if ( means_of_death == MOD_GIB )
		{
		Event *event;
		int i;

		if ( blood_model.length() == 0 )
			blood_model = "fx/fx_bspurt.tik";

		if ( max_gibs == 0 )
			max_gibs = 4;

		for( i = 0 ; i < 4 ; i++ )
			{
			event = new Event( EV_Sentient_SpawnBloodyGibs );
			event->AddInteger( max_gibs );
			ProcessEvent( event );
			}

		PostEvent( EV_Remove, 0.0f );
		}

   	//Gotta Make Sure that this guy dies if it's from a falling death
	if ( fallingDeath )
		{
		PostEvent ( EV_Actor_Dead, 0.0f );
		PostEvent ( EV_Remove , 5.0f );
		}
   }

void Actor::SetDieCompletely(	Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_DIE_COMPLETELY, ev->GetBoolean( 1 ) );
	}

void Actor::SetBleedAfterDeath( Event *ev	)
	{
	SetActorFlag( ACTOR_FLAG_BLEED_AFTER_DEATH, ev->GetBoolean( 1 ) );
	}

void Actor::SpawnGib( Event *ev )
	{
	RealSpawnGib( false, ev );
	}

void Actor::SpawnGibAtTag(	Event *ev )
	{
	RealSpawnGib( true, ev );
	}

void Actor::RealSpawnGib( qboolean use_tag, Event *ev	)
	{
	str tag_name;
	Gib *gib;
	Entity *ent = NULL;
	Vector final_gib_offset;
	Vector orig;
	Vector dir;
	int current_arg;
	float final_pitch;
	float vel;
	trace_t trace;
	float time;
	float pitch_change;
	float pitch_vel;
	str attach_tag_name;
	Vector offset;
	str cap_name;
	float width;
	const char *current_arg_str;
	int current_surface;
	const char *current_surface_name;
	qboolean use_blood;
	str blood_name;
	str blood_splat_name;
	str blood_model_name;
	float blood_splat_size;
	Vector gib_mins;
	Vector gib_maxs;
	float m;
	qboolean at_least_one_visible_surface = false;
	int surface_length;
	int tagnum;
	orientation_t orn;
	float raw_offset;
	Vector raw_offset_dir;
	Vector real_tag_pos;
	Vector real_tag_dir;
	Vector real_tag_angles;

	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, true );

	if ( !com_blood->integer )
		return;

	if ( GetActorFlag( ACTOR_FLAG_FADING_OUT ) )
		return;

	if ( ev->NumArgs() < 5 )
		return;

	if ( use_tag )
		{
		attach_tag_name = ev->GetString( 1 );
		raw_offset      = ev->GetFloat( 2 );
		width           = ev->GetFloat( 3 );

		// Get all the tag information

		tagnum = gi.Tag_NumForName( edict->s.modelindex, attach_tag_name.c_str() );

		if ( tagnum == -1 )
			return;

		GetRawTag( tagnum, &orn );
		GetTag( tagnum, &real_tag_pos, &real_tag_dir );

		real_tag_angles = real_tag_dir.toAngles();

		// Determine the final pitch of the gib

		final_pitch = AngleNormalize180( angles[PITCH] - real_tag_angles[PITCH] );

		// Determine the offset of the gib

		raw_offset_dir = orn.axis[0];

		offset = orn.origin;
		offset += raw_offset * raw_offset_dir;
		MatrixTransformVector( offset, orientation, orig );
		orig += origin;
		}
	else
		{
		offset      = ev->GetVector( 1 );
		final_pitch = ev->GetFloat( 2 );
		width       = ev->GetFloat( 3 );

		MatrixTransformVector( offset, orientation, orig );
		orig += origin;
		}

	// Determine the mass

	m = mass;

	if ( m < 50.0f )
		m = 50.0f;
	else if ( m > 250.0f )
		m = 250.0f;

	// Determine which blood spurt & splat to use for the gib

	blood_name       = GetBloodSpurtName();
	blood_splat_name = GetBloodSplatName();
	blood_splat_size = GetBloodSplatSize();

	if ( blood_name.length() && blood_splat_name.length() )
		use_blood = true;
	else
		use_blood = false;

	if ( GetActorFlag( ACTOR_FLAG_BLEED_AFTER_DEATH ) )
		blood_model_name = blood_model;

	// Get the mins and maxs for this gib

	gib_mins = Vector( -width, -width, -width );
	gib_maxs = Vector(  width,  width,  width );

	// Make sure we can spawn in a gib here

	trace = G_Trace( orig, gib_mins, gib_maxs, orig, NULL, MASK_DEADSOLID, false, "spawngib" );

	if ( trace.allsolid || trace.startsolid )
		return;

	// Make sure at least one of the surfaces is not hidden

	for( current_arg = 5 ; current_arg <= ev->NumArgs() ; current_arg++ )
		{
		current_arg_str = ev->GetString( current_arg );

		for( current_surface = 0 ; current_surface < numsurfaces ; current_surface++ )
			{
			current_surface_name = gi.Surface_NumToName( edict->s.modelindex, current_surface );

			surface_length = static_cast<int>( strlen( current_arg_str ) );
			if ( surface_length > 0 && current_arg_str[ surface_length - 1 ] == '*' )
				surface_length--;

			if ( Q_stricmpn( current_surface_name, current_arg_str, surface_length ) == 0 )
				{
				if ( !( edict->s.surfaces[ current_surface ] & MDL_SURFACE_NODRAW ) )
					at_least_one_visible_surface = true;
				}
			}
		}

	if ( !at_least_one_visible_surface )
		return;

	// Determine time till it hits the ground

	vel = 100.0f + G_Random( 200.0f * ( 2.0f - ( ( m - 50.0f ) / 200.0f ) ) );

	time = SpawnGetTime( vel , orig, gib_mins, gib_maxs );

	// Flip final pitch 180 degrees?

	if ( G_Random() > .5f )
		{
		final_pitch += 180.0f;
		final_pitch = AngleNormalize360( final_pitch );
		}

	// Calculate the pitch change and velocity

	pitch_change = AngleNormalize180( final_pitch - angles[PITCH] );
	pitch_vel = pitch_change / time;

	// Spawn in the hidden gib

	gib = new Gib( "", use_blood, blood_name, blood_model_name, blood_splat_name, blood_splat_size, final_pitch );

	gib->setOrigin( orig );

	gib->angles[PITCH] = angles[PITCH];
	gib->angles[ROLL]  = 0;

	if ( use_tag )
		gib->angles[YAW]   = real_tag_angles[YAW];
	else
		gib->angles[YAW]   = angles[YAW];

	gib->setAngles( gib->angles );

	gib->velocity  = Vector( G_CRandom( 150.0f * ( 2.0f - ( ( m - 50.0f ) / 200.0f ) ) ), 
			G_CRandom( 150.0f * ( 2.0f - ( ( m - 50.0f ) / 200.0f ) ) ), vel );
	gib->avelocity = Vector( pitch_vel, G_CRandom( 300.0f ), 0.0f );

	gib->setSize( gib_mins, gib_maxs );

	gib->edict->svflags |= SVF_DEADMONSTER;
	gib->edict->clipmask = MASK_DEADSOLID;

	gib->setSolidType( SOLID_BBOX );
	gib->setContents( CONTENTS_SHOOTABLE_ONLY );
	gib->link();

	// Spawn in the visible gib

	ent = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	ent->setModel( model );

	// Make sure the init stuff in the tiki get processed now

	//ent->ProcessPendingEvents();
	ent->CancelPendingEvents();

	// Make sure no client side commands are processed

	ent->edict->s.eFlags |= EF_DONT_PROCESS_COMMANDS;

	// Set the animation to the current anim & frame of the actor	
	ent->animate->RandomAnimate( animate->AnimName() );
	ent->animate->SetFrame( CurrentFrame() );

	ent->setAngles( angles );
	ent->bind( gib, true );
	ent->gravity = 0;

	final_gib_offset = offset * -1.0f;
	ent->setOrigin( final_gib_offset );

	ent->setMoveType( MOVETYPE_BOUNCE );
	ent->setSolidType( SOLID_NOT );
	ent->showModel();

	// Hide all of the surfaces on the gib

	ent->SurfaceCommand( "all", "+nodraw" );

	cap_name = ev->GetString( 4 );

	// Show the cap surface on the gib and the actor

	if ( cap_name.length() )
		{
		ent->SurfaceCommand( cap_name.c_str(), "-nodraw" );

		SurfaceCommand( cap_name.c_str(), "-nodraw" );
		}

	// Show and hide all of the rest of the necessary surfaces

	for ( current_arg = 5 ; current_arg <= ev->NumArgs() ; current_arg++ )
		{
		current_arg_str = ev->GetString( current_arg );

		surface_length = static_cast<int>( strlen( current_arg_str ) );
		if ( surface_length > 0 && current_arg_str[ surface_length - 1 ] == '*' )
			surface_length--;

		for( current_surface = 0 ; current_surface < numsurfaces ; current_surface++ )
			{
			current_surface_name = gi.Surface_NumToName( edict->s.modelindex, current_surface );

			if ( Q_stricmpn( current_surface_name, current_arg_str, surface_length ) == 0 )
				{
				if ( !( edict->s.surfaces[ current_surface ] & MDL_SURFACE_NODRAW ) )
					{
					// Show this surface on the gib
					ent->SurfaceCommand( current_surface_name, "-nodraw" );

					// Hide this surface on the actor
					SurfaceCommand( current_surface_name, "+nodraw" );
					}
				}
			}
		}

	// Make sure the gibs go away after a while

	if ( GetActorFlag( ACTOR_FLAG_DEATHFADE ) )
		{
		ent->PostEvent( EV_Fade, 10.0f );
		gib->PostEvent( EV_Fade, 10.5f );
		}
	else if ( GetActorFlag( ACTOR_FLAG_DEATHSHRINK ) )
		{
		ent->PostEvent( EV_FadeOut, 10.0f );
		gib->PostEvent( EV_FadeOut, 10.5f );
		}
	else
		{
		ent->PostEvent( EV_Unbind, 10.0f );
		ent->PostEvent( EV_DeathSinkStart, 12.0f );
		gib->PostEvent( EV_Remove, 10.5f );
		}

	// Mark the spawn as being successful

	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, false );

	// Play the severed sound

	ent->Sound( "impact_sever", CHAN_BODY );
	}

void Actor::SpawnNamedGib(	Event *ev )
	{
	str gib_name;
	str tag_name;
	Gib *gib;
	Vector orig;
	float final_pitch;
	float vel;
	trace_t trace;
	float time;
	float pitch_change;
	float pitch_vel;
	float width;
	Vector gib_mins;
	Vector gib_maxs;

	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, true );
   
   /*
	if ( !com_blood->integer )
		return;
   */

	if ( GetActorFlag( ACTOR_FLAG_FADING_OUT ) )
		return;

	// Get all of the parameters

	gib_name      = ev->GetString( 1 );
	tag_name      = ev->GetString( 2 );
	final_pitch   = ev->GetFloat( 3 );
	width         = ev->GetFloat( 4 );

	// Get the tag position

	GetTag( tag_name, &orig );

	// Get the mins and maxs for this gib

	gib_mins = Vector( -width, -width, -width );
	gib_maxs = Vector(  width,  width,  width );

	// Make sure we can spawn in a gib here

	trace = G_Trace( orig, gib_mins, gib_maxs, orig, NULL, MASK_DEADSOLID, false, "spawnnamedgib1" );

	if ( trace.allsolid || trace.startsolid )
		SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, true );

	// Determine time till it hits the ground

	vel = 400.0f + G_Random( 400.0f );

	time = SpawnGetTime( vel , orig, gib_mins, gib_maxs );

	pitch_change = AngleNormalize180( final_pitch - angles[PITCH] );
	pitch_vel    = pitch_change / time;

	// Spawn the gib

	gib = new Gib( gib_name, false, "", "", "", final_pitch );

	gib->setOrigin( orig );
	gib->setAngles( angles );

	gib->velocity  = Vector( G_CRandom( 200.0f ), G_CRandom( 200.0f ), vel );
   gib->avelocity = Vector( pitch_vel, G_CRandom( 300.0f ), 0.0f );

	gib->edict->svflags |= SVF_DEADMONSTER;
	gib->edict->clipmask = MASK_DEADSOLID;

	gib->setSolidType( SOLID_BBOX );
   gib->setContents( CONTENTS_CORPSE );

	// Make sure the gib goes away after a while

	if ( GetActorFlag( ACTOR_FLAG_DEATHFADE ) )
		gib->PostEvent( EV_Fade, 10.0f );
	else if ( GetActorFlag( ACTOR_FLAG_DEATHSHRINK ) )
		gib->PostEvent( EV_FadeOut, 10.0f );
	else
		gib->PostEvent( EV_DeathSinkStart, 10.0f );

	// Mark the spawn as being successful

	SetActorFlag( ACTOR_FLAG_SPAWN_FAILED, false );
	}

float Actor::SpawnGetTime( float vel, const Vector &orig, const Vector &gib_mins, const Vector &gib_maxs )
	{
	float grav;
	Vector end_pos;
	Vector dir;
	float time;
	float other;
	trace_t trace;
	float dist;

	grav = -sv_currentGravity->value;

	end_pos = orig;
	end_pos[2] = -10000.0f;

	trace = G_Trace( orig, gib_mins, gib_maxs, end_pos, NULL, MASK_DEADSOLID, false, "SpawnGetTime" );

	end_pos = trace.endpos;

	dir = end_pos - orig;
	dist = dir.length();

	time = ( ( grav / -20.0f ) - vel ) / grav;

	other = sqrt( ( grav / 20.0f + vel ) * ( grav / 20.0f + vel ) - ( 2.0f * grav * dist ) );

	time = time - ( other / grav );

	return time;
	}

void Actor::SpawnBlood(	Event *ev )
	{
	str blood_name;
	str tag_name;
	qboolean use_last_result = false;
	Event *attach_event;

	if ( !com_blood->integer )
		return;

	blood_name = ev->GetString( 1 );
	tag_name   = ev->GetString( 2 );

	// See if we care about the last spawn working or not

	if ( ev->NumArgs() > 2 )
		use_last_result = ev->GetBoolean( 3 );

	if ( use_last_result && GetActorFlag( ACTOR_FLAG_SPAWN_FAILED ) )
		return;

	// Spawn the blood

	attach_event = (Event *)new Event( EV_AttachModel );

	attach_event->AddString( blood_name );
	attach_event->AddString( tag_name );
	attach_event->AddInteger( 1 );
	attach_event->AddString( "" );
	attach_event->AddInteger( 0 );
	attach_event->AddInteger( 5 );
	PostEvent( attach_event, 0.0f );
	}

void Actor::RemoveUselessBody( Event * )
   {

   PostEvent( EV_FadeOut, 5.0f );
   }

void Actor::DeathFadeEvent( Event * )
	{
	SetActorFlag( ACTOR_FLAG_DEATHFADE, true );
	}

void Actor::setDeathEffect( Event *ev )
{
	_deathEffect = ev->GetString( 1 );
}

void Actor::DeathShrinkEvent(	Event * )
	{
	SetActorFlag( ACTOR_FLAG_DEATHSHRINK, true );
	}

void Actor::DeathSinkEvent( Event * )
	{
	SetActorFlag( ACTOR_FLAG_DEATHSINK, true );
	}

void Actor::StaySolidEvent( Event * )
	{
	SetActorFlag( ACTOR_FLAG_STAYSOLID, true );
	}

void Actor::Suicide( Event *ev )
	{
	Event *event;
	qboolean use_last_mod;

	health = 0;

	if ( ev->NumArgs() > 0 )
		use_last_mod = ev->GetBoolean( 1 );
	else
		use_last_mod = false;

	if ( !use_last_mod )
		means_of_death = MOD_SUICIDE;

	event = new Event( EV_Killed );
	event->AddEntity( this );
	event->AddInteger( 0 );
	event->AddEntity( this );
	event->AddInteger( MOD_SUICIDE );
	ProcessEvent( event );
	}

void Actor::SetDeathSize( Event *ev	)
	{
   Vector death_min;
	Vector death_max;
	trace_t trace;

	death_min = ev->GetVector( 1 );
	death_max = ev->GetVector( 2 );

	// Make sure actor will not be stuck if we change the bounding box

	trace = G_Trace( origin, death_min, death_max, origin, this, edict->clipmask, false, "Actor::SetDeathSize" );

	if ( !trace.startsolid )
		{
		setSize( death_min, death_max );
		return;
		}

	// Try again, calculate a smaller death bounding box

	death_min = (death_min + mins) * .5f;
	death_max = (death_max + maxs) * .5f;

	trace = G_Trace( origin, death_min, death_max, origin, this, edict->clipmask, false, "Actor::SetDeathSize2" );

	if ( !trace.startsolid )
		setSize( death_min, death_max );
	}

void Actor::FadeEvent( Event *	)
	{
	SetActorFlag( ACTOR_FLAG_FADING_OUT, true );

	if ( GetActorFlag( ACTOR_FLAG_DEATHFADE ) )
		{
		ProcessEvent( EV_ForceAlpha );
		ProcessEvent( EV_Fade );
		}
	else if ( GetActorFlag( ACTOR_FLAG_DEATHSHRINK ) )
      ProcessEvent( EV_FadeOut );
	else if ( GetActorFlag( ACTOR_FLAG_DEATHSINK ) )
		ProcessEvent( EV_DeathSinkStart );
	else if ( _deathEffect.length() > 0 )
	{
		Event *newEvent;

		newEvent = new Event( EV_DisplayEffect );
		newEvent->AddString( _deathEffect );
		ProcessEvent( newEvent );

		PostEvent( EV_Remove, 5.0f );
	}
	else
		SetActorFlag( ACTOR_FLAG_FADING_OUT, false );
	}

void Actor::SetDeathKnockbackValues(Event *ev)
{
	deathKnockbackVerticalValue = ev->GetFloat( 1 );
	deathKnockbackHorizontalValue = ev->GetFloat( 2 );
}

//***********************************************************************************************
//
// Finishing functions
//
//***********************************************************************************************

qboolean Actor::CanBeFinished( void	)
	{
	// See if actor can be finished by any means of death

	if ( can_be_finsihed_by_mods.NumObjects() > 0 )
		return true;
	else
		return false;
	}

qboolean Actor::CanBeFinishedBy(	int meansofdeath )
	{
	int number_of_mods;
	int i;

	// Make sure in limbo

	if ( !InLimbo() )
		return false;

	// Make sure can be finished by this means of death

	number_of_mods = can_be_finsihed_by_mods.NumObjects();

	for( i = 1 ; i <= number_of_mods ; i++ )
		{
		if ( meansofdeath == can_be_finsihed_by_mods.ObjectAt( i ) )
			return true;
		}

	return false;
	}

void Actor::SetCanBeFinishedBy( Event *ev	)
	{
	str mod_string;
	int new_mod;
	int number_of_mods;
	int i;

	number_of_mods = ev->NumArgs();

	for ( i = 1 ; i <= number_of_mods ; i++ )
		{
		mod_string = ev->GetString( i );

		new_mod = MOD_NameToNum( mod_string );

		if ( new_mod != -1 )
			can_be_finsihed_by_mods.AddObject( new_mod );
		}
	}

void Actor::Finish( int meansofdeath )
	{
	// Make sure we can be finsihed by this means of death

	if ( CanBeFinishedBy( meansofdeath ) )
		{
		// Save that the actor is being finished

		SetActorFlag( ACTOR_FLAG_FINISHED, true );

		// Kill the actor

		ProcessEvent( EV_Actor_Suicide );

		// Make sure the correct means of death is set

		means_of_death = meansofdeath;
		}
	else
		{
		gi.WDPrintf( "Actor can't be finished by %d means of death\n", meansofdeath );
		}
	}

void Actor::StartLimbo( void )
	{
	State	*temp_state;
	qboolean found_state;

	// Make sure we have a little bit of health

	health = 1;

	// Go to the limbo state

	found_state = false;

	if ( statemap )
		{
		temp_state = statemap->FindState( "LIMBO" );

		if ( temp_state )
			{
			currentState = temp_state;
			InitState();
			found_state = true;
			SetActorFlag( ACTOR_FLAG_IN_LIMBO, true );
			}
		}

	if ( !found_state )
		{
		// Didn't find a limbo state so just die

		ProcessEvent( EV_Actor_Suicide );
		}
	}

qboolean Actor::InLimbo( void	)
	{
	return GetActorFlag( ACTOR_FLAG_IN_LIMBO );
	}
