// GAME-10: Decomposed (core Entity lifecycle, transform, bounds, physics and binding)
//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/entity.cpp           $
// $Revision:: 271                                                           $
//   $Author:: Steven                                                   $
//     $Date:: 10/13/03 9:43a                                  $
//
// Copyright (C) 2002 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Base class for all enities that are controlled by the game.  If you have any
// object that should be called on a periodic basis and it is not an entity,
// then you have to have an dummy entity that calls it.
//
// An entity in the game is any object that is not part of the world.  Any non-world
// object that is visible in the game is an entity, although it is not required that
// all entities be visible to the player.  Some objects are basically just virtual
// constructs that act as an instigator of certain actions, for example, some
// triggers are invisible and cannot be touched, but when activated by other
// objects can cause things to happen.
//
// All entities are capable of receiving messages from the game or from other entities.
// Messages received by an entity may be ignored, passed on to their superclass,
// or acted upon by the entity itself.  The programmer must decide on the proper
// action for the entity to take to any message.  There will be many messages
// that are completely irrelevant to an entity and should be ignored.  Some messages
// may require certain states to exist and if they are received by an entity when
// it these states don't exist may indicate a logic error on the part of the
// programmer or map designer and should be reported as warnings (if the problem is
// not severe enough for the game to be halted) or as errors (if the problem should
// not be ignored at any cost).
//

#include "_pch_cpp.h"
//#include "g_local.h"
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

#include "gameplaymanager.h"

Entity::Entity()
	{
	Setup();
	}

Entity::Entity( int create_flag )
	{
	Setup();

	if ( create_flag & ENTITY_CREATE_FLAG_ANIMATE )
		animate = new Animate( this );

	if ( create_flag & ENTITY_CREATE_FLAG_MOVER )
		mover = new Mover( this );
	}

void Entity::Setup()
	{
	// Pluggable modules

	animate    = NULL;
	mover      = NULL;
	bind_info  = NULL;
	morph_info = NULL;

   edict = level.AllocEdict( this );
	client = edict->client;
	entnum = edict->s.number;
	edict->s.clientNum = ENTITYNUM_NONE ;

   // spawning variables
	spawnflags = level.spawnflags;
   level.spawnflags = 0;

	// rendering variables
	setAlpha( 1.0f );
	setScale( 1.0f );

	// physics variables
   total_delta             = Vector(0, 0, 0);
	mass							= 0;
	gravity						= 1.0;
	groundentity				= NULL;
   groundcontents          = 0;
	velocity						= vec_zero;
	avelocity					= vec_zero;
   edict->clipmask         = MASK_SOLID;

   // bind variables
	edict->s.bindparent = ENTITYNUM_NONE;

   // this is an generic entity
   edict->s.eType = ET_GENERAL;

   setContents( 0 );

   edict->s.parent      = ENTITYNUM_NONE;
   edict->s.pos.trType  = TR_LERP;
   edict->ownerNum      = ENTITYNUM_NONE;

	setOrigin( vec_zero );
   origin.copyTo( edict->s.origin2 );

   setAngles( vec_zero );

	setMoveType( MOVETYPE_NONE );
	setSolidType( SOLID_NOT );

	// Character state
	health		= 0;
	max_health	= 0;
	deadflag		= DEAD_NO;
	flags			= 0;

	// underwater variables
	watertype		= 0;
	waterlevel		= 0;

	// Pain and damage variables
	takedamage				= DAMAGE_NO;
   damage_type          = -1;

   // Surface variables
   numsurfaces    = 0;

   // Light variables
   lightRadius    = 0;

	look_at_me = false;
	projectilesCanStickToMe = true;

	explosionModel = "";

	_affectingViewModes = 0;

	edict->s.infoIcon = 0;

	addAffectingViewModes( gi.GetViewModeClassMask( "entity" ) );
	_groupID = 0;

	damageModSystem = 0;

	_fulltrace = false ;
	useData = 0;
	setTargetPos( "" );

	ObjectProgram = NULL;

	_missionObjective = false;

	_networkDetail = false;
	}

Entity::~Entity()
{
	Container<Entity *> bindlist;
	Entity *ent;
	int num;
	int i;
	
	if ( bind_info )
	{
		// unbind any entities that are bound to me
		// can't unbind within this loop, so make an array
		// and unbind them outside of it.
		num = 0;
		
		for( ent = bind_info->teamchain; ent && ent->bind_info; ent = ent->bind_info->teamchain )
		{
			if ( ent->bind_info->bindmaster == this )
			{
				bindlist.AddObject( ent );
			}
		}
		
		num = bindlist.NumObjects();
		for( i = 1; i <= num; i++ )
		{
			bindlist.ObjectAt( i )->unbind();
		}
		
		bindlist.FreeObjectList();
		
		unbind();
		quitTeam();
		
		detach();
		
		//
		// go through and set our children
		//
		num = bind_info->numchildren;
		for( i = 0; ( i < MAX_MODEL_CHILDREN ) && num; i++ )
		{
			if ( bind_info->children[ i ] == ENTITYNUM_NONE )
			{
				continue;
			}
			ent = G_GetEntity( bind_info->children[ i ] );
			if ( ent )
			{
				ent->PostEvent( EV_Remove, 0.0f );
			}
			num--;
		}
	}
	
	if ( targetname.length() && world )
	{
		world->RemoveTargetEntity( targetname, this );
	}
	
	level.FreeEdict( edict );
	
	// Pluggable modules
	
	if ( animate )
		delete animate;
	
	if ( mover )
		delete mover;
	
	if ( morph_info )
		delete morph_info;
	
	entityVars.ClearList();
	
	if ( damageModSystem )
		delete damageModSystem;
	
	// Note, the ObjectProgram deletion is handled elsewhere

	// Make sure to remove our selves from the extra list if we are a mission objective

	if ( edict->s.missionObjective )
	{
		G_RemoveEntityFromExtraList(entnum);
	}
}

void Entity::SetEntNum
   (
   int num
   )

   {
   if ( edict )
      {
      level.FreeEdict( edict );
      }

   level.spawn_entnum = num;
   level.AllocEdict( this );
	client = edict->client;
	entnum = edict->s.number;
   }

