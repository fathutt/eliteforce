/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-10: Decomposed from entity.cpp (Entity visual effects, shaders, lights, sounds and attachments)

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

void Entity::FadeNoRemove
	(
	Event *ev
	)

	{
   float rate;
   float target;
   float myalpha;

   if ( ev->NumArgs() > 1 )
      {
      target = ev->GetFloat( 2 );
      }
   else
      {
      target = 0;
      }

   if ( ev->NumArgs() > 0 )
      {
      rate = ev->GetFloat( 1 );
      assert( rate );
      if ( rate > 0.0f )
         rate = FRAMETIME / rate;
      }
   else
      {
      rate = 0.03f;
      }

   myalpha = edict->s.alpha;
   myalpha -= rate;

   if ( myalpha < target )
      myalpha = target;

   setAlpha( myalpha );

   if ( myalpha > target )
      {
      PostEvent( *ev, FRAMETIME );
      }

   G_SetConstantLight( &edict->s.constantLight, &myalpha, &myalpha, &myalpha, 0 );
	}

void Entity::FadeOut
	(
	Event *ev
	)

	{
   float myscale;
   float myalpha;

   myscale = edict->s.scale;
   myscale -= 0.03f;
   myalpha = edict->s.alpha;
   myalpha -= 0.03f;
   if ( myscale < 0.0f )
      myscale = 0.0f;
   if ( myalpha < 0.0f )
      myalpha = 0.0f;

	if ( ( myscale <= 0.0f ) && ( myalpha <= 0.0f ) )
		{
	   PostEvent( EV_Remove, 0.0f );
		}
   else
      {
	   PostEvent( *ev, FRAMETIME );
      }

   setScale( myscale );
   setAlpha( myalpha );
	}

void Entity::FadeIn
	(
	Event *ev
	)

	{
   float rate;
   float target;
   float myalpha;

   if ( ev->NumArgs() > 1 )
      {
      target = ev->GetFloat( 2 );
      }
   else
      {
      target = 1;
      }

   if ( ev->NumArgs() > 0 )
      {
      rate = ev->GetFloat( 1 );
      assert( rate );
      if ( rate > 0.0f )
         rate = FRAMETIME / rate;
      }
   else
      {
      rate = 0.03f;
      }

   myalpha = edict->s.alpha;
   myalpha += rate;

   if ( myalpha > target )
      myalpha = target;

   if ( myalpha < target )
		{
   	PostEvent( *ev, FRAMETIME );
		}
   setAlpha( myalpha );
	}

void Entity::Fade
	(
	Event *ev
	)

	{
   float rate;
   float target;
   float myalpha;

   if ( ev->NumArgs() > 1 )
      {
      target = ev->GetFloat( 2 );
      }
   else
      {
      target = 0;
      }

   if ( ev->NumArgs() > 0 )
      {
      rate = ev->GetFloat( 1 );
      assert( rate );
      if ( rate > 0.0f )
         rate = FRAMETIME / rate;
      }
   else
      {
      rate = 0.03f;
      }

   myalpha = edict->s.alpha;
   myalpha -= rate;

   if ( myalpha <= 0.0f )
		{
	   PostEvent( EV_Remove, 0.0f );
      return;
		}

   if ( myalpha < target )
      myalpha = target;

   if ( myalpha > target )
      {
      PostEvent( *ev, FRAMETIME );
      }

   setAlpha( myalpha );
   G_SetConstantLight( &edict->s.constantLight, &myalpha, &myalpha, &myalpha, 0 );
	}

void Entity::LoopSound
	(
	Event *ev
	)

	{
	str sound_name;
	float volume   = DEFAULT_VOL;
	float min_dist = DEFAULT_MIN_DIST;
	str min_dist_string;


	if (ev->NumArgs() < 1)
		return;

	// Get parameters

	sound_name = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		volume = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		{
		min_dist_string = ev->GetString( 3 );

		if ( min_dist_string == LEVEL_WIDE_STRING )
			min_dist = LEVEL_WIDE_MIN_DIST;
		else
			min_dist = ev->GetFloat( 3 );

		if ( min_dist >= LEVEL_WIDE_MIN_DIST_CUTOFF )
			min_dist = LEVEL_WIDE_MIN_DIST;
		}

	// Add this sound to loop

	LoopSound( sound_name, volume, min_dist );
	}

void Entity::LoopSound( const str &sound_name, float volume, float min_dist )
	{
	const char *name = NULL;
	str random_alias;


	// Get the real sound to be played

	if ( sound_name.length() > 0 )
		{
		// Get the real sound to play

		name = gi.GlobalAlias_FindRandom( sound_name.c_str() );

		if ( !name )
			{
			random_alias = GetRandomAlias( sound_name ).c_str();

			if ( random_alias.length() > 0 )
				name = random_alias.c_str();
			}

		if ( !name )
			name = sound_name.c_str();

		// Add the looping sound to the entity

      edict->s.loopSound        = gi.soundindex( name );
		edict->s.loopSoundVolume  = volume;
		edict->s.loopSoundMinDist = min_dist;
		}
	}

void Entity::StopLoopSound( Event * )
	{
   StopLoopSound();
	}

void Entity::StopLoopSound( void )
	{
   edict->s.loopSound = 0;
	}

void Entity::Sound( Event *ev )
	{
	str sound_name;
	float volume;
   int channel;
   float min_dist;
   int i;
	str min_dist_string;


   // Set defaults

   volume   = DEFAULT_VOL;
	min_dist = DEFAULT_MIN_DIST;
   channel  = CHAN_BODY;

	// Get sound parameters

   for ( i = 1 ; i <= ev->NumArgs() ; i++ )
      {
      switch (i-1)
         {
         case 0:
            sound_name = ev->GetString( i );
            break;
         case 1:
            channel = ev->GetInteger( i );
            break;
			case 2:
            volume = ev->GetFloat( i );
            break;
         case 3:
				min_dist_string = ev->GetString( i );

				if ( min_dist_string == LEVEL_WIDE_STRING )
					min_dist = LEVEL_WIDE_MIN_DIST;
				else
					min_dist = ev->GetFloat( i );

				if ( min_dist >= LEVEL_WIDE_MIN_DIST_CUTOFF )
					min_dist = LEVEL_WIDE_MIN_DIST;
            break;
         default:
            break;
         }
      }

	Sound( sound_name, channel, volume, min_dist, NULL );
	}

void Entity::SetLight
	(
	Event *ev
	)

	{
   float r, g, b;

   if ( ev->NumArgs() == 1 )
      {
      Vector tmp;

      tmp = ev->GetVector( 1 );
      r = tmp.x;
      g = tmp.y;
      b = tmp.z;
      }
   else
      {
      r = ev->GetFloat( 1 );
      g = ev->GetFloat( 2 );
      b = ev->GetFloat( 3 );
      lightRadius  = ev->GetFloat( 4 );
      }

   G_SetConstantLight( &edict->s.constantLight, &r, &g, &b, &lightRadius );
   }

void Entity::LightOn
	(
	Event *
	)

	{
   G_SetConstantLight( &edict->s.constantLight, NULL, NULL, NULL, &lightRadius );
   }

void Entity::LightOff
	(
	Event *
	)

	{
   float radius = 0;

   G_SetConstantLight( &edict->s.constantLight, NULL, NULL, NULL, &radius );
   }

void Entity::LightRed
	(
	Event *ev
	)

	{
   float r;

   r = ev->GetFloat( 1 );
   G_SetConstantLight( &edict->s.constantLight, &r, NULL, NULL, NULL );
   }

void Entity::LightGreen
	(
	Event *ev
	)

	{
   float g;

   g = ev->GetFloat( 1 );
   G_SetConstantLight( &edict->s.constantLight, NULL, &g, NULL, NULL );
   }

