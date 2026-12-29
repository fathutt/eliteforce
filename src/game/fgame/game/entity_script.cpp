/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from entity.cpp (Entity scripting variables, triggers, morphing and useData)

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

Entity * Entity::FindEntityByName( const str &entityName )
{
	for ( int i = 0; i < MAX_GENTITIES; i++ )
	{
		if ( g_entities[i].inuse && g_entities[i].entity && ( entityName == g_entities[ i ].entname ) )
		{
			return g_entities[i].entity;
		}
	}
	
	return NULL;
}

void Entity::ProcessInitCommands
	(
	int index,
   qboolean cache
	)

	{
   tiki_cmd_t cmds;

   if ( LoadingSavegame && !cache )
      {
      // Don't process init commands when loading a savegame since
      // it will cause items to be added to inventories unnecessarily.
      // All variables affected by the init commands will be set
      // by the unarchive functions.
      //
      // we do want to process the cache commands though regardless
      return;
      }

   if ( gi.InitCommands( index, &cmds ) )
      {
      int i, j, savedindex;
   	Event		*event;

      // because the model has not necessarily been spawned yet, we need to set
      // this entity to have this index so that precaches go where they are supposed
      // to, this should have no bad effects, since we are only doing it in the
      // cache phase of spawning
      if ( index != edict->s.modelindex )
         {
         savedindex = edict->s.modelindex;
         edict->s.modelindex = index;
         }
      else
         {
         savedindex = -1;
         }
      for( i = 0; i < cmds.num_cmds; i++ )
         {
      	event = new Event( cmds.cmds[ i ].args[ 0 ] );
         if ( !cache || ( event->GetFlags() & EV_CACHE ) )
            {
            for( j = 1; j < cmds.cmds[ i ].num_args; j++ )
               {
      		   event->AddToken( cmds.cmds[ i ].args[ j ] );
               }
            ProcessEvent( event );
            }
         else
            {
            delete event;
            }
         }
      // restore the modelindex, see above
      if ( savedindex != -1 )
         {
         edict->s.modelindex = savedindex;
         }
      }
	}

void Entity::TriggerEvent
	(
	Event *ev
	)

	{
	const char	*name;
	Event		   *event;
	Entity	   *ent;
   TargetList  *tlist;
   int         i;
   int         num;

	name = ev->GetString( 1 );

	if ( !name )
		return;

	// Check for object commands
	if ( name[ 0 ] == '$' )
		{
      tlist = world->GetTargetList( str( name + 1 ) );
      num = tlist->list.NumObjects();
      for ( i = 1; i <= num; i++ )
         {
         ent = tlist->list.ObjectAt( i );

		   assert( ent );

         event = new Event( EV_Activate );
			event->SetSource( ev->GetSource() );
			event->SetThread( ev->GetThread() );
			event->SetLineNumber( ev->GetLineNumber() );
         event->AddEntity( this );
		   ent->ProcessEvent( event );
         }
      }
	else if ( name[ 0 ] == '*' )   // Check for entnum commands
      {
		if ( !IsNumeric( &name[ 1 ] ) )
			{
			ev->Error( "Expecting numeric value for * command, but found '%s'\n", &name[ 1 ] );
			}
		else
         {
         ent = G_GetEntity( atoi( &name[ 1 ] ) );
         if ( ent )
            {
            event = new Event( EV_Activate );
			   event->SetSource( ev->GetSource() );
			   event->SetThread( ev->GetThread() );
			   event->SetLineNumber( ev->GetLineNumber() );
            event->AddEntity( this );
            ent->ProcessEvent( event );
            }
         else
            {
            ev->Error( "Entity not found for * command\n" );
            }
         }
      return;
      }
	else
		{
		ev->Error( "Invalid entity reference '%s'.\n", name );
		}
	}


void Entity::RegisterAlias
	(
	Event *ev
	)

	{
	char parameters[100];
	int i;

	// Get the parameters for this alias command

	parameters[0] = 0;

	for( i = 3 ; i <= ev->NumArgs() ; i++ )
	{
		Q_strcat( parameters, sizeof( parameters ), ev->GetString( i ) );
		Q_strcat( parameters, sizeof( parameters ), " " );
	}

   gi.Alias_Add( edict->s.modelindex, ev->GetString( 1 ), ev->GetString( 2 ),  parameters );
	}

void Entity::Cache
	(
	Event *ev
	)

	{
   CacheResource( ev->GetString( 1 ), this );
   }

void Entity::RegisterAliasAndCache
	(
	Event *ev
	)

	{
	RegisterAlias(ev);

   CacheResource( ev->GetString( 2 ), this );
	}

void Entity::BroadcastSound
	(
	float rad,
	int soundType	//Defaults to SOUNDTYPE_GENERAL
	)

	{
	if ( !( this->flags & FL_NOTARGET ) )
		{
      G_BroadcastSound( this, centroid, rad, soundType );
      }
	}