void Entity::setModel( const char *mdl )
{
	str temp;
	
	if ( LoadingSavegame && ( this == world ) )
	{
		// don't set model on the world
		return;
	}
	
	if ( !mdl )
	{
		mdl = "";
	}
	
	// Prepend 'models/' to make things easier
	temp = "";
	if ( ( strlen( mdl ) > 0 ) && !strchr( mdl, '*' ) && strnicmp( "models/", mdl, 7 ) && !strstr( mdl, ".spr" ) )
	{
		temp = "models/";
	}
	temp += mdl;
	
	// we use a temp string so that if model was passed into here, we don't
	// accidentally free up the string that we're using in the process.
	model = temp;
	
	gi.setmodel( edict, model.c_str() );
	
	if ( gi.IsModel( edict->s.modelindex ) )
	{
		Event *ev;
		
		numsurfaces = gi.NumSurfaces( edict->s.modelindex );
		
		if ( !LoadingSavegame )
		{
			CancelEventsOfType( EV_ProcessInitCommands );
			
			ev = new Event( EV_ProcessInitCommands );
			ev->AddInteger( edict->s.modelindex );
			PostEvent( ev, EV_PROCESS_INIT );
		}
		else
		{
			ProcessInitCommands( edict->s.modelindex, true );
		}
	}
	else if ( strstr( mdl, ".spr" ) )
	{
		edict->s.eType = ET_SPRITE;
	}
	
	// Sanity check to see if we're expecting a B-Model
	assert( !( ( edict->solid == SOLID_BSP ) && !edict->s.modelindex ) );
	if ( ( edict->solid == SOLID_BSP ) && !edict->s.modelindex )
	{
		const char *name;
		
		name = getClassID();
		if ( !name )
		{
			name = getClassname();
		}
		gi.WDPrintf( "%s with SOLID_BSP and no model - '%s'(%d)\n", name, targetname.c_str(), entnum );
		
		// Make it non-solid so that the collision code doesn't kick us out.
		setSolidType( SOLID_NOT );
	}
	
	mins = edict->mins;
	maxs = edict->maxs;
	size = maxs - mins;
	edict->radius = size.length() * 0.5f;
	edict->radius2 = edict->radius * edict->radius;
	
	//
	// see if we have a mins and maxs set for this model
	//
	
	if ( gi.IsModel( edict->s.modelindex ) && !mins.length() && !maxs.length() )
	{
		vec3_t tempmins, tempmaxs;
		int animNum;

		animNum = gi.Anim_NumForName( edict->s.modelindex, "idle" );

		if ( animNum >= 0 )
		{
			gi.Frame_Bounds( edict->s.modelindex, animNum, 0, edict->s.scale, tempmins, tempmaxs );
			setSize( tempmins, tempmaxs );
		}

		//vec3_t tempmins, tempmaxs;
		//gi.CalculateBounds( edict->s.modelindex, edict->s.scale, tempmins, tempmaxs );
		//setSize( tempmins, tempmaxs );
	}

	if ( this->isSubclassOf(Player) )
		{
		//If we're a player, we need to reset the statemachine
		Player* player = (Player*)this;

		if ( player )
			{
			player->SetAnim( "stand_idle", legs, true );
			player->SetAnim( "stand_idle", torso, true );
			player->LoadStateTable();
			}
		}
}

// Added to set the weapon view model
void Entity::setViewModel
	(
	const char *mdl
	)

	{
   str temp;

   if ( LoadingSavegame && ( this == world ) )
      {
      // don't set model on the world
      return;
      }

	if ( !mdl )
		{
		mdl = "";
		}

   // Prepend 'models/' to make things easier
   temp = "";
	if ( ( strlen( mdl ) > 0 ) && !strchr( mdl, '*' ) && strnicmp( "models/", mdl, 7 ) && !strstr( mdl, ".spr" ) )
		{
		temp = "models/";
		}
   temp += mdl;

   // we use a temp string so that if model was passed into here, we don't
   // accidentally free up the string that we're using in the process.
   model = temp;

	gi.setviewmodel( edict, model.c_str() );

   if ( gi.IsModel( edict->s.viewmodelindex ) )
      {
  	   Event *ev;

      numsurfaces = gi.NumSurfaces( edict->s.viewmodelindex );

      if ( !LoadingSavegame )
         {
		   CancelEventsOfType( EV_ProcessInitCommands );

         ev = new Event( EV_ProcessInitCommands );
         ev->AddInteger( edict->s.viewmodelindex );
         PostEvent( ev, EV_PROCESS_INIT );
         }
      else
         {
         ProcessInitCommands( edict->s.viewmodelindex, true );
         }
      }
   else if ( strstr( mdl, ".spr" ) )
      {
      edict->s.eType = ET_SPRITE;
      }

	// Sanity check to see if we're expecting a B-Model
	assert( !( ( edict->solid == SOLID_BSP ) && !edict->s.viewmodelindex ) );
	if ( ( edict->solid == SOLID_BSP ) && !edict->s.viewmodelindex )
		{
      const char *name;

      name = getClassID();
      if ( !name )
         {
         name = getClassname();
         }
      gi.WDPrintf( "%s with SOLID_BSP and no model - '%s'(%d)\n", name, targetname.c_str(), entnum );

      // Make it non-solid so that the collision code doesn't kick us out.
      setSolidType( SOLID_NOT );
      }

	mins = edict->mins;
	maxs = edict->maxs;
   size = maxs - mins;
   edict->radius = size.length() * 0.5f;
	edict->radius2 = edict->radius * edict->radius;

   //
   // see if we have a mins and maxs set for this model
   //
   //FIXME
   //We only did this on startup, but with the spawnargs as events it would have to
   //be here.  Do we still need this?  It may cause strange effects.
   /* if ( gi.IsModel( edict->s.viewmodelindex ) && !mins.length() && !maxs.length() )
      {
      vec3_t tempmins, tempmaxs;
      gi.CalculateBounds( edict->s.viewmodelindex, edict->s.scale, tempmins, tempmaxs );
      setSize( tempmins, tempmaxs );
      } */
	}

void Entity::ProcessInitCommandsEvent
	(
	Event *ev
	)

	{
   int index;

   index = ev->GetInteger( 1 );
   ProcessInitCommands( index, false );
	}

void Entity::EventHideModel
	(
	Event *
	)

	{
	hideModel();
	}

void Entity::EventShowModel
	(
	Event *
	)

	{
	showModel();
	}

void Entity::SetTeamEvent
	(
	Event *ev
	)

	{
	if ( !bind_info )
		bind_info = CreateBindInfo();

   bind_info->moveteam = ev->GetString( 1 );
	}

void Entity::setAlpha
	(
	float alpha
	)

	{
	if ( alpha > 1.0f )
		{
		alpha = 1.0f;
		}
	if ( alpha < 0.0f )
		{
		alpha = 0.0f;
		}
   edict->s.alpha = alpha;
	}

void Entity::setScale
	(
	float scale
	)

	{
   edict->s.scale = scale;
	}