void Entity::LightBlue
	(
	Event *ev
	)

	{
   float b;

   b = ev->GetFloat( 1 );
   G_SetConstantLight( &edict->s.constantLight, NULL, NULL, &b, NULL );
   }

void Entity::LightRadius
	(
	Event *ev
	)

	{
   lightRadius = ev->GetFloat( 1 );
   G_SetConstantLight( &edict->s.constantLight, NULL, NULL, NULL, &lightRadius );
   }

void Entity::LightStyle
	(
	Event *ev
	)

	{
   int style;

   style = ev->GetInteger( 1 );
   G_SetConstantLight( &edict->s.constantLight, NULL, NULL, NULL, NULL, &style );
   }

void Entity::Sound
	(
	const str &sound_name,
   int   channel,
	float volume,
   float min_dist,
	Vector *sound_origin,
	float pitch_modifier,
	qboolean onlySendToThisEntity
	)
	{
	const char *name = NULL;
	vec3_t org;
	str random_alias;


	if ( sound_name.length() > 0 )
		{
		// Get the real sound to play

		name = gi.GlobalAlias_FindRandom( sound_name.c_str() );

		if ( !name )
			{
			random_alias = GetRandomAlias( sound_name ).c_str();

			if ( random_alias.length() > 0 )
				name = random_alias.c_str();
			}

		if ( !name )
			name = sound_name.c_str();

		// Play the sound

		if ( name != NULL )
			{
			if ( sound_origin != NULL)
				{
				sound_origin->copyTo( org );
				entnum = ENTITYNUM_NONE;
				}
			else
				{
				VectorCopy( edict->s.origin, org );
				}

			gi.Sound( &org, entnum, channel, name, volume, min_dist, pitch_modifier, onlySendToThisEntity );
			}
		}
	else
		{
		warning( "Sound", "Null sample pointer" );
		}
	}

qboolean Entity::attach
	(
   int parent_entity_num,
   int tag_num,
	qboolean use_angles,
	Vector offset,
	Vector angles_offset
	)

	{
   int i;
   Entity * parent;

   if ( entnum == parent_entity_num )
      {
      warning("attach","Trying to attach to oneself." );
      return false;
      }

   if ( edict->s.parent != ENTITYNUM_NONE )
      detach();

   //
   // make sure this is a modelanim entity so that the attach works properly
   //
   if ( edict->s.eType == ET_GENERAL )
      {
      edict->s.eType = ET_MODELANIM;
      }

   //
   // get the parent
   //
   parent = ( Entity * )G_GetEntity( parent_entity_num );

	if ( !parent->bind_info )
		parent->bind_info = CreateBindInfo();

   if (parent->bind_info->numchildren < MAX_MODEL_CHILDREN)
      {
      //
      // find a free spot in the parent
      //
      for ( i=0; i < MAX_MODEL_CHILDREN; i++ )
         if ( parent->bind_info->children[i] == ENTITYNUM_NONE )
            {
            break;
            }
      edict->s.parent = parent_entity_num;
      setSolidType( SOLID_NOT );
      parent->bind_info->children[i] = entnum;
      parent->bind_info->numchildren++;
	  if ( tag_num >= 0 )
	  {
		edict->s.tag_num = tag_num;
	  }
		edict->s.attach_use_angles = use_angles;
		offset.copyTo( edict->s.attach_offset );
		angles_offset.copyTo( edict->s.attach_angles_offset );
      setOrigin();
      return true;
      }
   return false;
	}

void Entity::KillAttach
	(
	Event *
	)

	{
   int i;
	Entity *child = NULL;


	if ( bind_info )
		{
		// Kill all of this entities children

		for ( i = 0 ; i < MAX_MODEL_CHILDREN; i++ )
			{
			if ( bind_info->children[i] != ENTITYNUM_NONE )
				{
				// Remove child
				child = ( Entity * )G_GetEntity( bind_info->children[i] );

				if ( child )
					child->ProcessEvent( EV_Remove );

				// Remove child from this entity
				bind_info->children[i] = ENTITYNUM_NONE;
				}
			}

		bind_info->numchildren = 0;
		}
	}

void Entity::detach
	(
	void
	)

	{
   int i;
   int num;
   Entity * parent;

   if ( edict->s.parent == ENTITYNUM_NONE )
      return;

   parent = ( Entity * )G_GetEntity( edict->s.parent );

   if (!parent)
      return;

	if ( parent->bind_info)
		{
		for ( i=0,num = parent->bind_info->numchildren; i < MAX_MODEL_CHILDREN; i++ )
			{
			if ( parent->bind_info->children[i] == ENTITYNUM_NONE )
				{
				continue;
				}
			if (parent->bind_info->children[i] == entnum)
				{
				parent->bind_info->children[i] = ENTITYNUM_NONE;
				parent->bind_info->numchildren--;
				break;
				}
			num--;
			if (!num)
				break;
			}
		}

   edict->s.parent = ENTITYNUM_NONE;
   setOrigin( origin );
	}

float Entity::ModifyFootstepSoundRadius
   (
	float radius,
	int soundTypeIdx
	)

	{
	trace_t	trace;
	Vector	end;
   Vector   start;

   start = origin; 
   end = origin;
	end[2]-= 1000.0f;
	int surftype;

	trace = G_Trace( start, mins, maxs, end, this, edict->clipmask, false, "Entity::ModifyFootstepsRadius" );
	surftype = trace.surfaceFlags & MASK_SURF_TYPE;
	
	switch ( surftype )
		{
		case SURF_TYPE_DIRT:
			radius *= .5f;
			break;
		case SURF_TYPE_ROCK:
			break;
		case SURF_TYPE_METAL:
			radius *= 1.5;
			break;
		case SURF_TYPE_GRILL:
			radius *= 1.25f;
			break;
		case SURF_TYPE_ORGANIC:
			radius *= .5f;
			break;
		case SURF_TYPE_SQUISHY:
			radius *= .5f;
			break;
		case SURF_TYPE_SAND:
			radius *= .5f;
			break;
		case SURF_TYPE_SNOW:
			radius *= .5f;
			break;
		case SURF_TYPE_METAL_DUCT:
			radius *= 1.25f;
			break;
		case SURF_TYPE_METAL_HOLLOW:
			radius *= 1.25f;
			break;
		case SURF_TYPE_CARPET:
			radius *= .5f;
			break;
      }
	
	//Tone Radius Down for Walking
	if (soundTypeIdx == SOUNDTYPE_FOOTSTEPS_WALK )
		radius *= .75f;

	return radius;
	}

void Entity::AttachEvent
	(
	Event * ev
	)
	{
   Entity * parent;
   const char * bone;
   int tagnum;
	qboolean use_angles = true;
	Vector offset;
	Vector angles_offset;

	parent = ev->GetEntity( 1 );
   bone = ev->GetString( 2 );

	if ( ev->NumArgs() > 2 )
		use_angles = ev->GetInteger( 3 );

	if ( ev->NumArgs() > 3 )
		offset = ev->GetVector( 4 );

	if ( ev->NumArgs() > 4 )
		angles_offset = ev->GetVector( 5 );

   if ( !parent )
      return;

   tagnum = gi.Tag_NumForName( parent->edict->s.modelindex, bone );
   if ( tagnum >= 0 )
      {
      attach( parent->entnum, tagnum, use_angles, offset, angles_offset );
      }
   else
      {
      warning( "AttachEvent", "Tag %s not found", bone );
      }
   }