void Entity::BroadcastSound
	(
	Event *ev
	)

	{
   float rad		  = SOUND_RADIUS;
	int soundTypeIdx = SOUNDTYPE_GENERAL;
	str soundTypeStr = "";
		
	if ( !( this->flags & FL_NOTARGET ) )
		{
		
		if (ev->NumArgs() > 0 )	//<-- At least 1 Parameter
			{
			rad = ev->GetFloat( 1 );

			if(ev->NumArgs() > 1 )	//<-- At least 2 Parameters
				{
				soundTypeStr = ev->GetString( 2 );			
				soundTypeIdx = Soundtype_string_to_int( soundTypeStr );	
				}
			}
		
		if (soundTypeIdx == SOUNDTYPE_FOOTSTEPS_RUN || soundTypeIdx == SOUNDTYPE_FOOTSTEPS_WALK )
			rad = ModifyFootstepSoundRadius( rad , soundTypeIdx );


		BroadcastSound( rad, soundTypeIdx );
      }
	}


void Entity::SurfaceCommand
	(
   const char * surf_name,
   const char * token
	)

	{
	const char * current_surface_name;
   int surface_num;
   int mask;
   int action;
   qboolean do_all = false;
	qboolean mult = false;


	const size_t surf_len = surf_name ? strlen( surf_name ) : 0;
	if ( surf_len > 0 && surf_name[ surf_len - 1 ] == '*' )
		{
		mult = true;
		surface_num = 0;
		}
	else if ( str( surf_name ) != str( "all" ) )
      {
      surface_num = gi.Surface_NameToNum( edict->s.modelindex, surf_name );

      if (surface_num < 0)
         {
		   warning( "SurfaceCommand", "group %s not found for entity %s (%d), model %s.\n", surf_name, targetname.c_str(), entnum, model.c_str() );
         return;
         }
      }
   else
      {
      surface_num = 0;
      do_all = true;
      }

   action = 0;
   switch( token[0] )
      {
      case '+':
         action = FLAG_ADD;
         token++;
         break;
      case '-':
         action = FLAG_CLEAR;
         token++;
         break;
      default:
         warning( "Entity::SurfaceModelEvent", "First character is not '+' or '-', assuming '+' for entity %s (%d), model %s\n", targetname.c_str(), entnum, model.c_str() );
         action = FLAG_ADD;
         break;
      }
   //
   // WARNING: please change the Event decleration,
   // to match this function, if flags are added or
   // deleted the event must be updated.
   //
   if (!stricmp( token, "skin1"))
      {
      mask = MDL_SURFACE_SKINOFFSET_BIT0;
      }
   else if (!strcmpi (token, "skin2"))
      {
      mask = MDL_SURFACE_SKINOFFSET_BIT1;
      }
   else if (!strcmpi (token, "nodraw"))
      {
      mask = MDL_SURFACE_NODRAW;
      }
   else if (!strcmpi (token, "crossfade"))
      {
      mask = MDL_SURFACE_CROSSFADE_SKINS;
      }
   else
      {
      mask = 0;
      warning( "SurfaceCommand", "Unknown token %s. for entity %s (%d), model %s", token, targetname.c_str(), entnum, model.c_str() );
      action = FLAG_IGNORE;
      }
   for( ; surface_num < numsurfaces ; surface_num++ )
      {
		if ( mult )
			{
			current_surface_name = gi.Surface_NumToName( edict->s.modelindex, surface_num );

			if ( Q_stricmpn( current_surface_name, surf_name, static_cast<int>( surf_len - 1 ) ) != 0 )
				continue;
			}

      switch (action)
         {
         case FLAG_ADD:
            edict->s.surfaces[ surface_num ] |= mask;
            break;
         case FLAG_CLEAR:
            edict->s.surfaces[ surface_num ] &= ~mask;
            break;
         case FLAG_IGNORE:
            break;
         }

      if ( !do_all && !mult )
         break;
      }
	}

void Entity::Censor
	(
	Event *
	)

	{
   Vector delta;
   float oldsize;
   float newsize;

   if ( com_blood->integer )
      return;

   oldsize = size.length();
	setSolidType( SOLID_NOT );
   setModel( "censored.tik" );
   gi.CalculateBounds( edict->s.modelindex, 1.0f, mins, maxs );
   delta = maxs - mins;
   newsize = delta.length();
   edict->s.scale = oldsize / newsize;
   mins *= edict->s.scale;
   maxs *= edict->s.scale;
   setSize( mins, maxs );
   setOrigin();
	}

void Entity::AddToSoundManager
	(
	Event *
	)

	{
   SoundMan.AddEntity( this );
	}

void Entity::LookAtMe
	(
	Event *ev
	)
	{
	if ( ev->NumArgs() > 0 )
		look_at_me = ev->GetBoolean( 1 );
	else
		look_at_me = true;
	}

void Entity::ProjectilesCanStickToMe( Event *ev )
{
	projectilesCanStickToMe = ev->GetBoolean( 1 );
}

void Entity::SetObjectProgram
   (
	Event *ev
	)
	{
	ObjectProgram = new Program;
	
	if ( !ObjectProgram )
		return;

	ObjectProgram->Load( ev->GetString( 1 )  );


	//CThread *gamescript = 0;

	//gamescript = Director.CreateThread( "obj_main" , ObjectProgram );
	//gamescript->DelayedStart( 0 );

	}

void Entity::SetWatchOffset( Event *ev )
{
	watch_offset = ev->GetVector( 1 );
}


void Entity::ExecuteProgram
   (
	Event *ev
	)
	{
	float exeTime = 0;
	
	if ( !ObjectProgram )
		return;

	if ( ev->NumArgs() > 0 )
		exeTime = ev->GetFloat( 1 );

	CThread *gamescript = 0;
	gamescript = Director.CreateThread( "obj_main" , ObjectProgram );
	gamescript->DelayedStart( exeTime );
	}