void Entity::setSolidType
	(
	solid_t type
	)

	{
	if (
         ( !LoadingSavegame ) &&
         ( type == SOLID_BSP ) &&
         ( this != world ) &&
         (
            !model.length() ||
            (
               ( model[ 0 ] != '*' ) &&
               ( !strstr( model.c_str(), ".bsp" ) )
            )
         )
      )
		{
      error( "setSolidType", "SOLID_BSP entity at x%.2f y%.2f z%.2f with no BSP model", origin[ 0 ], origin[ 1 ], origin[ 2 ] );
		}
	edict->solid = type;

   //
   // set the appropriate contents type
   if ( edict->solid == SOLID_BBOX )
      {
      if ( !getContents() )
   	   setContents( CONTENTS_SOLID );
      }
   else if ( edict->solid == SOLID_NOT )
      {
      if ( getContents() == CONTENTS_SOLID )
   	   setContents( 0 );
      }
   else if ( edict->solid == SOLID_BSP )
      {
      if ( !getContents() )
   	   setContents( CONTENTS_SOLID );
      }

	link();

	edict->svflags &= ~SVF_NOCLIENT;
	if ( hidden() )
		{
		edict->svflags |= SVF_NOCLIENT;
		}
	}

void Entity::setSize
	(
	Vector min,
	Vector max
	)

	{
   Vector delta;

   if ( flags & FL_ROTATEDBOUNDS )
      {
      vec3_t tempmins, tempmaxs;

      //
      // rotate the mins and maxs for the model
      //
	   min.copyTo( tempmins );
	   max.copyTo( tempmaxs );

      CalculateRotatedBounds2( edict->s.mat, tempmins, tempmaxs );

      mins = Vector( tempmins );
      maxs = Vector( tempmaxs );
	   size = max - min;

	   mins.copyTo( edict->mins );
	   maxs.copyTo( edict->maxs );
      edict->radius = size.length() * 0.5;
		edict->radius2 = edict->radius * edict->radius;
      }
   else
      {
      if ( ( min == edict->mins ) && ( max == edict->maxs ) )
         {
         return;
         }

	   mins = min;
	   maxs = max;
	   size = max - min;

	   mins.copyTo( edict->mins );
	   maxs.copyTo( edict->maxs );

      //
      // get the full mins and maxs for this model
      //
      /* if ( gi.IsModel( edict->s.modelindex ) )
         {
         vec3_t fullmins, fullmaxs;
         Vector delta;

         gi.CalculateBounds( edict->s.modelindex, edict->s.scale, fullmins, fullmaxs );

         delta = Vector( fullmaxs ) - Vector( fullmins );
         edict->radius = delta.length() * 0.5f;
			edict->radius2 = edict->radius * edict->radius;
         }
      else */
         {
         edict->radius = size.length() * 0.5;
			edict->radius2 = edict->radius * edict->radius;
         }
      }

	link();
	}

Vector Entity::getLocalVector
	(
	const Vector &vec
	)

	{
	Vector pos;

	pos[ 0 ] = vec * orientation[ 0 ];
	pos[ 1 ] = vec * orientation[ 1 ];
	pos[ 2 ] = vec * orientation[ 2 ];

	return pos;
	}

void Entity::link
	(
	void
	)

	{
	if ( !level._cleanup )
		gi.linkentity( edict );

	absmin = edict->absmin;
	absmax = edict->absmax;
	centroid = ( absmin + absmax ) * 0.5f;
	centroid.copyTo( edict->centroid );

   // If this has a parent, then set the areanum the same
   // as the parent's
   if ( edict->s.parent != ENTITYNUM_NONE )
      {
      edict->areanum = g_entities[ edict->s.parent ].areanum;
      }
	}

void Entity::addOrigin
	(
	const Vector &add
	)

   {
   setOrigin( GetLocalOrigin() + add );
   }

void Entity::setOrigin
	(
   void
	)

   {
   setOrigin( GetLocalOrigin() );
   }

void Entity::setOrigin
	(
	const Vector &org
	)

	{
   Entity * ent;
   int i,num;

	if ( bind_info && bind_info->bindmaster )
		{
      SetLocalOrigin( org );

		if ( bind_info->bind_use_my_angles )
			MatrixTransformVector( GetLocalOrigin(), orientation, origin );
		else
			MatrixTransformVector( GetLocalOrigin(), bind_info->bindmaster->orientation, origin );

      origin += bind_info->bindmaster->origin;
      origin.copyTo( edict->s.netorigin );
		}
   // If entity has a parent, then set the origin as the
   // centroid of the parent, and set edict->s.netorigin
   // as the local origin of the entity which will be used
   // to position this entity on the client.
   else if ( edict->s.parent != ENTITYNUM_NONE )
      {
		orientation_t orient;

      VectorClear( edict->s.netorigin );
      ent = ( Entity * )G_GetEntity( edict->s.parent );

      //ent->GetTag(( edict->s.tag_num & TAG_MASK, &origin );
		ent->GetTag( edict->s.tag_num & TAG_MASK, &orient );

		MatrixTransformVector( edict->s.attach_offset, orient.axis, origin );

		//origin += edict->s.attach_offset;
		origin += orient.origin;

      SetLocalOrigin( vec_zero );
      }
	else
		{
      origin = org;
      SetLocalOrigin( org );
      origin.copyTo( edict->s.netorigin );
		}

   origin.copyTo( edict->s.origin );
   origin.copyTo( edict->currentOrigin );

	link();

	if ( bind_info )
		{
		// Go through and set our children

		num = bind_info->numchildren;
		for( i = 0; ( i < MAX_MODEL_CHILDREN ) && num; i++ )
			{
			if ( bind_info->children[ i ] == ENTITYNUM_NONE )
				{
				continue;
				}
			ent = ( Entity * )G_GetEntity( bind_info->children[ i ] );
			if ( ent )
			{
				ent->setOrigin();
			}
			num--;
			}

		/* for( ent = bind_info->teamchain; ent != NULL; ent = ent->bind_info->teamchain )
			{
			if ( ent->bind_info->teammaster == this )
				ent->setOrigin();
			} */
		}
	}

void Entity::GetRawTag
	(
   int    tagnum,
   orientation_t * orient,
	bodypart_t part
	)

	{
   int anim;

   anim = CurrentAnim(part);

   //If we don't have a valid animation, we can't get a tag
   if ( anim < 0 ) return;

	*orient = gi.Tag_OrientationEx( edict->s.modelindex, CurrentAnim( legs ), CurrentFrame( legs ), tagnum & TAG_MASK, 
			edict->s.scale, edict->s.bone_tag, edict->s.bone_quat, 0, 0, 1.0f, ( edict->s.anim & ANIM_BLEND ) != 0, 
			( edict->s.torso_anim & ANIM_BLEND ) != 0, CurrentAnim( torso ), CurrentFrame( torso ), 0, 0, 1.0f );
   }