void Entity::AttachModelEvent
	(
	Event * ev
	)
	{
   Entity * obj;
   const char * bone;
   str modelname;
   int tagnum;
	float remove_time,fade_time,fade_delay;
	Vector offset;
	Vector angles_offset;
	qboolean use_angles = false;

   obj = new Entity( ENTITY_CREATE_FLAG_ANIMATE );

	obj->bind_info = CreateBindInfo();

	modelname = ev->GetString( 1 );
   bone = ev->GetString( 2 );
   if ( ev->NumArgs() > 2 )
		{
      obj->setScale( ev->GetFloat( 3 ) );
		}
   if ( ev->NumArgs() > 3 )
		{
      obj->SetTargetName( ev->GetString( 4 ) );
		}

	if ( ev->NumArgs() > 4 )
      obj->bind_info->detach_at_death = ev->GetInteger( 5 );

	if ( ev->NumArgs() > 5 )
		{
		remove_time = ev->GetFloat( 6 );

		if ( remove_time > 0.0f )
			{
			Event *remove_event = new Event( EV_Remove );
			obj->PostEvent( remove_event, remove_time );
			}
		}

	if ( ev->NumArgs() > 6 )
		{
		Event *fade_event;

      fade_time = ev->GetFloat( 7 );

      if ( fade_time > 0.0f )
         {
   		obj->setAlpha( 0.0f );

	   	fade_event = new Event( EV_FadeIn );
		   fade_event->AddFloat( fade_time );
		   obj->PostEvent( fade_event, 0.0f );
         }
		}

 	if ( ev->NumArgs() > 7 )
		{
		Event *fade_event;

      fade_delay = ev->GetFloat( 8 );

      if ( fade_delay != -1.0f )
         {
         if ( ev->NumArgs() > 8 )
            fade_time = ev->GetFloat( 9 );
         else
            fade_time = 0.0f;

	   	fade_event = new Event( EV_Fade );

         if ( fade_time > 0.0f )
            fade_event->AddFloat( fade_time );

		   obj->PostEvent( fade_event, fade_delay );
         }
		}

	if ( ev->NumArgs() > 9 )
		offset = ev->GetVector( 10 );

	if ( ev->NumArgs() > 10 )
		{
		angles_offset = ev->GetVector( 11 );
		use_angles = false;
		}

   obj->setModel( modelname );
	
	if ( !obj->animate )
		{
		Animate *newAnimate = 0;
		newAnimate = new Animate;
		if ( newAnimate )
			obj->animate = newAnimate;
		}
				
	int anim_num = gi.Anim_Random ( obj->edict->s.modelindex, "idle" );
	if ( anim_num != -1 && obj->animate )
		{
		obj->animate->NewAnim( anim_num );
		}

   tagnum = gi.Tag_NumForName( edict->s.modelindex, bone );
   if ( tagnum >= 0 )
      {
      if ( !obj->attach( this->entnum, tagnum, use_angles, offset, angles_offset ) )
         {
         //warning( "AttachModelEvent", "Could not attach model %s", modelname.c_str() );
         delete obj;
         return;
         }
      }
   else
      {
      warning( "AttachModelEvent", "Tag %s not found", bone );
      }
   }

void Entity::RemoveAttachedModelEvent
	(
	Event *ev
	)
	{
   const char *tag_name;
   int tag_num;
	int num;
	int i;
	Entity *ent;
	float fade_rate = 0;
	Event *fade_event;
	str model_name;

	if ( bind_info )
		{
		tag_name = ev->GetString( 1 );
		tag_num = gi.Tag_NumForName( edict->s.modelindex, tag_name );

		if ( ev->NumArgs() > 1 )
			fade_rate = ev->GetFloat( 2 );

		if ( ev->NumArgs() > 2 )
			model_name = ev->GetString( 3 );

		if ( tag_num >= 0 )
			{
			num = bind_info->numchildren;

			for ( i = 0 ; (i < MAX_MODEL_CHILDREN) && num ; i++ )
				{
				if ( bind_info->children[i] == ENTITYNUM_NONE )
					continue;

				ent = ( Entity * )G_GetEntity( bind_info->children[i] );

				if ( ent && ent->edict->s.tag_num == tag_num )
					{
					if ( !model_name.length() || ( model_name == ent->model ) )
						{
						if ( fade_rate )
							{
							fade_event = new Event( EV_Fade );
							fade_event->AddFloat( fade_rate );
							fade_event->AddFloat( 0.0f );
							ent->PostEvent( fade_event, 0.0f );
							}

						ent->PostEvent( EV_Remove, fade_rate );
						}
					}

				num--;
				}
			}
		}
   }

void Entity::removeAttachedModelByTargetname( Event *ev )
{
	str targetNameToRemove;

	targetNameToRemove = ev->GetString( 1 );

	removeAttachedModelByTargetname( targetNameToRemove );
}

void Entity::removeAttachedModelByTargetname( const str &targetNameToRemove )
{
	int num;
	int i;
	Entity *ent;

	if ( bind_info )
	{	
		num = bind_info->numchildren;
		
		for ( i = 0 ; (i < MAX_MODEL_CHILDREN) && num ; i++ )
		{
			if ( bind_info->children[i] == ENTITYNUM_NONE )
				continue;
			
			ent = ( Entity * )G_GetEntity( bind_info->children[i] );
			
			if ( ent && stricmp( ent->targetname, targetNameToRemove.c_str() ) == 0 )
			{
				ent->PostEvent( EV_Remove, 0.0f );
			}
			
			num--;
		}
	}
}

void Entity::DetachEvent
	(
	Event *
	)

	{
   if ( edict->s.parent == ENTITYNUM_NONE  )
		{
      return;
		}
   detach();
   }

void Entity::Shader
	(
	Event *ev
	)

	{
   const char * token;

   if ( gi.IsModel( edict->s.modelindex ) )
      {
      ev->Error( "shader event being called on TIKI model\n" );
      }
   //
   // get sub shader command
   //
   token = ev->GetString( 1 );

   //
   // WARNING: please change the Event decleration,
   // to match this function, if flags are added or
   // deleted the event must be updated.
   //
   if (!strcmpi( token, "translation"))
      {
      float x, y;

      x = ev->GetFloat( 2 );
      y = ev->GetFloat( 3 );
      TRANSLATION_TO_PKT( (int)x, edict->s.tag_num );
      TRANSLATION_TO_PKT( (int)y, edict->s.skinNum );
      }
   else if (!strcmpi( token, "offset"))
      {
      float x, y;

      x = ev->GetFloat( 2 );
      y = ev->GetFloat( 3 );
      OFFSET_TO_PKT( x, edict->s.tag_num );
      OFFSET_TO_PKT( y, edict->s.skinNum );
      }
   else if (!strcmpi (token, "rotation"))
      {
      float rot;

      rot = ev->GetFloat( 2 );
      ROTATE_TO_PKT( rot, edict->s.tag_num );
      }
   else if (!strcmpi (token, "frame"))
      {
      edict->s.frame = ev->GetInteger( 2 );
      }
   else if (!strcmpi (token, "wavebase"))
      {
      float base;

      base = ev->GetFloat( 2 );
      BASE_TO_PKT( base, edict->s.surfaces[ 0 ] );
      }
   else if (!strcmpi (token, "waveamp"))
      {
      float amp;

      amp = ev->GetFloat( 2 );
      AMPLITUDE_TO_PKT( amp, edict->s.surfaces[ 1 ] );
      }
   else if (!strcmpi (token, "wavephase"))
      {
      float phase;

      phase = ev->GetFloat( 2 );
      PHASE_TO_PKT( phase, edict->s.surfaces[ 2 ] );
      }
   else if (!strcmpi (token, "wavefreq"))
      {
      float freq;

      freq = ev->GetFloat( 2 );
      FREQUENCY_TO_PKT( freq, edict->s.surfaces[ 3 ] );
      }
	}