// MorphInfo interface

void Entity::MorphEvent
	(
	Event *ev
	)
	{
	str	morph_target_name;
	int	morph_index;
	float	final_percent = 100;
	float	morph_time = 0.5;
	qboolean return_to_zero = false;
	int i;
	qboolean override = true;
	int morph_channel = MORPH_CHAN_NONE;
	qboolean channel_being_used;
	qboolean override_all = false;
	qboolean matching_channel;
	qboolean unmorph = false;

	// Get parms

	morph_target_name = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		final_percent = ev->GetFloat( 2 );
	if ( ev->NumArgs() > 2 )
		morph_time = ev->GetFloat( 3 );
	if ( ev->NumArgs() > 3 )
		return_to_zero = ev->GetBoolean( 4 );
	if ( ev->NumArgs() > 4 )
		override = ev->GetBoolean( 5 );
	if ( ev->NumArgs() > 5 )
		morph_channel = ev->GetInteger( 6 );

	// See if this is an expression

	if ( strnicmp( morph_target_name.c_str(), "exp_", 4 ) == 0 )
		{
		// Process this expression

		dtikimorphtarget_t *morph_targets;
		Event *new_event;
		const char *morph_name;
		int number_of_morph_targets;

		morph_targets = gi.GetExpression( edict->s.modelindex, morph_target_name.c_str(), &number_of_morph_targets );

		if ( morph_targets )
			{
			for ( i = 0 ; i < number_of_morph_targets ; i++ )
				{
				morph_name = gi.Morph_NameForNum( edict->s.modelindex, morph_targets[ i ].morph_index );

				if ( morph_name )
					{
					new_event = new Event( EV_Morph );
					new_event->AddString( morph_name );
					new_event->AddFloat( morph_targets[ i ].percent );
					new_event->AddFloat( morph_time );
					new_event->AddInteger( return_to_zero );
					new_event->AddInteger( override );
					new_event->AddInteger( morph_channel );
					ProcessEvent( new_event );
					}
				}

			return;
			}
		}

	// Find this morph target

	morph_index = gi.Morph_NumForName( edict->s.modelindex, morph_target_name.c_str() );

	// Check unmorphing stuff

	if ( ( stricmp( morph_target_name.c_str(), "morph_base" ) == 0 ) || 
		  ( stricmp( morph_target_name.c_str(), "morph_mouth_base" ) == 0 ) || 
		  ( stricmp( morph_target_name.c_str(), "morph_brows_base" ) == 0 ) || 
		  ( stricmp( morph_target_name.c_str(), "morph_eyes_base" ) == 0 ) )
		unmorph = true;

	if ( morph_index == -1 && !unmorph )
		return;

	if ( morph_channel == MORPH_CHAN_NONE )
		morph_channel = GetMorphChannel( morph_target_name.c_str() );

	// Make sure we have a morph controller block

	if ( !morph_info )
		morph_info = CreateMorphInfo();

	// Deal with current morphs

	channel_being_used = false;

	if ( unmorph && ( morph_channel == MORPH_CHAN_NONE ) )
		override_all = true;

	for( i = 0 ; i < NUM_MORPH_CONTROLLERS ; i++ )
		{
		if ( morph_info->controllers[ i ].index != -1 )
			{
			// See if this is a matching channel

			if ( MorphChannelMatches( morph_channel, morph_info->controllers[ i ].channel ) )
				matching_channel = true;
			else 
				matching_channel = false;

			if ( override_all || ( matching_channel && override ) )
				{
				if ( morph_info->controllers[ i ].final_percent != 0 )
				{
					// Override this morph

					morph_info->controllers[ i ].speed = ( morph_info->controllers[ i ].current_percent * FRAMETIME ) / morph_time;
					morph_info->controllers[ i ].final_percent = 0;

					StartMorphController();
				}
				}
			else if ( matching_channel )
				{
				channel_being_used = true;
				}
			}
		}

	// If just unmorphing stuff, stop here

	if ( unmorph )
		return;

	// If not overriding and the channel is already being used, stop here

	if ( !override && channel_being_used )
		return;

	// Find a free morph controller & add this morph

	for( i = 0 ; i < NUM_MORPH_CONTROLLERS ; i++ )
		{
		if ( morph_info->controllers[ i ].index == -1 )
			{
			morph_info->controllers[ i ].index           = morph_index;
			morph_info->controllers[ i ].current_percent = 0;
			morph_info->controllers[ i ].final_percent   = final_percent;
			morph_info->controllers[ i ].speed           = (final_percent * FRAMETIME ) / morph_time;
			morph_info->controllers[ i ].return_to_zero  = return_to_zero;
			morph_info->controllers[ i ].channel         = morph_channel;

			StartMorphController();

			break;
			}
		}
	}