qboolean Entity::GetRawTag
	(
	const char *name,
   orientation_t * orient,
	bodypart_t part
	)
	{
   int      tagnum;

   tagnum = gi.Tag_NumForName( edict->s.modelindex, name );

   if ( tagnum < 0 )
      return false;

   GetRawTag( tagnum, orient, part );
   return true;
   }

void Entity::GetTag
	(
   int    tagnum,
   orientation_t * orient
	)

	{
   orientation_t  orn;
   int            i;

   GetRawTag( tagnum, &orn );

   VectorCopy( origin, orient->origin );

   for ( i = 0 ; i < 3 ; i++ )
      {
		VectorMA( orient->origin, orn.origin[i], orientation[i], orient->origin );
	   }
   MatrixMultiply( orn.axis, orientation, orient->axis );
   }

qboolean Entity::GetTag
	(
	const char *name,
   orientation_t * orient
	)
	{
   int      tagnum;

   tagnum = gi.Tag_NumForName( edict->s.modelindex, name );

   if ( tagnum < 0 )
      return false;

   GetTag( tagnum, orient );
   return true;
   }

void Entity::GetTag
	(
   int    tagnum,
	Vector *pos,
	Vector *forward,
	Vector *left,
	Vector *up
	)

	{
   orientation_t orn;

   GetTag( tagnum, &orn);

	if ( pos )
		{
		*pos = Vector( orn.origin );
		}
	if ( forward )
		{
		*forward = Vector( orn.axis[ 0 ] );
		}
	if ( left )
		{
		*left = Vector( orn.axis[ 1 ] );
		}
	if ( up )
		{
		*up = Vector( orn.axis[ 2 ] );
		}
   }

qboolean Entity::GetTag
	(
	const char *name,
	Vector *pos,
	Vector *forward,
	Vector *left,
	Vector *up
	)

	{
   int      tagnum;

   tagnum = gi.Tag_NumForName( edict->s.modelindex, name );

   if ( tagnum < 0 )
      return false;

   GetTag( tagnum, pos, forward, left, up );
   return true;
   }

void Entity::addAngles
   (
   const Vector &add
   )

   {
   if ( bind_info && bind_info->bindmaster )
      {
      setAngles( localangles + add );
      }
   else
      {
      setAngles( angles + add );
      }
   }

void Entity::setAngles
	(
   void
   )

   {
   if ( bind_info && bind_info->bindmaster )
      {
      setAngles( localangles );
      }
   else
      {
      setAngles( angles );
      }
   }

void Entity::setAngles
	(
	const Vector &ang
	)

	{
   Entity * ent;
		
   int num,i;

	angles[ 0 ] = AngleMod( ang[ 0 ] );
	angles[ 1 ] = AngleMod( ang[ 1 ] );
	angles[ 2 ] = AngleMod( ang[ 2 ] );

   localangles = angles;
   if ( bind_info && bind_info->bindmaster )
      {
      float	mat[3][3];
		AnglesToAxis( localangles, mat );
		R_ConcatRotations( mat, bind_info->bindmaster->orientation, orientation );
      MatrixToEulerAngles( orientation, angles );
      }
   else if ( edict->s.parent != ENTITYNUM_NONE  )
		{
		Entity *parent;		
		Vector tagPos;
		Vector tagForward;
		Vector forwardAngles;

		vec3_t tempAxis[3];
		vec3_t tempAxis2[3];
		vec3_t finalAxis[3];
		vec3_t tempForward;
		vec3_t finalForward;		

		parent = ( Entity * )G_GetEntity( edict->s.parent );
		parent->GetTag( edict->s.tag_num , &tagPos , &tagForward );

		
		forwardAngles = tagForward.toAngles();
		forwardAngles.copyTo( tempForward );
		
		AnglesToAxis( tempForward, tempAxis );
		AnglesToAxis( edict->s.attach_angles_offset , tempAxis2 );
		MatrixMultiply( tempAxis2, tempAxis, finalAxis );
		AxisToAngles( finalAxis, finalForward );
		angles = finalForward;		
		
		AnglesToAxis( angles, orientation );

		}
	else
      {
      AnglesToAxis( angles, orientation );
      }

   angles.copyTo( edict->s.netangles );
   angles.copyTo( edict->s.angles );
   angles.copyTo( edict->currentAngles );
	// Fill the edicts matrix
	VectorCopy( orientation[ 0 ], edict->s.mat[ 0 ] );
	VectorCopy( orientation[ 1 ], edict->s.mat[ 1 ] );
	VectorCopy( orientation[ 2 ], edict->s.mat[ 2 ] );

	if (this->isSubclassOf( Player ) )
	{
		Player *player = (Player*)this ;
		player->GetVAngles().copyTo( edict->s.viewangles );
	}
	else
	{
		edict->s.viewangles[0] = 0.0f ;
		edict->s.viewangles[1] = 0.0f ;
		edict->s.viewangles[2] = 0.0f ;
	}

	if ( bind_info )
		{
		// Go through and set our children

		num = bind_info->numchildren;

		for( i = 0 ; (i < MAX_MODEL_CHILDREN) && num ; i++ )
			{
			if ( bind_info->children[i] == ENTITYNUM_NONE )
				continue;
			ent = ( Entity * )G_GetEntity( bind_info->children[i] );
			if ( ent )
			{
				ent->setAngles();
				VectorClear( ent->edict->s.netangles );
			}
			num--;
			}

		/* for( ent = bind_info->teamchain; ent != NULL; ent = ent->bind_info->teamchain )
			{
			if ( ent->bind_info->teammaster == this )
				ent->setAngles();
			} */
		}
	}

qboolean Entity::droptofloor
	(
	float maxfall
	)

	{
	trace_t	trace;
	Vector	end;
   Vector   start;

   //start = origin + Vector( "0 0 1" );
	start = origin;
   end = origin;
	end[ 2 ]-= maxfall;

	trace = G_Trace( start, mins, maxs, end, this, edict->clipmask, false, "Entity::droptofloor" );
	if ( ( trace.fraction == 1.0f ) || trace.startsolid || trace.allsolid || !trace.ent )
		{
		groundentity = world->edict;
		return false;
		}

	setOrigin( trace.endpos );

	groundentity = trace.ent;

	return true;
	}

void Entity::DamageType
   (
   Event *ev
   )

   {
   str damage;
   damage = ev->GetString( 1 );
   if ( damage == "all" )
      {
      damage_type = -1;
      }
   else
      {
      damage_type = MOD_NameToNum( damage );
      }
   }

qboolean Entity::IsTouching
	(
	const Entity *e1
	)

	{
	if ( e1->absmin.x > absmax.x )
		{
		return false;
		}
	if ( e1->absmin.y > absmax.y )
		{
		return false;
		}
	if ( e1->absmin.z > absmax.z )
		{
		return false;
		}
	if ( e1->absmax.x < absmin.x )
		{
		return false;
		}
	if ( e1->absmax.y < absmin.y )
		{
		return false;
		}
	if ( e1->absmax.z < absmin.z )
		{
		return false;
		}

	return true;
	}