//--------------------------------------------------------------
//
// Name:			DetachAllChildren
// Class:			Entity
//
// Description:		Detaches all attached models to this entity
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void Entity::DetachAllChildren(Event *)
	{
	if ( !bind_info ) // Abort if bind_info is NULL for some reason
		return;

	for ( int i=0; i<MAX_MODEL_CHILDREN; i++)
		{
		if ( bind_info->children[i] == ENTITYNUM_NONE )
			continue;

		Entity *ent = ( Entity * )G_GetEntity( bind_info->children[i] );
		if ( ent )
			ent->PostEvent( EV_Remove, 0.0f );
		}
	}

void Entity::getCustomShaderInfo( const str &customShader, str &shaderName, str &soundName )
{
	// Setup the defaults

	shaderName = customShader;
	soundName = "";

	// See if we need to get info from the database

	if ( ( customShader.length() > 4 ) && ( stricmp( customShader.c_str() + customShader.length() - 4, ".gdb" ) == 0 ) )
	{
		str gameplayObjectName = customShader;
		gameplayObjectName.CapLength( customShader.length() - 4 );

		shaderName = G_GetDatabaseString( "CustomShader", gameplayObjectName, "ShaderName" );
		soundName  = G_GetDatabaseString( "CustomShader", gameplayObjectName, "SoundName" );
	}
}

//----------------------------------------------------------------
// Name:			setCustomShader
// Class:			Entity
//
// Description:		Sets the custom shader for this entity
//
// Parameters:		const char *customShader		- name of the shader
//
// Returns:			none
//----------------------------------------------------------------

void Entity::setCustomShader( const char *customShader )
{
	str shaderName;
	str soundName;

	if ( !customShader || ( strlen( customShader ) == 0 ) )
		return;

	getCustomShaderInfo( customShader, shaderName, soundName );

	// Apply the custom shader

	edict->s.customShader = gi.imageindex( shaderName );
	edict->s.eFlags |= EF_EFFECT_CUSTOM;

	// Start the loop sound associated with the customshader

	if ( soundName.length() )
	{
		LoopSound( soundName );
	}
}

//----------------------------------------------------------------
// Name:			setCustomShader
// Class:			Entity
//
// Description:		Sets the custom shader for this entity
//
// Parameters:		Event *ev						- event that contains the name of the shader
//
// Returns:			none
//----------------------------------------------------------------

void Entity::setCustomShader( Event *ev )
{
	setCustomShader( ev->GetString( 1 ) );
}

//----------------------------------------------------------------
// Name:			clearCustomShader
// Class:			Entity
//
// Description:		Clears the custom shader for this entity if it matches the shader name passed in
//
// Parameters:		const char *customShader		- name of the shader to clear, if NULL will always clear
//
// Returns:			none
//----------------------------------------------------------------

void Entity::clearCustomShader( const char *customShader )
{
	int tempImageIndex;
	str shaderName;
	str soundName;

	if ( customShader && edict->s.customShader )
	{
		getCustomShaderInfo( customShader, shaderName, soundName );

		// Only clear the custom shader if it matches the one passed in

		tempImageIndex = gi.imageindex( shaderName );

		if ( edict->s.customShader == tempImageIndex )
		{
			edict->s.customShader = 0;
			edict->s.eFlags &= ~EF_EFFECT_CUSTOM;
		}

		// Get rid of the loopsound associated with this custom shader

		if ( soundName.length() )
		{
			StopLoopSound();
		}
	}
	else
	{
		edict->s.customShader = 0;
		edict->s.eFlags &= ~EF_EFFECT_CUSTOM;
	}
}

//----------------------------------------------------------------
// Name:			clearCustomShader
// Class:			Entity
//
// Description:		Clears the custom shader for this entity if it matches the shader name passed in
//
// Parameters:		Event *ev				- event that optionally contains the name of the shader to clear
//
// Returns:			none
//----------------------------------------------------------------

void Entity::clearCustomShader( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		clearCustomShader( ev->GetString( 1 ) );
	else
		clearCustomShader();
}

bool Entity::hasCustomShader( const char *customShader )
{
	// See if any custom shader is currently being used

	if ( !( edict->s.eFlags & EF_EFFECT_CUSTOM ) )
		return false;

	if ( customShader && edict->s.customShader )
	{
		int tempImageIndex;

		// Check to see if the shader matches the one passed in

		tempImageIndex = gi.imageindex( customShader );

		if ( edict->s.customShader != tempImageIndex )
		{
			// Not the correct shader

			return false;
		}
	}

	// Everything matches

	return true;
}

void Entity::setCustomEmitter( const char *customEmitter )
{
	if ( !customEmitter )
		return;

	edict->s.customEmitter = gi.imageindex( customEmitter );
	edict->s.eFlags |= EF_EMITTER_CUSTOM;
}

void Entity::setCustomEmitter( Event *ev )
{
	setCustomEmitter( ev->GetString( 1 ) );
}

void Entity::clearCustomEmitter( const char *customEmitter )
{
	int tempImageIndex;

	if ( customEmitter && edict->s.customEmitter )
	{
		// Only clear the custom shader if it matches the one passed in

		tempImageIndex = gi.imageindex( customEmitter );

		if ( edict->s.customEmitter == tempImageIndex )
		{
			edict->s.customEmitter = 0;
			edict->s.eFlags &= ~EF_EMITTER_CUSTOM;
		}

	}
	else
	{
		edict->s.customEmitter = 0;
		edict->s.eFlags &= ~EF_EMITTER_CUSTOM;
	}
}

void Entity::clearCustomEmitter( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		clearCustomEmitter( ev->GetString( 1 ) );
	else
		clearCustomEmitter();
}

void Entity::hideFeaturesForFade( void )
{
	Event *event;

	// Shut the eyes

	event = new Event( EV_Morph );
	event->AddString( "morph_lid-lshut" );
	event->AddFloat( 100.0f );
	event->AddFloat( 0.05f );
	ProcessEvent ( event );

	event = new Event( EV_Morph );
	event->AddString( "morph_lid-rshut" );
	event->AddFloat( 100.0f );
	event->AddFloat( 0.05f );
	ProcessEvent ( event );

	// Hide the eyes and mouth surfaces

	event = new Event( EV_SurfaceModelEvent );
	event->AddString( "material3" );
	event->AddString( "+nodraw" );
	ProcessEvent ( event );

	// Don't let the entity blink

	event = new Event( EV_Actor_Blink );
	event->AddInteger( 0 );
	ProcessEvent ( event );
}

void Entity::showFeaturesForFade( void )
{
	Event *event;

	// Open the eyes

	event = new Event( EV_Unmorph );
	event->AddString( "morph_lid-lshut" );
	event->AddFloat( 100.0f );
	event->AddFloat( 0.5f );
	ProcessEvent ( event );

	event = new Event( EV_Unmorph );
	event->AddString( "morph_lid-rshut" );
	event->AddFloat( 100.0f );
	event->AddFloat( 0.5f );
	ProcessEvent ( event );

	// Show the eyes and mouth surfaces

	event = new Event( EV_SurfaceModelEvent );
	event->AddString( "material3" );
	event->AddString( "-nodraw" );
	ProcessEvent ( event );

	// Allow the entity to blink again

	event = new Event( EV_Actor_Blink );
	event->AddInteger( 1 );
	ProcessEvent ( event );
}