void Entity::UnmorphEvent
	(
	Event *ev
	)
	{
	str	morph_target_name;
	int	morph_index;
	int	i;
	float morph_time = 0.5;

	morph_target_name = ev->GetString( 1 );

	if ( ev->NumArgs() > 2 )
		morph_time = ev->GetFloat( 3 );

	// See if this is an expression

	if ( strnicmp( morph_target_name.c_str(), "exp_", 4 ) == 0 )
		{
		// Process this expression

		dtikimorphtarget_t *morph_targets;
		Event *new_event;
		const char *morph_name;
		int number_of_morph_targets;

		morph_targets = gi.GetExpression( edict->s.modelindex, morph_target_name.c_str(), &number_of_morph_targets );

		if ( morph_targets )
			{
			for ( i = 0 ; i < number_of_morph_targets ; i++ )
				{
				morph_name = gi.Morph_NameForNum( edict->s.modelindex, morph_targets[ i ].morph_index );

				if ( morph_name )
					{
					new_event = new Event( EV_Unmorph );
					new_event->AddString( morph_name );
					new_event->AddFloat( morph_time );
					ProcessEvent( new_event );
					}
				}

			return;
			}
		}

	morph_index = gi.Morph_NumForName( edict->s.modelindex, morph_target_name.c_str() );

	if ( morph_index == -1 || !morph_info )
		return;

	// Find this morph controller

	for( i = 0 ; i < NUM_MORPH_CONTROLLERS ; i++ )
		{
		if ( ( morph_info->controllers[ i ].index == morph_index ) && ( morph_info->controllers[ i ].final_percent != 0 ) )
			{
			morph_info->controllers[ i ].speed = (morph_info->controllers[ i ].final_percent * FRAMETIME ) / morph_time;
			morph_info->controllers[ i ].final_percent = 0.0f;

			StartMorphController();

			break;
			}
		}
	}

void Entity::MorphControl
	(
	Event *
	)
	{
	int i;
	qboolean process_next_frame = false;
	morph_t *controller;

	for( i = 0 ; i < NUM_MORPH_CONTROLLERS ; i++ )
		{
		controller = &morph_info->controllers[ i ];

		if ( controller->index != -1 )
			{
			// Lerp the morph percent

			if ( controller->current_percent != controller->final_percent )
				{
				if ( controller->current_percent < controller->final_percent )
					{
					controller->current_percent += controller->speed;

					if ( controller->current_percent > controller->final_percent )
						controller->current_percent = controller->final_percent;
					}
				else
					{
					controller->current_percent -= controller->speed;

					if ( controller->current_percent < controller->final_percent )
						controller->current_percent = controller->final_percent;
					}
				}

			if ( controller->current_percent == 0.0f )
				{
				controller->index = -1;
				controller->current_percent = 0.0f;
				}

			// Return to zero if necessary

			if ( controller->current_percent == controller->final_percent && controller->return_to_zero )
				controller->final_percent = 0.0f;

			if ( controller->current_percent != controller->final_percent )
				process_next_frame = true;
			}

		// Copy to edict

		edict->s.morph_controllers[ i ].index   = controller->index;
		edict->s.morph_controllers[ i ].percent = controller->current_percent / 100.0f;
		}

	if ( process_next_frame )
		PostEvent( EV_MorphControl, FRAMETIME );
	else
		morph_info->controller_on = false;
	}