void Entity::CheckGround
	(
   void
	)

	{
	Vector	point;
	trace_t	trace;

	if ( flags & ( FL_SWIM | FL_FLY ) )
		{
		return;
		}

	if ( velocity.z > 100.0f )
		{
		groundentity = NULL;
		return;
		}

	// if the hull point one-quarter unit down is solid the entity is on ground
	point = origin;
	point.z -= sv_groundtracelength->value;
	
	trace = G_Trace( origin, mins, maxs, point, this, edict->clipmask, false, "Entity::CheckGround" );

	if (!(trace.surfaceFlags & SURF_TERRAIN))
	{
		point.z = origin.z - 0.25f; // put groundtrace dist back to 0.25f for non-terrain check
		trace = G_Trace( origin, mins, maxs, point, this, edict->clipmask, false, "Entity::CheckGround" );
	}

	// check steepness
	if ( ( trace.plane.normal[ 2 ] <= 0.7f ) && !trace.startsolid )
		{
		groundentity = NULL;
		return;
		}

	groundentity = trace.ent;
	groundplane = trace.plane;
	groundcontents = trace.contents;

	if ( !trace.startsolid && !trace.allsolid )
		{
		setOrigin( trace.endpos );
		velocity.z = 0;
		}
	}

void Entity::Ghost
	(
	Event *
	)

	{
   // Make not solid, but send still send over whether it is hidden or not
	setSolidType( SOLID_NOT );
   edict->svflags &= ~SVF_NOCLIENT;
	}

void Entity::StopSound
	(
	Event *ev
	)

	{
   if (ev->NumArgs() < 1)
      StopSound( CHAN_BODY );
   else
      StopSound( ev->GetInteger( 1 ) );
	}

void Entity::StopSound
	(
	int channel
	)

	{
	gi.StopSound( entnum, channel );
	}

void Entity::SetSize
	(
	Event *ev
	)

	{
	Vector min, max;

   min = ev->GetVector( 1 );
   max = ev->GetVector( 2 );
   setSize( min, max );
   }

void Entity::SetMins
	(
	Event *ev
	)

	{
	Vector min;

   min = ev->GetVector( 1 );
   setSize( min, maxs );
   }

void Entity::SetMaxs
	(
	Event *ev
	)

	{
	Vector max;

   max = ev->GetVector( 1 );
   setSize( mins, max );
   }

void Entity::GetMins
	(
	Event *ev
	)

	{
	ev->ReturnVector( mins );
	}
	
void Entity::GetMaxs
	(
	Event *ev
	)

	{
	ev->ReturnVector( maxs );
	}

void Entity::SetScale
	(
	Event *ev
	)

	{
	setScale( ev->GetFloat( 1 ) );
   }

void Entity::SetAlpha
	(
	Event *ev
	)

	{
	setAlpha( ev->GetFloat( 1 ) );
   }

void Entity::SetOrigin
	(
	Event *ev
	)

	{
	setOrigin( ev->GetVector( 1 ) );
	}

void Entity::GetOrigin
	(
	Event *ev
	)

	{
	ev->ReturnVector( origin );
	}

void Entity::SetAngles
	(
	Event *ev
	)

	{
	setAngles( ev->GetVector( 1 ) );
	}

//-----------------------------------------------------
//
// Name:		GetAngles
// Class:		Entity
//
// Description:	Retrieves the entity's angles
//
// Parameters:	event - event to request the entity's angles
//
// Returns:		None
//-----------------------------------------------------
void Entity::GetAngles(Event* ev)
{
	ev->ReturnVector(angles);
}

Vector Entity::GetControllerAngles
	(
	int num
	)

	{
	Vector controller_angles;

   assert( ( num >= 0 ) && ( num < NUM_BONE_CONTROLLERS ) );

   if ( ( num < 0 ) || ( num >= NUM_BONE_CONTROLLERS ) )
      {
      error( "GetControllerAngles", "Bone controller index out of range (%d)\n", num );
      return vec_zero;
      }

	controller_angles = edict->s.bone_angles[ num ];

   return controller_angles;
   }

void Entity::SetControllerAngles
	(
	int num,
   vec3_t angles
	)

	{
   assert( ( num >= 0 ) && ( num < NUM_BONE_CONTROLLERS ) );

   if ( ( num < 0 ) || ( num >= NUM_BONE_CONTROLLERS ) )
      {
      error( "SetControllerAngles", "Bone controller index out of range (%d)\n", num );
      return;
      }

   VectorCopy( angles, edict->s.bone_angles[ num ] );
   EulerToQuat( edict->s.bone_angles[ num ], edict->s.bone_quat[ num ] );
   }

void Entity::SetControllerAngles
	(
	Event *ev
	)

	{
	int num;
   Vector angles;

	if ( ev->NumArgs() < 2 )
		return;

	num = ev->GetInteger( 1 );
	angles = ev->GetVector( 2 );

	SetControllerAngles( num, angles );
   }

void Entity::SetControllerTag
	(
	int num,
   int tag_num
	)

	{
   assert( ( num >= 0 ) && ( num < NUM_BONE_CONTROLLERS ) );

   if ( ( num < 0 ) || ( num >= NUM_BONE_CONTROLLERS ) )
      {
      error( "SetControllerTag", "Bone controller index out of range (%d)\n", num );
      return;
      }

   edict->s.bone_tag[ num ] = tag_num;
   }

void Entity::Think
	(
	void
	)

	{
	}

void Entity::SetWaterType
   (
   void
   )

   {
   qboolean isinwater;

   watertype = gi.pointcontents( origin, 0 );
	isinwater = watertype & MASK_WATER;

	if ( isinwater )
		{
		waterlevel = 1;
		}
	else
		{
		waterlevel = 0;
		}
   }

void Entity::DamageSkin
   (
   trace_t *,
   float
   )

   {
   /* FIXME : Do we need damage skins?
   int surface;

   // FIXME handle different bodyparts
   surface = trace->intersect.surface;
   if ( !edict->s.surfaces[ surface ] )
		{
      edict->s.surfaces[ surface ]++;
		}
   */
   }

void Entity::SurfaceModelEvent
	(
	Event *ev
	)

	{
   const char * surf_name;
   const char * token;
   int i;

   surf_name = ev->GetString( 1 );

   for ( i = 2; i <= ev->NumArgs() ; i++ )
      {
      token = ev->GetString( i );
      SurfaceCommand( surf_name, token );
      }
	}

void Entity::Gravity
   (
   Event *ev
   )

   {
   gravity = ev->GetFloat( 1 );
   }