void Entity::DisplayEffect ( Event *ev )
{
	str effectType;
	str effectName;
	Event *event;
	int i;
	Entity *ent;
	bool passEvent = false;
	Vector effectPosition;
	GameplayManager *gpm;
	str gameplayObjectName;


	// Get the parms

	effectType = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
	{
		effectName = ev->GetString( 2 );
	}
	else
	{
		const char *delimiterPtr;

		// There is only 1 parm, so lets see if the type and name are both crammed into the 1 parm

		delimiterPtr = strstr( effectType.c_str(), "-" );

		if ( delimiterPtr )
		{
			// Effect name is everything after the -
			effectName = delimiterPtr + 1;

			// Effect type is everything before the -
			effectType.CapLength( delimiterPtr - effectType );
		}
	}

	// Get a pointer to the gameplay manager

	gpm = GameplayManager::getTheGameplayManager();

	// See if there is a gameplay object (if necessary)

	if ( ( strnicmp( effectType.c_str(), "TransportOut", strlen( "TransportOut" ) ) == 0 ) ||
		 ( strnicmp( effectType.c_str(), "TransportIn", strlen( "TransportIn" ) ) == 0 ) ||
		 ( strnicmp( effectType.c_str(), "FadeOut", strlen( "FadeOut" ) ) == 0 ) ||
		 ( strnicmp( effectType.c_str(), "FadeIn", strlen( "FadeIn" ) ) == 0 ) )
	{
		if ( ( strnicmp( effectType.c_str(), "TransportOut", strlen( "TransportOut" ) ) == 0 ) )
		{
			gameplayObjectName = "TransportOut";
		}
		else if ( ( strnicmp( effectType.c_str(), "TransportIn", strlen( "TransportIn" ) ) == 0 ) )
		{
			gameplayObjectName = "TransportIn";
		}
		else if ( ( strnicmp( effectType.c_str(), "FadeOut", strlen( "FadeOut" ) ) == 0 ) )
		{
			gameplayObjectName = "FadeOut";
		}
		else if ( ( strnicmp( effectType.c_str(), "FadeIn", strlen( "FadeIn" ) ) == 0 ) )
		{
			gameplayObjectName = "FadeIn";
		}

		gameplayObjectName += effectName;

		if ( !gpm->hasObject( gameplayObjectName ) )
		{
			gi.WDPrintf( "Can't find object called %s to use in DisplayEffect\n", gameplayObjectName.c_str() );
			return;
		}
	}

	if ( effectType == "TransportOut" )
	{
		str shaderName;
		str soundName;
		str effectTikiName;
		str animName;
		str effectPos;
		str currentEffectPos;
		float effectTime;
		float transportTime;
		int numEffects;
		int immobilize;
		int hideFeatures;
		int attach;


		// Get all of the info from the gameplay database

		shaderName		= gpm->getStringValue( gameplayObjectName, "ShaderName" );
		soundName		= gpm->getStringValue( gameplayObjectName, "SoundName" );
		effectTikiName	= gpm->getStringValue( gameplayObjectName, "EffectName" );
		attach			= (int) gpm->getFloatValue( gameplayObjectName, "AttachEffect" );
		animName		= gpm->getStringValue( gameplayObjectName, "AnimName" );

		effectPos		= gpm->getStringValue( gameplayObjectName, "EffectPosName" );
		numEffects		= (int) gpm->getFloatValue( gameplayObjectName, "NumEffects" );

		effectTime		= gpm->getFloatValue( gameplayObjectName, "EffectTime" );
		transportTime	= gpm->getFloatValue( gameplayObjectName, "TransportTime" );

		immobilize		= (int) gpm->getFloatValue( gameplayObjectName, "Immobilize" );
		hideFeatures	= (int) gpm->getFloatValue( gameplayObjectName, "HideFeatures" );

		setCustomShader( shaderName );
		setAlpha( 0.0f );

		edict->s.renderfx |= RF_FORCE_ALPHA_EFFECTS;
		edict->s.renderfx &= ~RF_FORCE_ALPHA;

		event = new Event( EV_FadeIn );
		event->AddFloat( effectTime );
		ProcessEvent( event );

		event = new Event( EV_DisplayEffect );
		event->AddString( "TransportOut2" );
		event->AddString( effectName );
		PostEvent( event, effectTime );

		if ( hideFeatures )
			hideFeaturesForFade();

		if ( edict->s.parent == ENTITYNUM_NONE )
		{
			if ( soundName.length() )
			{
				Sound( soundName );
			}

			if ( effectTikiName.length() > 4 )
			{
				Vector pos;

				currentEffectPos = effectPos;

				for ( i = 0 ; i < numEffects ; i++ )
				{
					if ( !effectPos.length() || effectPos == "centroid" )
						pos = centroid;
					else if ( effectPos == "origin" )
						pos = origin;
					else if ( effectPos == "randombone" )
					{
						int tagNum;

						tagNum = (int) G_Random( gi.NumTags( edict->s.modelindex ) );
						currentEffectPos = gi.Tag_NameForNum( edict->s.modelindex, tagNum );
						
						GetTag( tagNum, &pos, NULL );
					}
					else if ( gi.Tag_NumForName( edict->s.modelindex, effectPos.c_str() ) >= 0 )
						GetTag( effectPos, &pos, NULL );
					else
						pos = centroid;

					if ( attach )
						attachEffect( effectTikiName, currentEffectPos, effectTime + transportTime );
					else
						SpawnEffect( effectTikiName, pos, angles, effectTime + transportTime );
				}
			}
		}

		if ( animate && animName.length() && animate->HasAnim( animName.c_str() ) )
		{
			animate->RandomAnimate( animName.c_str() );
		}

		if ( immobilize )
		{
			takedamage = DAMAGE_NO;
			flags |= FL_IMMOBILE;
		}

		passEvent = true;
	}
	else if ( effectType == "TransportOut2" )
	{
		str shaderName;
		float transportTime;

		// Get all of the info from the gameplay database

		shaderName    = gpm->getStringValue( gameplayObjectName, "ShaderName" );
		transportTime = gpm->getFloatValue( gameplayObjectName, "TransportTime" );

		CancelEventsOfType( EV_FadeIn );

		edict->s.renderfx &= ~RF_FORCE_ALPHA_EFFECTS;

		setCustomShader( shaderName.c_str() );
		setAlpha( 1.0f );
		edict->s.renderfx |= RF_FORCE_ALPHA;

		event = new Event( EV_FadeNoRemove );
		event->AddFloat( transportTime );
		event->AddFloat( 0.0f );
		ProcessEvent( event );

		event = new Event( EV_DisplayEffect );
		event->AddString( "TransportOut3" );
		event->AddString( effectName );
		PostEvent( event, transportTime );
	}
	else if ( effectType == "TransportOut3" )
	{
		str shaderName;
		int hideFeatures;

		// Get all of the info from the gameplay database

		shaderName    = gpm->getStringValue( gameplayObjectName, "ShaderName" );

		hideFeatures = (int) gpm->getFloatValue( gameplayObjectName, "HideFeatures" );

		if ( hideFeatures )
			showFeaturesForFade();

		if ( shaderName.length() )
		{
			clearCustomShader( shaderName );
		}

		// Finish up the transport out

		event = new Event( EV_EntityRenderEffects );
		event->AddString( "-shadow" );
		ProcessEvent( event );

		takedamage = DAMAGE_YES;
		flags &= ~FL_IMMOBILE;
	}
	else if ( effectType == "TransportIn" )
	{
		str shaderName;
		str soundName;
		str effectPos;
		str currentEffectPos;
		str effectTikiName;
		float effectTime;
		float transportTime;
		int numEffects;
		int immobilize;
		int attach;
		int hideFeatures;

		// Cancel other display events so we don't get any overlap (can't do this because it breaks animations that
		//   have both since animate posts all frame commands un front

		//CancelEventsOfType( EV_DisplayEffect ); 
		clearCustomShader();

		// Get all of the info from the gameplay database

		shaderName = gpm->getStringValue( gameplayObjectName, "ShaderName" );
		soundName = gpm->getStringValue( gameplayObjectName, "SoundName" );
		effectTikiName	= gpm->getStringValue( gameplayObjectName, "EffectName" );
		attach			= (int) gpm->getFloatValue( gameplayObjectName, "AttachEffect" );

		effectPos		= gpm->getStringValue( gameplayObjectName, "EffectPosName" );
		numEffects		= (int) gpm->getFloatValue( gameplayObjectName, "NumEffects" );

		effectTime		= gpm->getFloatValue( gameplayObjectName, "EffectTime" );
		transportTime   = gpm->getFloatValue( gameplayObjectName, "TransportTime" );

		immobilize		= (int) gpm->getFloatValue( gameplayObjectName, "Immobilize" );
		hideFeatures	= (int) gpm->getFloatValue( gameplayObjectName, "HideFeatures" );

		edict->s.renderfx &= ~RF_FORCE_ALPHA_EFFECTS;

		if ( shaderName.length() )
		{
			setCustomShader( shaderName );
		}

		setAlpha( 0.0f );
		edict->s.renderfx |= RF_FORCE_ALPHA;

		event = new Event( EV_FadeIn );
		event->AddFloat( transportTime );
		ProcessEvent( event );

		event = new Event( EV_DisplayEffect );
		event->AddString( "TransportIn2" );
		event->AddString( effectName );
		PostEvent( event, transportTime );

		if ( hideFeatures )
			hideFeaturesForFade();

		if ( edict->s.parent == ENTITYNUM_NONE )
		{
			if ( soundName.length() )
			{
				Sound( soundName );
			}

			if ( effectTikiName.length() > 4 )
			{
				Vector pos;

				currentEffectPos = effectPos;

				for ( i = 0 ; i < numEffects ; i++ )
				{
					if ( !effectPos.length() || effectPos == "centroid" )
						pos = centroid;
					else if ( effectPos == "origin" )
						pos = origin;
					else if ( effectPos == "randombone" )
					{
						int tagNum;

						tagNum = (int) G_Random( gi.NumTags( edict->s.modelindex ) );
						currentEffectPos = gi.Tag_NameForNum( edict->s.modelindex, tagNum );
						
						GetTag( tagNum, &pos, NULL );
					}
					else if ( gi.Tag_NumForName( edict->s.modelindex, effectPos.c_str() ) >= 0 )
						GetTag( effectPos, &pos, NULL );
					else
						pos = centroid;

					if ( attach )
						attachEffect( effectTikiName, currentEffectPos, effectTime + transportTime );
					else
						SpawnEffect( effectTikiName, pos, angles, effectTime + transportTime );
				}
			}
		}

		if ( immobilize )
		{
			takedamage = DAMAGE_NO;
			flags |= FL_IMMOBILE;
		}

		passEvent = true;
	}
	else if ( effectType == "TransportIn2" )
	{
		str shaderName;
		float effectTime;

		// Get all of the info from the gameplay database

		shaderName     = gpm->getStringValue( gameplayObjectName, "ShaderName" );
		effectTime    = gpm->getFloatValue( gameplayObjectName, "EffectTime" );

		CancelEventsOfType( EV_FadeIn );
		edict->s.renderfx &= ~RF_FORCE_ALPHA;

		if ( shaderName.length() )
		{
			setCustomShader( shaderName );
		}

		setAlpha( 1.0f );

		if ( shaderName.length() )
		{
			edict->s.renderfx |= RF_FORCE_ALPHA_EFFECTS;

			event = new Event( EV_FadeNoRemove );
			event->AddFloat( effectTime );
			event->AddFloat( 0.0f );
			ProcessEvent( event );
		}

		event = new Event( EV_DisplayEffect );
		event->AddString( "TransportIn3" );
		event->AddString( effectName );
		PostEvent( event, effectTime  );
	}
	else if ( effectType == "TransportIn3" )
	{
		str shaderName;
		str animName;
		int hideFeatures;

		// Get all of the info from the gameplay database

		shaderName		= gpm->getStringValue( gameplayObjectName, "ShaderName" );
		animName		= gpm->getStringValue( gameplayObjectName, "AnimName" );

		hideFeatures	= (int) gpm->getFloatValue( gameplayObjectName, "HideFeatures" );

		if ( shaderName.length() )
		{
			clearCustomShader( shaderName );
			edict->s.renderfx &= ~RF_FORCE_ALPHA_EFFECTS;
		}

		if ( animate && animName.length() && animate->HasAnim( animName.c_str() ) )
		{
			animate->RandomAnimate( animName.c_str() );
		}

		CancelEventsOfType( EV_FadeNoRemove );

		if ( hideFeatures )
			showFeaturesForFade();

		setAlpha( 1.0f );

		event = new Event( EV_EntityRenderEffects );
		event->AddString( "+shadow" );
		ProcessEvent( event );

		takedamage = DAMAGE_YES;
		flags &= ~FL_IMMOBILE;
	}
	else if ( effectType == "FadeOut" )
	{
		str shaderName;
		str soundName;
		str effectTikiName;
		str effectPos;
		str currentEffectPos;
		float effectTime;
		float fadeTime;
		int numEffects;
		int attach;
		int hideFeatures;

		// Get all of the info from the gameplay database

		shaderName		= gpm->getStringValue( gameplayObjectName, "ShaderName" );
		soundName		= gpm->getStringValue( gameplayObjectName, "SoundName" );
		effectTikiName	= gpm->getStringValue( gameplayObjectName, "EffectName" );
		attach			= (int) gpm->getFloatValue( gameplayObjectName, "AttachEffect" );

		effectPos		= gpm->getStringValue( gameplayObjectName, "EffectPosName" );
		numEffects		= (int) gpm->getFloatValue( gameplayObjectName, "NumEffects" );

		effectTime		= gpm->getFloatValue( gameplayObjectName, "EffectTime" );
		fadeTime		= gpm->getFloatValue( gameplayObjectName, "FadeTime" );
		hideFeatures	= (int) gpm->getFloatValue( gameplayObjectName, "HideFeatures" );

		setCustomShader( shaderName );

		setAlpha( 0.0f );

		edict->s.renderfx |= RF_FORCE_ALPHA_EFFECTS;
		edict->s.renderfx &= ~RF_FORCE_ALPHA;

		if ( effectTime > 0.0f )
		{
			event = new Event( EV_FadeIn );
			event->AddFloat( effectTime );
			ProcessEvent( event );
		}

		event = new Event( EV_DisplayEffect );
		event->AddString( "FadeOut2" );
		event->AddString( effectName );
		PostEvent( event, effectTime  );

		if ( hideFeatures )
			hideFeaturesForFade();

		if ( edict->s.parent == ENTITYNUM_NONE )
		{
			// Play sound

			if ( soundName.length() )
			{
				Sound( soundName );
			}

			// Spawn an effect 

			if ( effectTikiName.length() > 4 )
			{
				Vector pos;

				currentEffectPos = effectPos;

				for ( i = 0 ; i < numEffects ; i++ )
				{
					if ( !effectPos.length() || effectPos == "centroid" )
						pos = centroid;
					else if ( effectPos == "origin" )
						pos = origin;
					else if ( effectPos == "randombone" )
					{
						int tagNum;

						tagNum = (int) G_Random( gi.NumTags( edict->s.modelindex ) );
						currentEffectPos = gi.Tag_NameForNum( edict->s.modelindex, tagNum );
						
						GetTag( tagNum, &pos, NULL );
					}
					else if ( gi.Tag_NumForName( edict->s.modelindex, effectPos.c_str() ) >= 0 )
						GetTag( effectPos, &pos, NULL );
					else
						pos = centroid;

					if ( attach )
						attachEffect( effectTikiName, currentEffectPos, effectTime + fadeTime );
					else
						SpawnEffect( effectTikiName, pos, angles, effectTime + fadeTime );
				}
			}
		}

		passEvent = true;
	}
	else if ( effectType == "FadeOut2" )
	{
		str shaderName;
		float fadeTime;

		// Get all of the info from the gameplay database

		shaderName = gpm->getStringValue( gameplayObjectName, "ShaderName" );
		fadeTime   = gpm->getFloatValue( gameplayObjectName, "FadeTime" );

		CancelEventsOfType( EV_FadeIn );
		edict->s.renderfx &= ~RF_FORCE_ALPHA_EFFECTS;

		setCustomShader( shaderName );
		setAlpha( 1.0f );
		edict->s.renderfx |= RF_FORCE_ALPHA;

		event = new Event( EV_FadeNoRemove );
		event->AddFloat( fadeTime );
		event->AddFloat( 0.0f );
		ProcessEvent( event );

		event = new Event( EV_DisplayEffect );
		event->AddString( "FadeOut3" );
		event->AddString( effectName );
		PostEvent( event, fadeTime  );
	}
	else if ( effectType == "FadeOut3" )
	{
		/* int hideFeatures;

		hideFeatures = gpm->getFloatValue( gameplayObjectName, "HideFeatures" );

		if ( hideFeatures )
			showFeaturesForFade(); */
	}
	else if ( effectType == "FadeIn" )
	{
		str shaderName;
		str soundName;
		str effectTikiName;
		str effectPos;
		str currentEffectPos;
		//float effectTime;
		float fadeTime;
		int numEffects;
		int attach;
		int hideFeatures;

		// Get all of the info from the gameplay database

		shaderName		= gpm->getStringValue( gameplayObjectName, "ShaderName" );
		soundName		= gpm->getStringValue( gameplayObjectName, "SoundName" );
		effectTikiName	= gpm->getStringValue( gameplayObjectName, "EffectName" );
		attach			= (int) gpm->getFloatValue( gameplayObjectName, "AttachEffect" );

		effectPos		= gpm->getStringValue( gameplayObjectName, "EffectPosName" );
		numEffects		= (int) gpm->getFloatValue( gameplayObjectName, "NumEffects" );

		//effectTime   = gpm->getFloatValue( gameplayObjectName, "EffectTime" );
		fadeTime		= gpm->getFloatValue( gameplayObjectName, "FadeTime" );
		hideFeatures	= (int) gpm->getFloatValue( gameplayObjectName, "HideFeatures" );

		setCustomShader( shaderName );

		setAlpha( 0.0f );

		edict->s.renderfx &= ~RF_FORCE_ALPHA_EFFECTS;
		edict->s.renderfx |= RF_FORCE_ALPHA;

		event = new Event( EV_FadeIn );
		event->AddFloat( fadeTime );
		ProcessEvent( event );

		event = new Event( EV_DisplayEffect );
		event->AddString( "FadeIn2" );
		event->AddString( effectName );
		PostEvent( event, fadeTime  );

		if ( hideFeatures )
			hideFeaturesForFade();

		if ( edict->s.parent == ENTITYNUM_NONE )
		{
			// Play sound

			if ( soundName.length() )
			{
				Sound( soundName );
			}

			// Spawn an effect 

			if ( effectTikiName.length() > 4 )
			{
				Vector pos;

				currentEffectPos = effectPos;

				for ( i = 0 ; i < numEffects ; i++ )
				{
					if ( !effectPos.length() || effectPos == "centroid" )
						pos = centroid;
					else if ( effectPos == "origin" )
						pos = origin;
					else if ( effectPos == "randombone" )
					{
						int tagNum;

						tagNum = (int) G_Random( gi.NumTags( edict->s.modelindex ) );
						currentEffectPos = gi.Tag_NameForNum( edict->s.modelindex, tagNum );
						
						GetTag( tagNum, &pos, NULL );
					}
					else if ( gi.Tag_NumForName( edict->s.modelindex, effectPos.c_str() ) >= 0 )
						GetTag( effectPos, &pos, NULL );
					else
						pos = centroid;

					if ( attach )
						attachEffect( effectTikiName, currentEffectPos, fadeTime + fadeTime );
					else
						SpawnEffect( effectTikiName, pos, angles, fadeTime + fadeTime );
				}
			}
		}

		passEvent = true;
	}
	else if ( effectType == "FadeIn2" )
	{
		str shaderName;
		float effectTime;

		// Get all of the info from the gameplay database

		shaderName = gpm->getStringValue( gameplayObjectName, "ShaderName" );
		effectTime   = gpm->getFloatValue( gameplayObjectName, "EffectTime" );

		CancelEventsOfType( EV_FadeIn );

		setAlpha( 1.0f );

		if ( shaderName.length() > 0 )
		{
			setCustomShader( shaderName );

			edict->s.renderfx |= RF_FORCE_ALPHA_EFFECTS;
			edict->s.renderfx |= RF_FORCE_ALPHA;

			event = new Event( EV_FadeNoRemove );
			event->AddFloat( effectTime );
			event->AddFloat( 0.0f );
			ProcessEvent( event );
		}

		event = new Event( EV_DisplayEffect );
		event->AddString( "FadeIn3" );
		event->AddString( effectName );
		PostEvent( event, effectTime  );
	}
	else if ( effectType == "FadeIn3" )
	{
		str shaderName;
		int hideFeatures;

		// Get all of the info from the gameplay database

		shaderName = gpm->getStringValue( gameplayObjectName, "ShaderName" );
		hideFeatures = (int) gpm->getFloatValue( gameplayObjectName, "HideFeatures" );

		CancelEventsOfType( EV_FadeNoRemove );

		edict->s.renderfx &= ~RF_FORCE_ALPHA_EFFECTS;
		edict->s.renderfx &= ~RF_FORCE_ALPHA;

		if ( hideFeatures )
			showFeaturesForFade();

		clearCustomShader( shaderName );
		setAlpha( 1.0f );
	}
	else if ( effectType == "start_invisibility" )
	{
		edict->s.eFlags |= EF_EFFECT_ELECTRIC;
		setAlpha( 0.1f );

		edict->s.renderfx |= RF_FORCE_ALPHA;

		addAffectingViewModes( gi.GetViewModeMask( "forcevisible" ) );

		passEvent = true;
	}
	else if ( effectType == "stop_invisibility" )
	{
		edict->s.eFlags &= ~EF_EFFECT_ELECTRIC;
		setAlpha( 1.0f );

		edict->s.renderfx &= ~RF_FORCE_ALPHA;

		removeAffectingViewModes( gi.GetViewModeMask( "forcevisible" ) );

		passEvent = true;
	}
	else if ( effectType == "electric" )
	{
		edict->s.eFlags |= EF_EFFECT_ELECTRIC;
		passEvent = true;
	}
	else if ( effectType == "noelectric" )
	{
		edict->s.eFlags &= ~EF_EFFECT_ELECTRIC;
		passEvent = true;
	}
	else if ( effectType == "failure" )
	{
		edict->s.eFlags |= EF_BEHAVIOR_FAILURE;
		passEvent = true;
	}
	else if ( effectType == "nofailure" )
	{
		edict->s.eFlags &= ~EF_BEHAVIOR_FAILURE;
		passEvent = true;
	}
	else if ( ( effectType == "transport_out" ) || ( effectType == "transport_in" ) || ( effectType == "borg_transport_out" ) ||
			  ( effectType == "borg_transport_in" ) )
	{
		gi.WDPrintf( "Support for %s will soon be removed please use the new way\n", effectType.c_str() );

		event = new Event( EV_DisplayEffect );

		if ( effectType == "transport_out" )
		{
			event->AddString( "TransportOut" );
			event->AddString( "Federation" );
		}
		else if ( effectType == "transport_in" )
		{
			event->AddString( "TransportIn" );
			event->AddString( "Federation" );
		}
		else if ( effectType == "borg_transport_out" )
		{
			event->AddString( "TransportOut" );
			event->AddString( "Borg" );
		}
		else if ( effectType == "borg_transport_in" )
		{
			event->AddString( "TransportIn" );
			event->AddString( "Borg" );
		}

		ProcessEvent( event );
		return;
	}

	if ( passEvent && bind_info && bind_info->numchildren )
	{
		for( i = 0 ; i < MAX_MODEL_CHILDREN ; i++ )
		{
			if ( bind_info->children[ i ] == ENTITYNUM_NONE )
				continue;

			ent = G_GetEntity( bind_info->children[ i ] );

			if ( ent )
			{
				/* if ( cancelEvents )
				{
					// Cancel other display events so we don't get any overlap

					ent->CancelEventsOfType( EV_DisplayEffect ); 
				} */

				ent->ProcessEvent( *ev );
			}
		}
	}
}