int Entity::GetMorphChannel
	(
	const char *morph_name
	)
	{
	int morph_channel;

	if ( stricmp( morph_name, "morph_a-i" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_c-t" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_e" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_f-v" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_l-th" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_m-b-p" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_o" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_q-w" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_u" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_frown" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_sneer-l" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_sneer-r" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;
	else if ( stricmp( morph_name, "morph_mouth_base" ) == 0 )
		morph_channel = MORPH_CHAN_MOUTH;

	else if ( stricmp( morph_name, "morph_brows-up" ) == 0 )
		morph_channel = MORPH_CHAN_BROW;
	else if ( stricmp( morph_name, "morph_brows_base" ) == 0 )
		morph_channel = MORPH_CHAN_BROW;

	else if ( stricmp( morph_name, "morph_brow-ldn" ) == 0 )
		morph_channel = MORPH_CHAN_LEFT_BROW;

	else if ( stricmp( morph_name, "morph_brow-rdn" ) == 0 )
		morph_channel = MORPH_CHAN_RIGHT_BROW;

	else if ( stricmp( morph_name, "morph_lid-lshut" ) == 0 )
		morph_channel = MORPH_CHAN_LEFT_LID;

	else if ( stricmp( morph_name, "morph_lid-rshut" ) == 0 )
		morph_channel = MORPH_CHAN_RIGHT_LID;

	else if ( stricmp( morph_name, "morph_eyeshut" ) == 0 )
		morph_channel = MORPH_CHAN_EYES;
	else if ( stricmp( morph_name, "morph_eyes_base" ) == 0 )
		morph_channel = MORPH_CHAN_EYES;

	else 
		morph_channel = MORPH_CHAN_NONE;

	return morph_channel;
	}

void Entity::StartMorphController
	(
	void
	)
	{
	if ( !morph_info->controller_on )
		{
		morph_info->controller_on = true;
		CancelEventsOfType( EV_MorphControl );
		PostEvent( EV_MorphControl, FRAMETIME );
		}
	}


void Entity::SetAnimOnAttachedModel
   (
	const str &AnimName,
	const str &TagName
	)

	{
	int tag_num = gi.Tag_NumForName( this->edict->s.modelindex , TagName.c_str() );

	if ( bind_info )
		{
		Entity *attachment = 0;

		for ( int i = 0; i < MAX_MODEL_CHILDREN; i++ )
			{
			
			//Check for valid entities
         if( bind_info->children[i] == ENTITYNUM_NONE )
				continue;

			attachment = ( Entity * )G_GetEntity( bind_info->children[i] );
			
			if ( attachment->edict->s.tag_num == tag_num )
				{
				if ( !attachment->animate )
					{
					attachment->animate = new Animate;
					}
				
				int anim_num = gi.Anim_Random ( attachment->edict->s.modelindex, AnimName.c_str() );
				if ( anim_num != -1 )
					{
					attachment->animate->NewAnim( anim_num );
					}
				}
			}
		}
	}

void Entity::SetAnimOnAttachedModel
   (
	Event *ev
	)
	{
	str attachmentAnim = ev->GetString( 1 );
	str TagName = ev->GetString( 2 );

	SetAnimOnAttachedModel( attachmentAnim , TagName );	
	}


void Entity::SetCinematicAnim
	(
	const str &AnimName
	)
	{
	if (!animate)
		{
		animate = new Animate( this );
		}
				
	int anim_num = gi.Anim_Random ( edict->s.modelindex, AnimName.c_str() );
	if ( anim_num != -1 )
		{
		animate->NewAnim( anim_num );
		animate->SetAnimDoneEvent( new Event (EV_CinematicAnimDone) );
		}

	gravity = 0.0f;
	edict->contents = CONTENTS_SETCLIP ;
	edict->clipmask = MASK_SETCLIP ;
	}


void Entity::SetCinematicAnim
   (
	Event *ev
	)
	{
	str animName = ev->GetString( 1 );
	SetCinematicAnim( animName);	
	}


void Entity::CinematicAnimDone
	( 
	void 
	)
	{
	gravity = 1.0f ;
	edict->contents &= ~CONTENTS_SETCLIP ;
	edict->clipmask = MASK_SOLID ;
	}

void Entity::CinematicAnimDone
	(
	Event *
	)
	{
	CinematicAnimDone();
	}

qboolean Entity::MorphChannelMatches
	(
	int morph_channel1,
	int morph_channel2
	)
	{
	// Nothing matches with non

	if ( morph_channel1 == MORPH_CHAN_NONE )
		return false;

	// See if they match exactly
		
	if ( morph_channel1 == morph_channel2  )
		return true;

	// Check special cases

	if ( ( morph_channel1 == MORPH_CHAN_BROW ) && ( ( morph_channel2 == MORPH_CHAN_LEFT_BROW ) || ( morph_channel2 == MORPH_CHAN_RIGHT_BROW ) ) )
		return true;

	if ( ( morph_channel2 == MORPH_CHAN_BROW ) && ( ( morph_channel1 == MORPH_CHAN_LEFT_BROW ) || ( morph_channel1 == MORPH_CHAN_RIGHT_BROW ) ) )
		return true;

	if ( ( morph_channel1 == MORPH_CHAN_EYES ) && ( ( morph_channel2 == MORPH_CHAN_LEFT_LID ) || ( morph_channel2 == MORPH_CHAN_RIGHT_LID ) ) )
		return true;

	if ( ( morph_channel2 == MORPH_CHAN_EYES ) && ( ( morph_channel1 == MORPH_CHAN_LEFT_LID ) || ( morph_channel1 == MORPH_CHAN_RIGHT_LID ) ) )
		return true;

	return false;
	}

MorphInfo *CreateMorphInfo( void )
	{
	MorphInfo *new_morph_info;

	new_morph_info = new MorphInfo;

	if ( !new_morph_info )
		gi.Error( ERR_DROP, "Couldn't alloc MorphInfo" );

	return new_morph_info;
	}

void Entity::SetFloatVar
	(
   Event *ev
	)

	{
	str var_name;
	float value;

	var_name = ev->GetString( 1 );
	value    = ev->GetFloat( 2 );

	entityVars.SetVariable( var_name, value );
	}

void Entity::SetVectorVar
	(
   Event *ev
	)

	{
	str var_name;
	Vector value;

	var_name = ev->GetString( 1 );
	value    = ev->GetVector( 2 );

	entityVars.SetVariable( var_name, value );
	}

void Entity::SetStringVar
	(
   Event *ev
	)

	{
	str var_name;
	str value;

	var_name = ev->GetString( 1 );
	value    = ev->GetString( 2 );

	entityVars.SetVariable( var_name, value );
	}

void Entity::doesVarExist( Event *ev )
{
	ScriptVariable *var = NULL;


	var = entityVars.GetVariable( ev->GetString( 1 ) );

	if ( var )
		ev->ReturnFloat( 1.0f );
	else
		ev->ReturnFloat( 0.0f );
}

void Entity::GetFloatVar
	(
   Event *ev
	)

	{
	str var_name;
	ScriptVariable *var = NULL;

	var_name = ev->GetString( 1 );

	var = entityVars.GetVariable( var_name );

	if ( var )
		ev->ReturnFloat( var->floatValue() );
	else
		{
		gi.WDPrintf( "%s variable not found\n", var_name.c_str() );
		ev->ReturnFloat( 0.0f );
		}
	}

void Entity::RemoveVariable( Event* ev )
{
	str var_name;
	if( ev->NumArgs() > 0 )	
	{
		var_name = ev->GetString( 1 );
		if( var_name.length() > 0 ) 
		{
			entityVars.RemoveVariable( var_name );
		}
	}
}

void Entity::GetVectorVar
	(
   Event *ev
	)

	{
	str var_name;
	ScriptVariable *var = NULL;

	var_name = ev->GetString( 1 );

	var = entityVars.GetVariable( var_name );

	if ( var )
		ev->ReturnVector( var->vectorValue() );
	else
		{
		gi.WDPrintf( "%s variable not found\n", var_name.c_str() );
		ev->ReturnVector( Vector(0, 0, 0) );
		}
	}

void Entity::GetStringVar
	(
   Event *ev
	)

	{
	str var_name;
	ScriptVariable *var = NULL;

	var_name = ev->GetString( 1 );

	var = entityVars.GetVariable( var_name );

	if ( var )
		ev->ReturnString( var->stringValue() );
	else
		{
		gi.WDPrintf( "%s variable not found\n", var_name.c_str() );
		ev->ReturnString( "" );
		}
	}

void Entity::SetUserVar1
	(
   Event *ev
	)

	{
	entityVars.SetVariable( "uservar1", ev->GetString( 1 ) );
	}

void Entity::SetUserVar2
	(
   Event *ev
	)

	{
	entityVars.SetVariable( "uservar2", ev->GetString( 1 ) );
	}

void Entity::SetUserVar3
	(
   Event *ev
	)

	{
	entityVars.SetVariable( "uservar3", ev->GetString( 1 ) );
	}

void Entity::SetUserVar4
	(
   Event *ev
	)

	{
	entityVars.SetVariable( "uservar4", ev->GetString( 1 ) );
	}

Vector Entity::GetClosestCorner( const Vector &position )
   {
   Vector corner;  

   Vector closestCorner;
   Vector compare;
   float distance;
   float length;

   distance = 999999999.9f;

   for ( int i = 0 ; i < 4 ; i++ )
      {
      // corner's based on a top down view of the bounding box -- I am returning
      // the vector for the corner on a plane with the origin only.
      switch ( i )
         {
         // Upper Left
         case 0:
            corner.x = origin.x + mins.x;
            corner.y = origin.y + maxs.y;
            corner.z = origin.z;
         break;

         // Upper Right
         case 1:
            corner.x = origin.x + maxs.x;
            corner.y = origin.y + maxs.y;
            corner.z = origin.z;
         break;

         // Lower Left
         case 2:
            corner.x = origin.x + mins.x;
            corner.y = origin.y + mins.y;
            corner.z = origin.z;
         break;

         case 3:
            corner.x = origin.x + maxs.x;
            corner.y = origin.y + mins.y;
            corner.z = origin.z;
         break;
         }

      compare = corner - position;
      length = compare.length();

      if ( length < distance )
         {
         closestCorner = corner;
         distance = length;
         }
      }

   return closestCorner;
   
   }

//----------------------------------------------------------------
// Name:			affectingViewMode
// Class:			Entity
//
// Description:		Adds a new viewmode  to the entities applicable viewmodes
//
// Parameters:		Event *ev								- event (name of the view mode)
//
// Returns:			None
//----------------------------------------------------------------

void Entity::affectingViewMode( Event *ev )
	{
	addAffectingViewModes( gi.GetViewModeMask( ev->GetString( 1 ) ) );
	}

//----------------------------------------------------------------
// Name:			addAffectingViewMode
// Class:			Entity
//
// Description:		Adds the specified viewmode bits to the entities applicable viewmodes
//
// Parameters:		unsigned int mask						- the bit mask of the relevant viewmodes
//
// Returns:			None
//----------------------------------------------------------------

void Entity::addAffectingViewModes( unsigned int mask )
{
	_affectingViewModes |= mask;
	edict->s.affectingViewModes = _affectingViewModes;
}

void Entity::removeAffectingViewModes( unsigned int mask )
{
	_affectingViewModes &= ~mask;
	edict->s.affectingViewModes = _affectingViewModes;
}


//--------------------------------------------------------------
// Name:		SetGroupID()
// Class:		Entity
//
// Description:	Grabs the ID from the event, and sends it to the
//				group coordinator for registration.  In the future
//				we need to migrate this so that all group registration
//				is done throught he group coordinator alone.
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::SetGroupID( Event *ev )
{
	AddToGroup( ev->GetInteger( 1 ) );
}

void Entity::AddToGroup( int ID )
{
	groupcoordinator->AddEntityToGroup( this , ID );	
}

//----------------------------------------------------------------
// Name:			TikiTodo and TikiNote
// Class:			Entity
//
// Description:		These commands may come from tiki files (via TikiMaster).
//					They are here so the commands are not considered errors.
//					In the future we might want cvars to print todo items.
//
// Parameters:		Event *ev
//
// Returns:			None
//----------------------------------------------------------------
void Entity::TikiTodo( Event * )
	{
	}
void Entity::TikiNote( Event * )
	{
	}

//----------------------------------------------------------------
// Name:			MultiplayerEvent
// Class:			Entity
//
// Description:		This is a passthrough event.  It only allows the contained event to be called
//					if we are in a multiplayer game
//
// Parameters:		Event *ev					- contains the real event to process
//
// Returns:			None
//----------------------------------------------------------------

void Entity::MultiplayerEvent( Event * )
{
}

//--------------------------------------------------------------
// Name:		setMoveType()
// Class:		Entity
//
// Description:	Will convert a string to the appropriate moveType
//				and then call setMoveType( type )
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::setMoveType( Event *ev )
{
	str type;
	type = ev->GetString( 1 );

	if ( !stricmp( type.c_str() , "none"			) )
		{
		velocity = vec_zero;
		setMoveType( MOVETYPE_NONE );
		}
	else if ( !stricmp( type.c_str() , "stationary" ) )
		setMoveType( MOVETYPE_STATIONARY );
	else if ( !stricmp( type.c_str() , "noclip"		) )
		setMoveType( MOVETYPE_NOCLIP );
	else if ( !stricmp( type.c_str() , "push"		) )
		setMoveType( MOVETYPE_PUSH );
	else if ( !stricmp( type.c_str() , "stop"		) )
		setMoveType( MOVETYPE_STOP );
	else if ( !stricmp( type.c_str() , "walk"		) )
		setMoveType( MOVETYPE_WALK );
	else if ( !stricmp( type.c_str() , "step"		) )
		setMoveType( MOVETYPE_STEP );
	else if ( !stricmp( type.c_str() , "fly"		) )
		setMoveType( MOVETYPE_FLY );
	else if ( !stricmp( type.c_str() , "toss"		) )
		setMoveType( MOVETYPE_TOSS );
	else if ( !stricmp( type.c_str() , "flymissile"	) )
		setMoveType( MOVETYPE_FLYMISSILE );
	else if ( !stricmp( type.c_str() , "bounce"		) )
		setMoveType( MOVETYPE_BOUNCE );
	else if ( !stricmp( type.c_str() , "slide"		) )
		setMoveType( MOVETYPE_SLIDE );
	else if ( !stricmp( type.c_str() , "rope"		) )
		setMoveType( MOVETYPE_ROPE );
	else if ( !stricmp( type.c_str() , "gib"		) )
		setMoveType( MOVETYPE_GIB );
	else if ( !stricmp( type.c_str() , "vehicle"	) )
		setMoveType( MOVETYPE_VEHICLE );
}


//===============================================================
// Name:		buildUseData
// Class:		Entity
//
// Description: Creates a usedata structure if need be.  Also
//				ensures the contents type of a usable object is
//				set to something that can be detected by the
//				use trace (so it can indeed be used).
//
//				Testing this idea out.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Entity::buildUseData
(
	void
)
{
	if ( useData ) return ;

	useData = std::make_unique<UseData>();
}


//--------------------------------------------------------------
// Name:		useDataAnim
// Class:		Entity
//
// Description:	Sets the useData anim member
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::useDataAnim( Event *ev )
{
	buildUseData();	
	useData->setUseAnim(ev->GetString( 1 ));
}

//--------------------------------------------------------------
// Name:		useDataType
// Class:		Entity
//
// Description:	Sets the useData type member
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::useDataType( Event *ev )
{
	buildUseData();	
	useData->setUseType(ev->GetString( 1 ));
}

//--------------------------------------------------------------
// Name:		useDataThread
// Class:		Entity
//
// Description:	Sets the useData thread member
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::useDataThread( Event *ev )
{
	buildUseData();	
	useData->setUseThread(ev->GetString( 1 ));
}

//--------------------------------------------------------------
// Name:		useDataEvent
// Class:		Entity
//
// Description:	Sets the useData variables
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::useDataEvent( Event *ev )
{
	buildUseData();	

	useData->setUseAnim(ev->GetString( 1 ));
	useData->setUseType(ev->GetString( 2 ));
	useData->setUseThread(ev->GetString( 3 ));
}

//--------------------------------------------------------------
// Name:		useDataMaxDist
// Class:		Entity
//
// Description:	Sets the maximum distance this entity can be used.
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::useDataMaxDist( Event *ev )
{
	buildUseData();	
	useData->setUseMaxDist(ev->GetFloat( 1 ));
}

//--------------------------------------------------------------
// Name:		useDataCount
// Class:		Entity
//
// Description:	Sets the number of times this entity can be used.
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::useDataCount( Event *ev )
{
	buildUseData();	
	useData->setUseCount(ev->GetInteger( 1 ));
}


//--------------------------------------------------------------
// Name:		setArchetype
// Class:		Entity
//
// Description:	Sets the archetype name for this entity
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::setArchetype( Event *ev )
{
	_archetype = ev->GetString(1);

	//Sets the archetype index
	edict->s.archeTypeIndex = gi.archetypeindex(_archetype);
}


//--------------------------------------------------------------
// Name:		getArchetype
// Class:		Entity
//
// Description:	Gets the archetype name for this entity,
//
// Parameters:	None
//
// Returns:		const str
//--------------------------------------------------------------
const str Entity::getArchetype() const
{
	if ( _archetype.length() == 0 )
		return getName();

	return _archetype;
}

//-----------------------------------------------------
//
// Name:		setMissionObjective
// Class:		Entity
//
// Description:	Sets the entity to be a mission objective or not.
//
// Parameters:	ev 
//
// Returns:		None
//-----------------------------------------------------
void Entity::setMissionObjective(Event* ev)
{
	_missionObjective = ev->GetBoolean(1);
	edict->s.missionObjective = ev->GetBoolean(1);
	if( edict->s.missionObjective )
	{
		G_AddEntityToExtraList(entnum);
	}
	else
	{
		G_RemoveEntityFromExtraList(entnum);
	}
}


//--------------------------------------------------------------
// Name:		GetVelocity
// Class:		Entity
//
// Description:	Gets the Velocity of the Entity
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::GetVelocity( Event *ev )
{
	ev->ReturnVector( velocity );
}

//--------------------------------------------------------------
// Name:		SetVelocity
// Class:		Entity
//
// Description: Sets the Velocity of the Entity
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Entity::SetVelocity( Event *ev )
{
	velocity = ev->GetVector( 1 );
}

void Entity::startStasis( Event * )
{
	startStasis();
}

void Entity::stopStasis( Event * )
{
	stopStasis();
}

void Entity::startStasis( void )
{
	// Immobilize the character

	flags |= FL_IMMOBILE;
	flags |= FL_STUNNED;

	// Show an effect

	setCustomShader( "stasis" );

	if ( animate )
	{
		animate->StopAnimating();

		if ( edict->s.torso_anim & ANIM_BLEND )
			animate->StopAnimating( torso );
	}
}

void Entity::stopStasis( void )
{
	// Unimmobilize the character

	flags &= ~FL_IMMOBILE;
	flags &= ~FL_STUNNED;

	// Stop the effect

	clearCustomShader( "stasis" );

	if ( this->isSubclassOf( Actor ) )
	{
		Actor *actor = (Actor *)this;

		actor->resetStateMachine();
	}
	else if ( this->isSubclassOf( Player ) )
	{
		Player *player = (Player *)this;

		player->SetState("STAND", "START");
	}

}

void Entity::setTargetPos( Event *ev )
{
	setTargetPos( ev->GetString( 1 ) );
}

void Entity::setTargetPos( const str &targetPos )
{
	_targetPos = targetPos;
}

str	Entity::getTargetPos()
{
	return _targetPos;
}

void Entity::simplePlayDialog( Event *ev )
{
	str dialogName;
	float volume   = DEFAULT_VOL;
	float min_dist = DEFAULT_MIN_DIST;
	char localizedDialogName[MAX_QPATH];
	Player *player;


	// Get all of the parms

	dialogName = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		volume = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
	{
		str minDistString;

		min_dist = ev->GetFloat( 3 );

		minDistString = ev->GetString( 3 );

		if ( stricmp( minDistString.c_str(), LEVEL_WIDE_STRING ) == 0 )
			min_dist = LEVEL_WIDE_MIN_DIST;
		else
			min_dist = ev->GetFloat( 3 );

		if ( min_dist >= LEVEL_WIDE_MIN_DIST_CUTOFF )
			min_dist = LEVEL_WIDE_MIN_DIST;
	}

	// Get the localized name of the dialog

	gi.LocalizeFilePath( dialogName.c_str(), localizedDialogName );

	// Play the sound

	Sound( localizedDialogName, CHAN_DIALOG, volume, min_dist );

	// Tell the player about the dialog

	player = GetPlayer( 0 );
	
	if ( player )
	{
		player->SetupDialog( NULL, localizedDialogName );
	}
}

void Entity::warp( Event *ev )
{
	Entity *ent;
	int i;

	if ( ev->NumArgs() > 0 )
		setOrigin( ev->GetVector( 1 ) );
	else
		setOrigin();

	setAngles();

	NoLerpThisFrame();

	if ( bind_info )
	{
		// Make sure everyone bound to us doesn't lerp

		for( ent = bind_info->teamchain; ent != NULL; ent = ent->bind_info->teamchain )
		{
			if ( ent->bind_info->teammaster == this )
			{
				ent->ProcessEvent( EV_Warp );
			}
		}

		// Make sure everyone attached bound to us doesn't lerp

		for( i = 0; i < MAX_MODEL_CHILDREN ; i++ )
		{
			if ( bind_info->children[ i ] == ENTITYNUM_NONE )
			{
				continue;
			}
			
			ent = G_GetEntity( bind_info->children[ i ] );

			if ( ent )
			{
				ent->ProcessEvent( EV_Warp );
			}
		}
	}
}

void Entity::traceHitsEntity( Event *ev )
{
	trace_t	trace;
	Vector end;
	Vector start;
	Vector dir;
	str tagName;
	float length;
	Entity *entityToCheck;


	// Get the event info

	tagName = ev->GetString( 1 );
	length = ev->GetFloat( 2 );
	entityToCheck = ev->GetEntity( 3 );

	// Determine the start and end point of the trace

	GetTag( tagName, &start, &dir );

	end = start + dir * length;

	// Do the actual trace

	trace = G_Trace( start, vec_zero, vec_zero, end, NULL, MASK_SHOT, false, "traceHitsEntity" );

	// Determine if we hit this entity

	if ( trace.ent && entityToCheck && trace.ent->entity == entityToCheck )
		ev->ReturnFloat( 1.0f );
	else
		ev->ReturnFloat( 0.0f );
}

void Entity::setOriginEveryFrame( Event * )
{
	Event *repost;
	repost = new Event(EV_SetOriginEveryFrame);

	setOrigin();

	PostEvent( repost , FRAMETIME );
	
}

void Entity::isWithinDistanceOf( Event *ev )
{
	Entity *destination;
	float distance;
	float returnValue;

	destination = ev->GetEntity( 1 );
	distance = ev->GetFloat( 2 );
	returnValue = 0.0f;

	if ( WithinDistance( destination , distance ) )
		returnValue = 1.0;

	ev->ReturnFloat( returnValue );
}

void Entity::setNetworkDetail( Event * )
{
	_networkDetail = true;
}

bool Entity::isNetworkDetail( void )
{
	return _networkDetail;
}