void Entity::StationaryEvent
   (
   Event *
   )

	{
	setMoveType( MOVETYPE_STATIONARY );
	}

void Entity::Explosion
   (
   Event *ev
   )

   {
   str expmodel;
	str tag_name;
	//orientation_t orient;
	Vector explosion_origin;

	expmodel = ev->GetString( 1 );
	explosion_origin = origin;

	if ( ev->NumArgs() > 1 )
		{
		tag_name = ev->GetString( 2 );

		//if ( GetRawTag( tag_name.c_str(), &orient, legs ) )
		//	VectorAdd( orient.origin, origin, explosion_origin );

		GetTag( tag_name.c_str(), &explosion_origin );
		}

   ExplosionAttack( explosion_origin, this, expmodel );
   }

void Entity::DropToFloorEvent
   (
   Event *ev
   )

   {
   float range;

	if ( ev->NumArgs() > 0 )
      {
      range = ev->GetFloat( 1 );
      }
   else
      {
      range = WORLD_SIZE;
      }
   if ( !droptofloor( range ) )
      {
      }
	}

//*************************************************************************
//
// BIND code
//
//*************************************************************************

qboolean Entity::isBoundTo
   (
   const Entity *master
   )

   {
   Entity *ent;

	if ( bind_info )
		{
		for( ent = bind_info->bindmaster; ent != NULL; ent = ent->bind_info->bindmaster )
			{
			if ( ent == master )
				{
				return true;
				}
			}
		}

   return false;
   }

void Entity::bind
	(
	Entity *master,
	qboolean use_my_angles
	)

	{
	float  mat[ 3 ][ 3 ];
	float  local[ 3 ][ 3 ];
	Vector ang;

	assert( master );
	if ( !master )
		{
		warning( "bind", "Null master entity" );
		return;
		}

   if ( master == this )
      {
      warning( "bind", "Trying to bind to oneself." );
      return;
      }

	if ( !bind_info )
		bind_info = CreateBindInfo();

   // unbind myself from my master
   unbind();

	bind_info->bindmaster = master;
	edict->s.bindparent = master->entnum;
	bind_info->bind_use_my_angles = use_my_angles;

   // We are now separated from our previous team and are either
   // an individual, or have a team of our own.  Now we can join
   // the new bindmaster's team.  Bindmaster must be set before
   // joining the team, or we will be placed in the wrong position
   // on the team.
   joinTeam( master );

	// calculate local angles
	TransposeMatrix( bind_info->bindmaster->orientation, mat );
	R_ConcatRotations( mat, orientation, local );
	MatrixToEulerAngles( local, ang );
	setAngles( ang );

   setOrigin( getParentVector( GetLocalOrigin() - bind_info->bindmaster->origin ) );

   return;
   }

void Entity::unbind
	(
	void
	)

	{
   Entity *prev;
   Entity *next;
   Entity *last;
   Entity *ent;

	if ( !bind_info || !bind_info->bindmaster )
		return;

	//bindmaster = NULL;

   // Check this GAMEFIX - should it be origin?
	SetLocalOrigin( edict->s.origin );
	localangles = Vector( edict->s.angles );

   if ( !bind_info->teammaster )
      {
      bind_info->bindmaster = NULL;
		edict->s.bindparent = ENTITYNUM_NONE;
      //Teammaster already has been freed
      return;
      }

   // We're still part of a team, so that means I have to extricate myself
   // and any entities that are bound to me from the old team.
   // Find the node previous to me in the team
   prev = bind_info->teammaster;

	for( ent = bind_info->teammaster->bind_info->teamchain; ent && ( ent != this ); ent = ent->bind_info->teamchain )
		{
      prev = ent;
		}

   // If ent is not pointing to me, then something is very wrong.
   assert( ent );
   if ( !ent )
      {
      error( "unbind", "corrupt team chain\n" );
      }

   // Find the last node in my team that is bound to me.
   // Also find the first node not bound to me, if one exists.
   last = this;
   for( next = bind_info->teamchain; next != NULL; next = next->bind_info->teamchain )
      {
      if ( !next->isBoundTo( this ) )
         {
         break;
         }

      // Tell them I'm now the teammaster
      next->bind_info->teammaster = this;
      last = next;
		}

   // disconnect the last member of our team from the old team
   last->bind_info->teamchain = NULL;

   // connect up the previous member of the old team to the node that
   // follow the last node bound to me (if one exists).
   if ( bind_info->teammaster != this )
      {
      prev->bind_info->teamchain = next;
      if ( !next && ( bind_info->teammaster == prev ) )
         {
         prev->bind_info->teammaster = NULL;
         }
      }
   else if ( next )
      {
      // If we were the teammaster, then the nodes that were not bound to me are now
      // a disconnected chain.  Make them into their own team.
		for( ent = next; ent->bind_info->teamchain != NULL; ent = ent->bind_info->teamchain )
         {
         ent->bind_info->teammaster = next;
			}
      next->bind_info->teammaster = next;
	   next->flags &= ~FL_TEAMSLAVE;
      }

   // If we don't have anyone on our team, then clear the team variables.
   if ( bind_info->teamchain )
      {
      // make myself my own team
      bind_info->teammaster = this;
      }
   else
      {
      // no longer a team
      bind_info->teammaster = NULL;
      }

	flags &= ~FL_TEAMSLAVE;
   bind_info->bindmaster = NULL;
	edict->s.bindparent = ENTITYNUM_NONE;
	}

void Entity::EventUnbind
	(
	Event *
	)

	{
	unbind();
	}

void Entity::BindEvent
	(
	Event *ev
	)

	{
	Entity *ent;

	ent = ev->GetEntity( 1 );
	if ( ent )
		{
		bind( ent );
		}
	}

Vector Entity::getParentVector
	(
	const Vector &vec
	)

	{
	Vector pos;

	if ( !bind_info || !bind_info->bindmaster )
		{
		return vec;
		}

	pos[ 0 ] = vec * bind_info->bindmaster->orientation[ 0 ];
	pos[ 1 ] = vec * bind_info->bindmaster->orientation[ 1 ];
	pos[ 2 ] = vec * bind_info->bindmaster->orientation[ 2 ];

	return pos;
	}

//
// Team methods
//