//----------------------------------------------------------------
// Name:			clearDisplayEffects
// Class:			Entity
//
// Description:		Clears all of the display type of effects and sets the alpha back to normal
//
// Parameters:		None
//
// Returns:			None
//----------------------------------------------------------------

void Entity::clearDisplayEffects( void ) 
{
	if ( edict->s.eFlags | EF_EFFECTS )
	{
		edict->s.eFlags &= ~EF_EFFECTS;
		setAlpha( 1.0f );

		edict->s.renderfx &= ~RF_FORCE_ALPHA_EFFECTS;
		edict->s.renderfx &= ~RF_FORCE_ALPHA;
	}
}

void Entity::SpawnEffect( Event *ev ) 
	{
	//const str &name, const Vector &origin, const Vector &angles, float removeTime )
	str tagName;
	str modelName;
	Vector tagPos;
	Vector tagForward;
	Vector tagAngles;
	float removeTime;


	modelName = ev->GetString( 1 );

	tagName = ev->GetString( 2 );
	GetTag( tagName, &tagPos, &tagForward );

	tagAngles = tagForward.toAngles();

	if ( ev->NumArgs() > 2 )
		removeTime = ev->GetFloat( 3 );
	else
		removeTime = 0.0f;

	SpawnEffect( modelName, tagPos, tagAngles, removeTime );
	}