void Entity::joinTeam
	(
	Entity *teammember
	)

	{
	Entity *ent;
   Entity *master;
   Entity *prev;
   Entity *next;

	if ( !bind_info )
		bind_info = CreateBindInfo();

	if ( bind_info->teammaster && ( bind_info->teammaster != this ) )
		{
		quitTeam();
		}

	assert( teammember );
	if ( !teammember )
		{
		warning( "joinTeam", "Null entity" );
		return;
		}

	if ( !teammember->bind_info )
		teammember->bind_info = CreateBindInfo();

	master = teammember->bind_info->teammaster;
	if ( !master )
		{
		master = teammember;
		teammember->bind_info->teammaster = teammember;
      teammember->bind_info->teamchain = this;

      // make anyone who's bound to me part of the new team
      for( ent = bind_info->teamchain; ent != NULL; ent = ent->bind_info->teamchain )
         {
         ent->bind_info->teammaster = master;
         }
      }
   else
      {
      // skip past the chain members bound to the entity we're teaming up with
      prev = teammember;
	   next = teammember->bind_info->teamchain;
      if ( bind_info->bindmaster )
         {
         // if we have a bindmaster, joing after any entities bound to the entity
         // we're joining
	      while( next && (( Entity *)next)->isBoundTo( teammember ) )
		      {
            prev = next;
		      next = next->bind_info->teamchain;
		      }
         }
      else
         {
         // if we're not bound to someone, then put us at the end of the team
	      while( next )
		      {
            prev = next;
		      next = next->bind_info->teamchain;
		      }
         }

      // make anyone who's bound to me part of the new team and
      // also find the last member of my team
      for( ent = this; ent->bind_info->teamchain != NULL; ent = ent->bind_info->teamchain )
         {
         ent->bind_info->teamchain->bind_info->teammaster = master;
         }

    	prev->bind_info->teamchain = this;
      ent->bind_info->teamchain = next;
      }

   bind_info->teammaster = master;
	flags |= FL_TEAMSLAVE;
	}

void Entity::quitTeam
	(
	void
	)

	{
	Entity *ent;

	if ( !bind_info || !bind_info->teammaster )
		{
		return;
		}

	if ( bind_info->teammaster == this )
		{
      if ( !bind_info->teamchain->bind_info->teamchain )
         {
         bind_info->teamchain->bind_info->teammaster = NULL;
         }
      else
         {
		   // make next teammate the teammaster
		   for( ent = bind_info->teamchain; ent; ent = ent->bind_info->teamchain )
			   {
			   ent->bind_info->teammaster = bind_info->teamchain;
			   }
         }

      bind_info->teamchain->flags &= ~FL_TEAMSLAVE;
		}
	else
		{
		assert( flags & FL_TEAMSLAVE );
		assert( bind_info->teammaster->bind_info->teamchain );

		ent = bind_info->teammaster;
		while( ent->bind_info->teamchain != this )
			{
			// this should never happen
			assert( ent->bind_info->teamchain );

			ent = ent->bind_info->teamchain;
			}

		ent->bind_info->teamchain = bind_info->teamchain;

		if ( !bind_info->teammaster->bind_info->teamchain )
			{
			bind_info->teammaster->bind_info->teammaster = NULL;
			}
		}

	bind_info->teammaster = NULL;
	bind_info->teamchain = NULL;
	flags &= ~FL_TEAMSLAVE;
	}

void Entity::EventQuitTeam
	(
	Event *
	)

	{
	quitTeam();
	}

void Entity::JoinTeam
	(
	Event *ev
	)

	{
	Entity *ent;

	ent = ev->GetEntity( 1 );
	if ( ent )
		{
		joinTeam( ent );
		}
	}

qboolean Entity::HitSky
	(
	const trace_t *trace
	)

	{
	assert( trace );
   if ( trace->surfaceFlags & SURF_SKY )
		{
		return true;
		}
	return false;
	}

qboolean Entity::HitSky
	(
	void
	)

	{
	return HitSky( &level.impact_trace );
	}

void Entity::NoLerpThisFrame( void )
{
	gentity_t *checkEdict;

	edict->s.eFlags ^= EF_TELEPORT_BIT;

	// Make sure no one is standing on us

	for( checkEdict = active_edicts.next ; checkEdict != &active_edicts ; checkEdict = checkEdict->next )
	{
		assert( checkEdict );
		assert( checkEdict->inuse );
		
		if ( checkEdict->entity && checkEdict->entity->groundentity == edict )
		{
			checkEdict->entity->groundentity = NULL;
		}
	}
}

void Entity::Postthink
	(
	void
	)

	{
	}

void Entity::VelocityModified
	(
   void
	)
	{
	}