Entity *Entity::SpawnEffect( const str &name, const Vector &origin, const Vector &angles, float removeTime )
{
	Entity *newEntity;
	str modelName;
	int nameLength;

	nameLength = name.length();

	if ( stricmp( name.c_str() + nameLength - 4, ".gdb" ) == 0 )
	{
		str gameplayObjectName;
		GameplayManager *gpm;

		gpm = GameplayManager::getTheGameplayManager();

		gameplayObjectName = name;
		gameplayObjectName.CapLength( nameLength - 4 );

		if ( gpm->hasObject( gameplayObjectName ) )
		{
			modelName = gpm->getStringValue( gameplayObjectName, "ModelName" );
		}
		else
		{
			const char *dash;

			dash = strstr( gameplayObjectName.c_str(), "-" );

			if ( dash )
			{
				gameplayObjectName.CapLength( dash - gameplayObjectName.c_str() );
				gameplayObjectName += "-default";

				if ( gpm->hasObject( gameplayObjectName ) )
				{
					modelName = gpm->getStringValue( gameplayObjectName, "ModelName" );
				}
				else
				{
					gi.WDPrintf( "%s not find in the gameplay database\n", name.c_str() );
					return NULL;
				}
			}
			else
			{
				gi.WDPrintf( "%s not find in the gameplay database\n", name.c_str() );
				return NULL;
			}
		}
	}
	else
	{
		modelName = name;
	}

	newEntity = new Entity( ENTITY_CREATE_FLAG_ANIMATE );

	newEntity->setModel( modelName );

	newEntity->angles = angles;
	newEntity->setAngles();

	newEntity->setOrigin( origin );

	newEntity->setSolidType( SOLID_NOT );

	if ( removeTime > 0.0f )
		newEntity->PostEvent( EV_Remove, removeTime );

	newEntity->CancelEventsOfType( EV_ProcessInitCommands );
	newEntity->ProcessInitCommands( newEntity->edict->s.modelindex );

	newEntity->animate->RandomAnimate( "idle" );

	return newEntity;
}

Entity* Entity::SpawnSound( const str &sound, const Vector &pos, float volume, float removeTime )
{
	Entity *newEntity;
	Vector soundOrigin;
	newEntity = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	newEntity->setOrigin( pos );
	newEntity->setSolidType( SOLID_NOT );

	if ( removeTime > 0.0f )
		newEntity->PostEvent( EV_Remove, removeTime );

	soundOrigin = pos;
	newEntity->CancelEventsOfType( EV_ProcessInitCommands );
	newEntity->ProcessInitCommands( newEntity->edict->s.modelindex );
	newEntity->Sound( sound , CHAN_BODY, volume, -1.0f, &soundOrigin );
	return newEntity;
}

void Entity::attachEffect( Event *ev ) 
	{
	str tagName;
	str modelName;
	//Vector tagPos;
	//Vector tagForward;
	//Vector tagAngles;
	float removeTime;


	modelName = ev->GetString( 1 );

	tagName = ev->GetString( 2 );
	//GetTag( tagName, &tagPos, &tagForward );

	//tagAngles = tagForward.toAngles();

	if ( ev->NumArgs() > 2 )
		removeTime = ev->GetFloat( 3 );
	else
		removeTime = 0.0f;

	attachEffect( modelName, tagName, removeTime );
	}

void Entity::attachEffect( const str &modelName, const str &tagName, float removeTime )
{
	Event *newEvent = new Event( EV_AttachModel );
	newEvent->AddString( modelName );
	newEvent->AddString( tagName );
	newEvent->AddFloat( 1.0f );
	newEvent->AddString( "" );
	newEvent->AddInteger( 0 );
	newEvent->AddFloat( removeTime );
	ProcessEvent( newEvent );
}

void Entity::ForceAlpha( Event *ev )
	{
	if ( ev->NumArgs() == 0 )
		edict->s.renderfx |= RF_FORCE_ALPHA;
	else if ( ev->GetBoolean( 1 ) )
		edict->s.renderfx |= RF_FORCE_ALPHA;
	else
		edict->s.renderfx &= ~RF_FORCE_ALPHA;
	}

void Entity::CreateEarthquake( Event *ev )
   {
	Earthquake *earthquake;
	float duration;
	float magnitude;
	float distance = 0;
	Event *newEvent;


	if ( origin == vec_zero )
	{
		gi.WDPrintf( "Earthquake being started when origin hasn't been set yet in model %s\n", model.c_str() ); 
		return;
	}

	magnitude = ev->GetFloat( 1 );
	duration  = ev->GetFloat( 2 );

	if ( ev->NumArgs() > 2 )
		distance = ev->GetFloat( 3 );

	earthquake = new Earthquake;

	newEvent = new Event( EV_SetOrigin );
	newEvent->AddVector( origin );
	earthquake->ProcessEvent( newEvent );

	newEvent = new Event( EV_Earthquake_SetMagnitude );
	newEvent->AddFloat( magnitude );
	earthquake->ProcessEvent( newEvent );

	newEvent = new Event( EV_Earthquake_SetDuration );
	newEvent->AddFloat( duration );
	earthquake->ProcessEvent( newEvent );

	if ( distance )
		{
		newEvent = new Event( EV_Earthquake_SetDistance );
		newEvent->AddFloat( distance );
		earthquake->ProcessEvent( newEvent );
		}

	earthquake->ProcessEvent( EV_Trigger_Effect );

	earthquake->PostEvent( EV_Remove, duration );
   }