void Entity::Archive( Archiver &arc )
{
	int tempInt;
	qboolean is_archived;
	qboolean true_bool = true;
	qboolean false_bool = false;

	Listener::Archive( arc );

	arc.ArchiveVector( &_localOrigin );

	_lastTouchedList.Archive( arc );

	arc.ArchiveBool( &_fulltrace );
	arc.ArchiveInteger( &_groupID );

	// Don't archive entnum, it will be set elsewhere
	//int					entnum;

	G_ArchiveEdict( arc, edict );

	arc.ArchiveString(&_archetype);
	if(arc.Loading())
	{
		edict->s.archeTypeIndex = gi.archetypeindex(_archetype);
	}

	arc.ArchiveBool( &_missionObjective );
	arc.ArchiveString( &_targetPos );
	arc.ArchiveBool( &_networkDetail );

	if(arc.Loading())
	{
		edict->s.missionObjective = _missionObjective;
		if(_missionObjective == true)
			G_AddEntityToExtraList(entnum);
	}

	// Don't archive client
	//gclient_t			*client;

	arc.ArchiveInteger( &spawnflags );

	arc.ArchiveString( &model );

	if ( arc.Loading() && model.length() )
      setModel( model.c_str() );

	arc.ArchiveVector( &total_delta );
	arc.ArchiveVector( &mins );
	arc.ArchiveVector( &maxs );
	arc.ArchiveVector( &absmin );
	arc.ArchiveVector( &absmax );
	arc.ArchiveVector( &centroid );
	arc.ArchiveVector( &velocity );
	arc.ArchiveVector( &avelocity );
	arc.ArchiveVector( &origin );
	arc.ArchiveVector( &angles );
	arc.ArchiveVector( &size );
	arc.ArchiveInteger( &movetype );
	arc.ArchiveInteger( &mass );
	arc.ArchiveFloat( &gravity );
	for( int i = 0; i < 3; i++ )
	{
		arc.ArchiveVec3( orientation[ i ] );
	}

	arc.ArchiveVector( &localangles );

	if ( arc.Saving() )
	{
		if ( groundentity )
		{
			tempInt = groundentity - g_entities;
		}
		else
		{
			tempInt = -1;
		}
	}

	arc.ArchiveInteger( &tempInt );

	if ( arc.Loading() )
	{
		if ( tempInt == -1 )
		{
			groundentity = NULL;
		}
		else if ( tempInt >= 0 && tempInt < game.maxentities )
		{
			groundentity = &g_entities[ tempInt ];
		}
		else
		{
			arc.FileError( "Entity::Archive: invalid groundentity index %d.", tempInt );
			groundentity = NULL;
		}
	}

	G_ArchiveCPlane( arc, groundplane );
	arc.ArchiveInteger( &groundcontents );

	arc.ArchiveInteger( &numsurfaces );

	arc.ArchiveFloat( &lightRadius );

	arc.ArchiveString( &target );
	arc.ArchiveString( &targetname );
	arc.ArchiveString( &killtarget );

	if ( arc.Loading() )
	{
		// Don't set this here, they are handled in the world
		//SetTargetName( targetname.c_str() );

		// Not needed
		//SetTarget( target.c_str() );
	}

	arc.ArchiveFloat( &health );
	arc.ArchiveFloat( &max_health );
	arc.ArchiveInteger( &deadflag );
	arc.ArchiveInteger( &flags );

	arc.ArchiveInteger( &watertype );
	arc.ArchiveInteger( &waterlevel );

	ArchiveEnum( takedamage, damage_t );
	arc.ArchiveInteger( &damage_type );

	arc.ArchiveBoolean( &look_at_me );
	arc.ArchiveBool( &projectilesCanStickToMe );

	arc.ArchiveString( &explosionModel );

	entityVars.Archive( arc );

	arc.ArchiveUnsigned( &_affectingViewModes );

	arc.ArchiveVector( &watch_offset );

	//  Pluggable modules

	if ( arc.Loading() )
	{
		arc.ArchiveBoolean( &is_archived );
		delete animate;
		animate = NULL;
		if ( is_archived )
		{
			animate = new Animate( this );
			arc.ArchiveObject( animate );
		}

		arc.ArchiveBoolean( &is_archived );
		delete mover;
		mover = NULL;
		if ( is_archived )
		{
			mover = new Mover( this );
			arc.ArchiveObject( mover );
		}

		arc.ArchiveBoolean( &is_archived );
		bind_info.reset();
		if ( is_archived )
		{
			bind_info = CreateBindInfo();
			bind_info->Archive( arc );
		}

		arc.ArchiveBoolean( &is_archived );
		delete morph_info;
		morph_info = NULL;
		if ( is_archived )
		{
			morph_info = CreateMorphInfo();
			morph_info->Archive( arc );
		}
	}
	else
	{
		if ( animate )
		{
			arc.ArchiveBoolean( &true_bool );
			arc.ArchiveObject( animate );
		}
		else
		{
			arc.ArchiveBoolean( &false_bool );
		}

		if ( mover )
		{
			arc.ArchiveBoolean( &true_bool );
			arc.ArchiveObject( mover );
		}
		else
		{
			arc.ArchiveBoolean( &false_bool );
		}

		if ( bind_info )
		{
			arc.ArchiveBoolean( &true_bool );
			bind_info->Archive( arc );
		}
		else
		{
			arc.ArchiveBoolean( &false_bool );
		}

		if ( morph_info )
		{
			arc.ArchiveBoolean( &true_bool );
			morph_info->Archive( arc );
		}
		else
		{
			arc.ArchiveBoolean( &false_bool );
		}
	}

	if ( arc.Saving() )
	{
		if ( ObjectProgram )
		{
			arc.ArchiveBoolean( &true_bool );
			ObjectProgram->Archive( arc );
		}
		else
		{
			arc.ArchiveBoolean( &false_bool );
		}
	}
	else
	{
		arc.ArchiveBoolean( &is_archived );

		if ( is_archived )
		{
			if ( !ObjectProgram )
			{
				ObjectProgram = new Program;
			}
			ObjectProgram->Archive( arc );
		}
		else
		{
			delete ObjectProgram;
			ObjectProgram = NULL;
		}
	}

	// Archiving of the Damage Modification System
	if ( arc.Saving() )
		{
		bool exists;
		int type;
		if ( damageModSystem )
			{
			exists = true;
			arc.ArchiveBool( &exists );

			int numobj = damageModSystem->getModifierList().NumObjects();
			arc.ArchiveInteger( &numobj );
			for ( tempInt = 1; tempInt <= numobj; tempInt++ )
				{
				DamageModifier *dmod = damageModSystem->getModifierList().ObjectAt ( tempInt );
				if ( dmod )
					{
					type = (int)dmod->getType();
					arc.ArchiveInteger( &type );
					dmod->Archive(arc);
					}
				else
					{
					// How did a NULL get in the container??
					assert( 0 );
					}
				}
			}
		else
			{
			exists = false;
			arc.ArchiveBool( &exists );
			}
		}
	else // Loading
	{
		bool exists;
		int numobj, type;
		arc.ArchiveBool( &exists );
		delete damageModSystem;
		damageModSystem = NULL;
		if ( exists )
		{
			damageModSystem = new DamageModificationSystem();
			arc.ArchiveInteger( &numobj );
			for ( tempInt = 1; tempInt <= numobj; tempInt++ )
			{
				arc.ArchiveInteger( &type );
				DamageModifier *newMod = 0;
				switch ( type )
				{
					case TIKI_NAME:
						newMod = new DamageModifierTikiName();
						break;
					case NAME:
						newMod = new DamageModifierName();
						break;
					case GROUP:
						newMod = new DamageModifierGroup();
						break;
					case ACTOR_TYPE:
						newMod = new DamageModifierActorType();
						break;
					case TARGETNAME:
						newMod = new DamageModifierTargetName();
						break;
					case DAMAGE_TYPE:
						newMod = new DamageModifierDamageType();
						break;
				}

				if ( newMod )
				{
					newMod->Archive(arc);

					damageModSystem->addDamageModifier( newMod );
				}
			}
		}
	}

	// Archive the useData member if it exists
	if ( arc.Saving() )
		{
		bool exists = false;
		if ( useData )
			{
			exists = true;
			arc.ArchiveBool( &exists );
			useData->Archive(arc);
			}
		else
			arc.ArchiveBool( &exists );
		}
	else // Loading
		{
		bool exists;
		arc.ArchiveBool( &exists );
		if ( exists )
			{
			useData = std::make_unique<UseData>();
			useData->Archive(arc);
			}
		}

	
}

// Animate interface

int Entity::CurrentFrame
	(
   bodypart_t part
	)

	{
	if ( animate )
		return animate->CurrentFrame( part );
	else
		return 0;
	}

int Entity::CurrentAnim
	(
   bodypart_t part
	)

	{
	if ( animate )
		return animate->CurrentAnim( part );
	else
		return 0;
	}

void Entity::PassToAnimate
	(
	Event *ev
	)

	{
	Event *new_event;

	if ( !animate )
		animate = new Animate( this );

	new_event = new Event( ev );
	animate->ProcessEvent( new_event );
	}

// BindInfo interface

std::unique_ptr<BindInfo> CreateBindInfo( void )
	{
	return std::make_unique<BindInfo>();
	}
