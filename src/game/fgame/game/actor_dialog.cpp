// GAME-03: Decomposed from actor.cpp (dialog nodes, speech, notify flags and items)
//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/actor.cpp                        $
// $Revision:: 557                                                            $
//   $Author:: Steven                                                         $
//     $Date:: 10/13/03 9:43a                                                 $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
// DESCRIPTION:
// Base class for character AI.
//

#include "_pch_cpp.h"
//#include "g_local.h"
#include "actor.h"
#include "behavior.h"
#include "behaviors_general.h"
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
#include "PlayerStart.h"
#include "characterstate.h"
#include "weaputils.h"
#include "player.h"
#include "armor.h"
#include "groupcoordinator.hpp"
#include <qcommon/gameplaymanager.h>
#include "teammateroster.hpp"
#include "talk.hpp"
#include "equipment.h"


Actor *Actor::FindPartActor( const char *name )
	{
	int current_part;
	part_t *part;
	Entity *partent;
	Actor *partact;

	for ( current_part = 1 ; current_part <= parts.NumObjects() ; current_part++ )
		{
		part = &parts.ObjectAt( current_part );

		partent = part->ent;
		partact = (Actor *)partent;

		if ( partact && ( partact->part_name == name ) )
			return partact;
		}

	return NULL;
	}

void Actor::SendCommand( Event *ev )
	{
	str command;
	str part_to_send_to;
	int i;
	part_t *part;
	Actor *partact;

	command = ev->GetString( 1 );
	part_to_send_to = ev->GetString( 2 );

	if ( ( command.length() == 0 ) || ( part_to_send_to.length() == 0 ) )
		return;

	for( i = 1 ; i <= parts.NumObjects(); i++ )
		{
		part = &parts.ObjectAt( i );

		partact = ( Actor * )(Entity *)part->ent;

		if ( partact && ( partact->part_name == part_to_send_to ) )
			{
			partact->command = command;
			}
		}
	}

//***********************************************************************************************
//
// Dialog functions
//
//***********************************************************************************************

qboolean Actor::DialogExists( const str &aliasName	)
	{
	DialogNode_t *dialog_node;
	

	dialog_node = dialog_list;

	while(dialog_node != NULL)
		{
			if ( stricmp(dialog_node->alias_name, aliasName.c_str()) == 0)
				return true;

			dialog_node = dialog_node->next;			
		}
	
	return false;
	}



void Actor::AddDialog( Event *ev )
   {
	DialogNode_t *dialog_node;
	DialogNode_t *new_node;

	new_node = NewDialogNode();

	if (new_node != NULL)
	   {
		// Add the alias name to the dialog
		Q_strncpyz(new_node->alias_name, ev->GetString( 1 ), sizeof(new_node->alias_name));

		// Add all the other parameters to the dialog
		AddDialogParms( new_node, ev );

		if ( dialog_list == NULL )
			{
			// Add the new dialog to this dialog list
			new_node->next = NULL;
			dialog_list = new_node;
			return;
			}

		dialog_node = dialog_list;
		while ( dialog_node->next != NULL )
			{	
			dialog_node = dialog_node->next;			
			}

		// Add the new dialog to this dialog list
		dialog_node->next = new_node;
		new_node->next = NULL;
		return;
   		}
   }



DialogNode_t *Actor::NewDialogNode( void )
   {
   DialogNode_t *dialog_node;

   dialog_node = new DialogNode_t;
   memset( dialog_node, 0 , sizeof( DialogNode_t ) );
	dialog_node->random_percent = 1.0;
	dialog_node->dType = DIALOG_TYPE_NORMAL;
	
   return dialog_node;
   }


void Actor::AddDialogParms( DialogNode_t *dialog_node, Event *ev )
   {
	const char *token;
	int parm_type;
	float temp_float;
	int current_parm;
	int num_parms;


	if ( dialog_node == NULL )
		return;

	current_parm = 2;
	num_parms    = ev->NumArgs();

	// Get all of the parameters

	while( 1 )
		{
		if ( current_parm > num_parms )
			break;

		token = ev->GetString( current_parm );
		current_parm++;

		parm_type = DIALOG_PARM_TYPE_NONE;

		if (stricmp(token, "randompick") == 0)
			dialog_node->random_flag = true;
		else if (stricmp(token, "radiusdialog" ) == 0)
			dialog_node->dType = DIALOG_TYPE_RADIUS;
		else if (stricmp(token, "greetingdialog" ) == 0)
			dialog_node->dType = DIALOG_TYPE_GREETING;
		else if (stricmp(token, "combatdialog" ) == 0)
			dialog_node->dType = DIALOG_TYPE_COMBAT;
		else if (stricmp(token, "playerhas") == 0)
			parm_type = DIALOG_PARM_TYPE_PLAYERHAS;
		else if (stricmp(token, "playerhasnot") == 0)
			parm_type = DIALOG_PARM_TYPE_PLAYERHASNOT;
		else if (stricmp(token, "has") == 0)
			parm_type = DIALOG_PARM_TYPE_HAS;
		else if (stricmp(token, "has_not") == 0)
			parm_type = DIALOG_PARM_TYPE_HASNOT;
		else if (stricmp(token, "depends") == 0)
			parm_type = DIALOG_PARM_TYPE_DEPENDS;
		else if (stricmp(token, "dependsnot") == 0)
			parm_type = DIALOG_PARM_TYPE_DEPENDSNOT;
		else if (stricmp(token, "dependsint") == 0)
			parm_type = DIALOG_PARM_TYPE_DEPENDSINT;
		else if (stricmp(token, "contextinitiator" ) == 0)
			parm_type = DIALOG_PARM_TYPE_CONTEXT_INITIATOR;
		else if (stricmp(token, "contextresponse" ) == 0)
			parm_type = DIALOG_PARM_TYPE_CONTEXT_RESPONSE;	
		else if (stricmp(token, "random") == 0)
			{
			if ( current_parm > num_parms )
				break;

			token = ev->GetString( current_parm );
			current_parm++;

			temp_float = (float)atof(token);

			if ( ( temp_float >= 0.0f ) && ( temp_float <= 1.0f ) )
				dialog_node->random_percent = temp_float;
			else
				gi.WDPrintf("Random percent out of range for dialog (alias %s)\n", dialog_node->alias_name);
			}
		else
			gi.WDPrintf("Unknown parameter for dialog (alias %s)\n", dialog_node->alias_name);

		if (parm_type != DIALOG_PARM_TYPE_NONE)
			{
			if ( current_parm > num_parms )
				break;

			token = ev->GetString( current_parm );
			current_parm++;

			if (dialog_node->number_of_parms < MAX_DIALOG_PARMS)
				{
				Q_strncpyz(dialog_node->parms[dialog_node->number_of_parms].parm, token, sizeof(dialog_node->parms[dialog_node->number_of_parms].parm));
				dialog_node->parms[dialog_node->number_of_parms].type = parm_type;

				if ( parm_type == DIALOG_PARM_TYPE_DEPENDSINT )
					{
					token = ev->GetString( current_parm );
					current_parm++;
					Q_strncpyz( dialog_node->parms[ dialog_node->number_of_parms ].parm2, token, sizeof( dialog_node->parms[ dialog_node->number_of_parms ].parm2 ) );
					}

				dialog_node->number_of_parms++;
				}
			else
				{
				gi.WDPrintf("Too many parms for  dialog (alias %s)\n", dialog_node->alias_name);
				}
			}
		}
   }




void Actor::PlayDialog(	Event *ev )
	{
	Sentient *user = NULL;
	const char *dialog_name = NULL;
	const char *state_name = NULL;
	float volume   = DEFAULT_VOL;
	float min_dist = DEFAULT_MIN_DIST;
	qboolean headDisplay = false;
	bool useTalk = false;

	if (ev->NumArgs() > 0)
	{
		dialog_name = ev->GetString( 1 );
		
		if ( strcmp( dialog_name, "" ) == 0 )
			dialog_name = NULL;
	}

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

	if ( ev->NumArgs() > 3 )
		headDisplay = ev->GetBoolean( 4 );

	if ( ev->NumArgs() > 4 )
		useTalk = ev->GetBoolean( 4 );

	if ( ev->NumArgs() > 5 )
		{
		state_name = ev->GetString( 6 );

		if ( strcmp( state_name, "" ) == 0 )
			state_name = NULL;
		}

	if ( ev->NumArgs() > 6 )
		user = (Sentient *)ev->GetEntity( 7 );

	//Note:  Dialog coming from an event is ALWAYS important, so we want to be able to overide
	//current dialog playing
	PlayDialog( user, volume, min_dist, dialog_name, state_name, headDisplay, useTalk , true );
	}

void Actor::PlayDialog( Sentient *user, float volume, float min_dist, const char *dialog_name, const char *state_name, qboolean headDisplay , bool useTalk , bool important )
{
	str real_dialog;
	char *morph_target_name;
	const char *dialogAnim;
	str dialog_anim;		
	int frame_number;
	int index;
	int morph_channel;
	float dialog_length;		
	float morph_time;	
	float amplitude;
	Event *new_event;
	bool changedAnim;
	
	//First, if we are playing dialog, check if our new dialog is important
	if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) && !important )
		return;
	
	//If we get here, then our dialog IS important, so let's check again if we're playing
	// dialog... If so, then we need to stop our current dialog.
	if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
		StopDialog();

	SetActorFlag( ACTOR_FLAG_USING_HUD,	false );

	if ( dialog_name )
		real_dialog = dialog_name;
	else
		real_dialog = FindDialog( user , DIALOG_TYPE_NORMAL );
	
	if ( !real_dialog.length())
		return;	

	// localize the selected dialog filename
	char localizedDialogName[MAX_QPATH];
	gi.LocalizeFilePath( real_dialog, localizedDialogName );
	
	//Find the Anim to go along with the dialog, if there is one
	dialogAnim = gi.Alias_FindSpecificAnim( edict->s.modelindex , localizedDialogName );
	
	if(dialogAnim)
		dialog_anim = dialogAnim;
	
	if ( dialog_anim.length() > 0 )
	{
		if (gi.Alias_CheckLoopAnim( edict->s.modelindex, localizedDialogName ))
			SetAnim(dialog_anim);			
		else
			SetAnim(dialog_anim, EV_Actor_DialogAnimDone );
	}
	
	
	Sound( str( localizedDialogName ), CHAN_DIALOG, volume, min_dist );
	SetActorFlag( ACTOR_FLAG_DIALOG_PLAYING, true );
	
	dialog_length = gi.SoundLength( localizedDialogName );
	
	dialog_done_time = level.time + dialog_length;
	
	// Add dialog to player
	
	Player *player = GetPlayer( 0 );
	
	if ( player )
	{
		if ( headDisplay )
			{
			player->SetupDialog( this, localizedDialogName );
			SetActorFlag( ACTOR_FLAG_USING_HUD,	true );
			}
		else
			player->SetupDialog( NULL, localizedDialogName );
	}
	
	if ( dialog_length > 0.0f )
	{
		Event *headTwitchEvent;
		
		if ( state_name != NULL && currentState )
		{
			if ( ( mode == ACTOR_MODE_SCRIPT ) || ( mode == ACTOR_MODE_IDLE ) )
			{
				dialog_old_state_name = currentState->getName();
				dialog_state_name = state_name;
				
				Event *idle_event = new Event( EV_Actor_Idle );
				idle_event->AddString( state_name );
				ProcessEvent( idle_event );
			}
		}
		
		index = -1;
		changedAnim = false;
		
		// Start head twitch now
		
		CancelEventsOfType( EV_Actor_SetHeadTwitch );

		headTwitchEvent = new Event( EV_Actor_SetHeadTwitch );
		headTwitchEvent->AddInteger( true );
		ProcessEvent( headTwitchEvent );
		
		// Stop head twitch when dialog is done
		
		headTwitchEvent = new Event( EV_Actor_SetHeadTwitch );
		headTwitchEvent->AddInteger( false );
		PostEvent( headTwitchEvent, dialog_length );
		
		while( 1 )
		{
			morph_target_name = (char *)gi.GetNextMorphTarget( localizedDialogName, &index, &frame_number, &amplitude );
			
			if ( index == -1 || !morph_target_name )
				break;

			// Determine the time we should start this morph
				
			morph_time = frame_number * ( 1.0f / LIP_SYNC_HZ );
			
			// Start 2 frames early
			
			morph_time -= 2.0f * FRAMETIME;
			
			if ( morph_time < 0.0f )
				morph_time = 0.0f;
			
			if ( strnicmp( morph_target_name, "emt_", 4 ) == 0 )
			{
				// Set the emotion

				new_event = new Event( EV_Actor_SetEmotion );
				new_event->AddString( morph_target_name + 4 );
				PostEvent( new_event, morph_time );
			}
			else if ( strnicmp( morph_target_name, "anm_", 4 ) == 0 )
			{
				// Make sure we don't screw things up if we're in TALK_MODE
				if (mode != ACTOR_MODE_TALK  )
				{
					// Change the animation
					new_event = new Event( EV_Actor_Anim );
					new_event->AddString( morph_target_name + 4 );
					PostEvent( new_event, morph_time );
					SetActorFlag(ACTOR_FLAG_PLAYING_DIALOG_ANIM , true );

					changedAnim = true;
				}
			}
			else
			{
				morph_channel = GetMorphChannel( morph_target_name );
				
				new_event = new Event ( EV_Morph );
				
				new_event->AddString( morph_target_name );
				
				if ( morph_channel == MORPH_CHAN_MOUTH )
					amplitude *= _dialogMorphMult;
				
				new_event->AddFloat( amplitude );
				
				if ( morph_channel == MORPH_CHAN_EYES || morph_channel == MORPH_CHAN_LEFT_LID || morph_channel == MORPH_CHAN_RIGHT_LID )
					new_event->AddFloat( 0.10f );
				else if ( morph_channel == MORPH_CHAN_MOUTH )
					new_event->AddFloat( 0.15f );
				else
					new_event->AddFloat( 0.25f );
				
				PostEvent( new_event, morph_time, EVENT_DIALOG_ANIM );
			}
		}
		
		// Make sure the mouth shuts after dialog
		
		new_event = new Event ( EV_Morph );
		
		new_event->AddString( "morph_mouth_base" );
		new_event->AddFloat( 0.0f );
		new_event->AddFloat( 0.10f );
		
		PostEvent( new_event, dialog_length, EVENT_DIALOG_ANIM );
		
		// Send the dialog done event
		
		PostEvent( EV_Actor_DialogDone, dialog_length );			
		
		if ( emotion != "none" )
		{
			new_event = new Event( EV_Actor_SetEmotion );
			new_event->AddString( emotion.c_str() );
			PostEvent( new_event, dialog_length );
		}
		
		// Reset the anim if it has changed
		
		if ( changedAnim )
		{
			new_event = new Event( EV_Actor_Anim );
			new_event->AddString( "idle" );
			PostEvent( new_event, dialog_length );

			Event *clearFlag;
			clearFlag = new Event ( EV_Actor_SetActorFlag );
			clearFlag->AddString( "playingdialoganim" );
			clearFlag->AddInteger( 0 );
			PostEvent( clearFlag , dialog_length );			
		}
		
	}
	else
	{
		SetActorFlag( ACTOR_FLAG_DIALOG_PLAYING, false );
		gi.WDPrintf( "Lip file not found for dialog %s\n", localizedDialogName );
	}

	if(useTalk)
		StartTalkBehavior(user);
}
   

void Actor::PlayRadiusDialog( Sentient* user )
   {
	str real_dialog;

	if ( GetActorFlag( ACTOR_FLAG_RADIUS_DIALOG_PLAYING ) )
		return;
	
	real_dialog = FindDialog( user, DIALOG_TYPE_RADIUS );

	if ( !real_dialog.length() )
		return;

	StopDialog();
	SetActorFlag( ACTOR_FLAG_RADIUS_DIALOG_PLAYING, true );
	PlayDialog( user, DEFAULT_VOL, -1.0f, real_dialog.c_str() , NULL );
	}

void Actor::StopDialog(	Event *ev )
	{
	StopDialog();
	}

void Actor::StopDialog()
   {
	Event *new_event;

	if ( !GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
		return;

	StopSound( CHAN_DIALOG );

	// Stop all facial motion

	CancelEventsOfType( EV_Morph );
	CancelEventsOfType( EV_Unmorph );

	// Undo current morph

	new_event = new Event ( EV_Morph );

	new_event->AddString( "morph_base" );
	new_event->AddFloat( 100.0f );
	new_event->AddFloat( 0.10f );

	ProcessEvent( new_event );

	// Let everything know dialog is done
	CancelEventsOfType( EV_Actor_DialogDone );
	CancelEventsOfType( EV_Actor_BroadcastDialog );
	ProcessEvent( EV_Actor_DialogDone );

	if ( GetActorFlag( ACTOR_FLAG_USING_HUD ) )
	{
		Player *player = GetPlayer( 0 );
		
		if ( player )
		{
			player->ClearDialog();
		}
	}
}


//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Actor::setBranchDialog( void )
{
	Player* player = GetPlayer(0);
	str commandString;
	if( player )
	{
		commandString = "stufftext \"displaybranchdialog ";
		commandString += _branchDialogName;
		commandString += "\"\n";
		gi.SendServerCommand(player->entnum, commandString);
		gi.SendServerCommand(player->entnum, "stufftext \"pushmenu branchdialog\"\n");
	}
}


//-----------------------------------------------------
//
// Name:		
// Class:		
//
// Description:	
//
// Parameters:	
//
// Returns:		
//-----------------------------------------------------
void Actor::clearBranchDialog( void )
{
	_branchDialogName = "";
}


//-----------------------------------------------------
//
// Name:		BranchDialog	
// Class:		Actor
//
// Description:	Displays a branch dialog to the player.
//
// Parameters:	ev - the branch dialog event.
//
// Returns:		
//-----------------------------------------------------
void Actor::BranchDialog(Event* ev)
{
	Player* player = GetPlayer( 0 );
	player->setBranchDialogActor(this);

	_branchDialogName = ev->GetString(1);
	setBranchDialog();
}


void Actor::SetEmotion(	Event *ev )
	{
	Event *new_event;

	// Unmorph the old emotion

	if ( emotion != "none" )
		{
		new_event = new Event( EV_Unmorph );
		new_event->AddString( emotion );
		ProcessEvent( new_event );
		}

	if ( ev->NumArgs() > 0 )
		emotion = ev->GetString( 1 );

	// Morph the new emotion

	if ( emotion != "none" )
		{
		new_event = new Event( EV_Morph );
		new_event->AddString( emotion );
		ProcessEvent( new_event );
		}
	}

void Actor::SetBlink( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_SHOULD_BLINK, ev->GetBoolean( 1 ) );
	}

void Actor::TryBlink( void	)
	{
	float average_blink_time;
	Event *new_event;

	if ( next_blink_time <= level.time )
		{
		if ( emotion == "angry" )
			average_blink_time = 6.0f;
		else if ( emotion == "nervous" )
			average_blink_time = 2.0f;
		else
			average_blink_time = 4.0f;

		new_event = new Event( EV_Morph );
		new_event->AddString( "morph_lid-lshut" );
		new_event->AddFloat( 100.0f );
		new_event->AddFloat( .15f );
		new_event->AddInteger( true );
		ProcessEvent( new_event );

		new_event = new Event( EV_Morph );
		new_event->AddString( "morph_lid-rshut" );
		new_event->AddFloat( 100.0f );
		new_event->AddFloat( .15f );
		new_event->AddInteger( true );
		ProcessEvent( new_event );

		next_blink_time = level.time + average_blink_time + G_CRandom( average_blink_time / 4.0f );
		}
	}

void Actor::SetRadiusDialogRange( Event *ev )
	{
	radiusDialogRange = ev->GetFloat(1);
	}

void Actor::SetSimplifiedThink( Event *ev )
	{
	if ( ( ev->NumArgs() > 0 ) && ( ev->GetBoolean( 1 ) == false ) )
	{
		if ( thinkStrategy != NULL )
			{
			delete thinkStrategy;
			thinkStrategy = NULL;
			}

		thinkStrategy = new DefaultThink();
	}
	else
	{
		if ( thinkStrategy != NULL )
			{
			delete thinkStrategy;
			thinkStrategy = NULL;
			}

		thinkStrategy = new SimplifiedThink( (Actor *)this );
	}

	if ( !thinkStrategy )
		gi.Error( ERR_FATAL, "Actor Could not create thinkStrategy" );

	}

void Actor::SetActorToActorDamageModifier( Event *ev )
	{
	float modifier = ev->GetFloat( 1 );

	if ( modifier > 2.0f ) modifier = 2.0f; //Don't get out of hand
	if ( modifier < 0.0f ) modifier = 0.0f; //That's as low as you can go... we don't want them healing each other

	actor_to_actor_damage_modifier = modifier;

	}

void Actor::ReturnProjectile(	Event *ev )
	{
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;


	if (!incoming_proj) return;
	
	Vector dir = currentEnemy->origin - origin;
	Vector vel = incoming_proj->velocity;

	Vector Angles = dir.toAngles();
	vel*=-1.0f;
	
	incoming_proj->setAngles(Angles);
	incoming_proj->velocity = vel;
	

	}

float Actor::GetDialogRemainingTime( void )
   {
	if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
		{
		return dialog_done_time - level.time;
		}
	else
		{
		return 0;
		}
   }

void Actor::FreeDialogList( void )
   {
	DialogNode_t *dialog_node;

	dialog_node = dialog_list;

	while( dialog_node != NULL )
	   {
		dialog_list = dialog_node->next;

		delete dialog_node;

		dialog_node = dialog_list;
	   }
   }



void Actor::DialogDone( Event *ev )
   {
	SetActorFlag( ACTOR_FLAG_DIALOG_PLAYING, false );
	SetActorFlag( ACTOR_FLAG_RADIUS_DIALOG_PLAYING, false );

	if ( dialog_state_name )
		{
		dialog_state_name = "";

		if ( ( mode != ACTOR_MODE_AI ) && ( mode != ACTOR_MODE_TALK ) )
			{
			if ( dialog_old_state_name.length() )
				SetState( dialog_old_state_name.c_str() );
			}
		}
   }



void Actor::SetMouthAngle( Event *ev )
	{
	int tag_num;
	float angle_percent;
	Vector mouth_angles;


	angle_percent = ev->GetFloat( 1 );

	if ( angle_percent < 0.0f )
		angle_percent = 0.0f;

	if ( angle_percent > 1.0f )
		angle_percent = 1.0f;

	tag_num = gi.Tag_NumForName( edict->s.modelindex, "tag_mouth" );

	if ( tag_num != -1 )
		{
		SetControllerTag( ACTOR_MOUTH_TAG, tag_num );

		mouth_angles = vec_zero;
		mouth_angles[PITCH] = max_mouth_angle * angle_percent;

		SetControllerAngles( ACTOR_MOUTH_TAG, mouth_angles );
		}
	}

void Actor::DialogAnimDone( Event *ev )
	{
	SetAnim( "idle" );
	}

//***********************************************************************************************
//
// Mode functions
//
//***********************************************************************************************


qboolean Actor::ModeAllowed( int new_mode )
	{
	if ( deadflag && ( actortype != IS_INANIMATE ) )
		return false;

	if ( ( new_mode == ACTOR_MODE_SCRIPT ) || ( new_mode == ACTOR_MODE_IDLE ) )
		{
		if ( ( mode == ACTOR_MODE_AI ) || ( mode == ACTOR_MODE_TALK ) )
			return false;
		}
	else if ( new_mode == ACTOR_MODE_TALK )
		{
		//Check if we're already speaking
		if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) )
			return false;

		if ( /*( mode == ACTOR_MODE_AI ) ||*/ ( mode == ACTOR_MODE_TALK ) || ( actortype == IS_ENEMY ) || !GetActorFlag( ACTOR_FLAG_ALLOW_TALK ) ||
			  !dialog_list || level.cinematic )
			return false;
		}

	return true;
	}

void Actor::StartMode( int new_mode )
	{
	if ( new_mode == ACTOR_MODE_TALK )
		{
		SaveMode();
		CancelEventsOfType( EV_Actor_EndBehavior );
		CancelEventsOfType( EV_Actor_EndHeadBehavior );
		CancelEventsOfType( EV_Actor_EndEyeBehavior );
		CancelEventsOfType( EV_Actor_EndTorsoBehavior );
		RemoveAnimDoneEvent();
		}

	mode = new_mode;
	}

void Actor::EndMode( void )
	{
	str currentanim;

	if ( mode == ACTOR_MODE_AI )
		{
		if ( GetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH ) && max_boss_health )
			{
			char bosshealth_string[20];
			snprintf( bosshealth_string, sizeof( bosshealth_string ), "%.5f", 0.0 );
			gi.cvar_set( "bosshealth", bosshealth_string );
			}

		mode = ACTOR_MODE_IDLE;
		ProcessEvent( EV_Actor_Idle );

		if ( currentState )
			{
			currentanim = currentState->getLegAnim( *this, &conditionals );

			if ( currentanim.length() && ( currentanim != animname ) )
				SetAnim( currentanim, EV_Anim_Done );							
			}

		enemyManager->ClearCurrentEnemy();
		}
	else if ( mode == ACTOR_MODE_TALK )
		{
		next_player_near = level.time + 5.0f;
		RestoreMode();
		}
	}

void Actor::SaveMode( void )
	{
	if ( mode == ACTOR_MODE_IDLE )
		{
		saved_mode       = ACTOR_MODE_IDLE;

		if ( currentState )
			saved_state_name = currentState->getName();
		else
			saved_state_name = "";
		}
	else if ( mode == ACTOR_MODE_AI )
		{
		saved_mode = ACTOR_MODE_AI;

		if ( currentState )
			saved_state_name = currentState->getName();
		else
			saved_state_name = "";
			
		}
	else if ( mode == ACTOR_MODE_SCRIPT )
		{
		saved_mode            = ACTOR_MODE_SCRIPT;
		saved_behavior        = behavior;
		saved_headBehavior    = headBehavior;
		saved_eyeBehavior     = eyeBehavior;
		saved_torsoBehavior   = torsoBehavior;
		saved_scriptthread    = scriptthread;		
		saved_anim_name       = animname;
		saved_anim_event_name = last_anim_event_name;

		//Reset Eyes and Head if they're f'd up.
		if(headBehavior)
			headBehavior->End(*this);
		
		if(eyeBehavior)
			eyeBehavior->End(*this);

		if(torsoBehavior)
			torsoBehavior->End(*this);

		behavior      = NULL;
		headBehavior  = NULL;
		eyeBehavior   = NULL;
		torsoBehavior = NULL;
		scriptthread  = NULL;		
		}
	else
		{
		gi.WDPrintf( "Can't saved specified mode: %d\n", mode );
		}
	}

void Actor::RestoreMode( void )
	{
	Event *idle_event;

	if ( saved_mode == ACTOR_MODE_IDLE )
		{
		mode = ACTOR_MODE_IDLE;

		idle_event = new Event( EV_Actor_Idle );
		idle_event->AddString( saved_state_name );
		ProcessEvent( idle_event );		
		}
	if ( saved_mode == ACTOR_MODE_AI )
		{
		mode = ACTOR_MODE_AI;

		SetState( saved_state_name );
		}
	else if ( saved_mode == ACTOR_MODE_SCRIPT )
		{
		StartMode( ACTOR_MODE_SCRIPT );

		behavior     = saved_behavior;
		headBehavior = saved_headBehavior;
		eyeBehavior  = saved_eyeBehavior;
		torsoBehavior = saved_torsoBehavior;
		scriptthread = saved_scriptthread;
		
		if ( saved_behavior )
			currentBehavior = saved_behavior->getClassname();
		else
			currentBehavior = "";
/*
		if ( saved_headBehavior )
			currentHeadBehavior = saved_headBehavior->getClassname();
		else
			currentHeadBehavior = "";
		
		if ( saved_eyeBehavior )
			currentEyeBehavior = saved_eyeBehavior->getClassname();
		else
			currentEyeBehavior = "";
*/
		if ( saved_torsoBehavior )
			currentTorsoBehavior = saved_torsoBehavior->getClassname();
		else
			currentTorsoBehavior = "";

		if ( saved_anim_event_name.length() )
			{
			Event *event = new Event( saved_anim_event_name.c_str() );
			SetAnim( saved_anim_name, event );
			}
		else
			SetAnim( saved_anim_name );
		}
	else
		{
		gi.WDPrintf( "Can't restore specified mode: %d\n", saved_mode );
		}

	saved_mode = ACTOR_MODE_NONE;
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


//***********************************************************************************************
//
// General functions
//
//***********************************************************************************************

void Actor::IgnorePainFromActors( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_IGNORE_PAIN_FROM_ACTORS, true );
	}

void Actor::UpdateBossHealth( Event *ev )
	{
	bool update = true;
	bool forceBar = false;

	if ( ev->NumArgs() > 0 )
		update = ev->GetBoolean( 1 );

	if ( ev->NumArgs() > 1 )
		forceBar = ev->GetBoolean( 2 );

	if ( !update && GetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH ) )
		{
		char bosshealth_string[20];
		snprintf( bosshealth_string, sizeof( bosshealth_string ), "%.5f", 0.0 );
		gi.cvar_set( "bosshealth", bosshealth_string );
		}	

	SetActorFlag( ACTOR_FLAG_UPDATE_BOSS_HEALTH, update );
	SetActorFlag( ACTOR_FLAG_FORCE_LIFEBAR , forceBar );

	}

void Actor::SetMaxBossHealth( Event *ev )
	{
	max_boss_health = ev->GetFloat( 1 );
	}

void Actor::TouchTriggers( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_TOUCH_TRIGGERS, ev->GetBoolean( 1 ) );
	}

void Actor::IgnoreWater( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_IGNORE_WATER, ev->GetBoolean( 1 ) );
	}

void Actor::SetNotAllowedToKill( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_ALLOWED_TO_KILL, false );
	}

void Actor::IgnorePlacementWarning( Event *ev )
	{
	str warning;

	warning = ev->GetString( 1 );

	if ( warning == "stuck" )
		SetActorFlag( ACTOR_FLAG_IGNORE_STUCK_WARNING, true );
	else if ( warning == "off_ground" )
		SetActorFlag( ACTOR_FLAG_IGNORE_OFF_GROUND_WARNING, true );
	}

void Actor::SetTargetable( Event *ev )
	{
	qboolean targetable;

	targetable = ev->GetBoolean( 1 );

	SetActorFlag( ACTOR_FLAG_TARGETABLE, targetable );
	}

qboolean Actor::CanTarget( void ) const
	{
	return GetActorFlag( ACTOR_FLAG_TARGETABLE );
	}

void Actor::SetSpawnChance( Event *ev )
	{
	spawn_chance = ev->GetFloat( 1 );
	}

void Actor::AddSpawnItem( Event *ev )
	{
	str spawn_item_name;

	spawn_item_name = ev->GetString( 1 );

	spawn_items.AddObject( spawn_item_name );
	}

void Actor::ClearSpawnItems( Event *ev )
	{
	spawn_items.ClearObjectList();
	}

void Actor::SpawnItems( void )
	{
	int number_of_spawn_items;
	int i;
	qboolean spawn_random = false;
	str spawn_item_name;
	Player *player;
	float health_chance;
	//float water_chance;
	float plasma_chance;
	float bullets_chance;
	float player_health;
	int player_plasma;
	int player_bullets;

	if ( spawn_chance == 0.0f ) return ;

	number_of_spawn_items = spawn_items.NumObjects();

	// Spawn in all of the items in the spawn_item list

	if ( (number_of_spawn_items) && (G_Random( 100.0f) < spawn_chance) )
		{
		for( i = 1 ; i <= number_of_spawn_items ; i++ )
			{
			spawn_item_name = spawn_items.ObjectAt( i );

			if ( spawn_item_name == "random" )
				spawn_random = true;
			else
				SpawnItem( spawn_item_name );
			}
		}
	else
		{
		spawn_random = true;
		}

	// See if we should spawn a random item

	if ( spawn_random )
		{
		if ( G_Random( 100.0f ) < spawn_chance )
			{
			// Set up default chances

			health_chance  = 1.0f;
			//water_chance   = 1.0f;
			plasma_chance  = 1.0f;
			bullets_chance = 1.0f;

			// See what he player needs

			player = (Player *)g_entities[ 0 ].entity;

			player_health  = player->health;
			player_plasma  = player->AmmoCount( "Plasma" );
			player_bullets = player->AmmoCount( "Bullet" );

			// See if the player is low on health

			if ( player_health <= 50.0f )
				health_chance *= ( 60.0f - player_health ) / 10.0f;

			if ( player_plasma <= 20.0f )
				plasma_chance *= ( 30.0f - player_plasma ) / 10.0f;

			if ( player_bullets <= 50.0f )
				bullets_chance *= ( 60.0f - player_bullets ) / 10.0f;

			}
		}
	}

void Actor::SpawnItem( const str &spawn_item_name )
	{
	SpawnArgs      args;
	Entity *ent;
	Item *item;


	args.setArg( "model", spawn_item_name );
	ent = args.Spawn();

	if ( !ent || !ent->isSubclassOf( Item ) )
		return;

	item = (Item *)ent;

	item->setOrigin( centroid );

	item->ProcessPendingEvents();

	item->PlaceItem();
	item->setOrigin( centroid );
	item->velocity = Vector( G_CRandom( 100.0f ), G_CRandom( 100.0f ), 200.0f + G_Random( 200.0f ) );
	item->edict->clipmask = CONTENTS_SOLID | CONTENTS_PLAYERCLIP;

	// Give the new item a targetname

	item->targetname = targetname;
	item->targetname += "_item";

	item->SetTargetName( item->targetname );
	}

qboolean Actor::CanJump( void )
	{
	return ( animate->HasAnim( "jump" ) && animate->HasAnim( "fall" ) && animate->HasAnim( "land" ) );
	}

void Actor::SetUseGravity( Event *ev )
	{
	qboolean use_gravity = (qboolean) gravity ;

	if (ev->NumArgs() > 0 )
		{
		use_gravity = ev->GetBoolean( 1 );
		}
	else
		gi.WDPrintf( "SetUseGravity missing boolean argument.  Currently set to %d\n", gravity);

	SetActorFlag( ACTOR_FLAG_USE_GRAVITY, use_gravity );

	if ( use_gravity )
		gravity = 1;
	else
		gravity = 0;
	}

void Actor::SetAllowFall( Event *ev )
	{
	qboolean allow_fall;

	if ( ev->NumArgs() > 0 )
		allow_fall = ev->GetBoolean( 1 );
	else
		allow_fall = true;

	SetActorFlag( ACTOR_FLAG_ALLOW_FALL, allow_fall );
	}

void Actor::SetHaveThing( Event *ev )
	{
	int thing_number;
	qboolean thing_bool;

	thing_number = ev->GetInteger( 1 );
	thing_bool   = ev->GetBoolean( 2 );

	SetHaveThing ( thing_number , thing_bool );
	}

void Actor::SetHaveThing( int thing_number, qboolean thing_bool )
	{
	switch( thing_number )
		{
		case 1 :
			SetActorFlag( ACTOR_FLAG_HAS_THING1, thing_bool );
			break;
		case 2 :
			SetActorFlag( ACTOR_FLAG_HAS_THING2, thing_bool );
			break;
		case 3 :
			SetActorFlag( ACTOR_FLAG_HAS_THING3, thing_bool );
			break;
		case 4 :
			SetActorFlag( ACTOR_FLAG_HAS_THING4, thing_bool );
			break;
		default :
			gi.WDPrintf( "Has thing %d out of range\n", thing_number );
			return;
		}
   }

void Actor::SetStickToGround( const bool stick )
{
	movementSubsystem->SetStickToGround( stick );
}

void Actor::SetStickToGround( Event *ev )
{
	movementSubsystem->SetStickToGround( ev->GetBoolean( 1 ) );
}

const bool Actor::GetStickToGround( void ) const
{
	return movementSubsystem->GetStickToGround();
}

void Actor::SetActorFlag( int flag, qboolean flag_value )
	{
	unsigned int *flags;
	int index;
	int bit = 0;

	if ( flag > ACTOR_FLAG_MAX )
		{
		gi.WDPrintf( "Actor flag %d out of range\n", flag );
		return;
		}

	index = flag / 32;

	switch( index )
		{
		case 0 :
			flags = &actor_flags1;
			bit = flag;
			break;
		case 1 :
			flags = &actor_flags2;
			bit = flag - 32;
			break;
		case 2 :
			flags = &actor_flags3;
			bit = flag - 64;
			break;
		case 3 :
			flags = &actor_flags4;
			bit = flag - 96;
			break;

		default :
			gi.WDPrintf( "Actor flag %d out of range\n", flag );
			return;
		}

	if ( flag_value )
		*flags |= 1 << bit;
	else
		*flags &= ~( 1 << bit );
	}

void Actor::SetActorFlag( const str &flag_name , qboolean flag_value )
	{
	int flag;
	flag = ActorFlag_string_to_int( flag_name );

	SetActorFlag( flag, flag_value );
	}

void Actor::SetActorFlag( Event *ev )
	{
	str flag_name;
	int flag;
	qboolean flag_bool;

	flag_name = ev->GetString(1);
	flag_bool = ev->GetBoolean(2);

	flag = ActorFlag_string_to_int( flag_name );
	
	SetActorFlag( flag, flag_bool );	

	}

qboolean Actor::GetActorFlag( const str &flag_name ) const
   {
   int flag;
   flag = ActorFlag_string_to_int( flag_name );

   return GetActorFlag( flag );
   }

qboolean Actor::GetActorFlag( int flag ) const
	{
	const unsigned int *flags;
	int index;
	int bit = 0;

	if ( flag > ACTOR_FLAG_MAX )
		{
		gi.WDPrintf( "Actor flag %d out of range\n", flag );
		return false;
		}

	index = flag / 32;

	switch( index )
		{
		case 0 :
			flags = &actor_flags1;
			bit = flag;
			break;
		case 1 :
			flags = &actor_flags2;
			bit = flag - 32;
			break;
		case 2 :
			flags = &actor_flags3;
			bit = flag - 64;
			break;
		case 3:
			flags = &actor_flags4;
			bit = flag - 96;
			break;

		default :
			gi.WDPrintf( "Actor flag %d out of range\n", flag );
			return false;
		}

	if ( *flags & ( 1 << bit ) )
		return true;
	else
		return false;
	}


void Actor::SetNotifyFlag( int flag, qboolean flag_value )
	{
	unsigned int *flags;
	int index;

	if ( flag > NOTIFY_FLAG_MAX )
		{
		gi.WDPrintf( "Actor flag %d out of range\n", flag );
		return;
		}

	index = flag / 32;

	switch( index )
		{
		case 0 :
			flags = &notify_flags1;
			break;

		default :
			gi.WDPrintf( "Notify flag %d out of range\n", flag );
			return;
		}

	if ( flag_value )
		*flags |= 1 << flag;
	else
		*flags &= ~( 1 << flag );
	}

void Actor::SetNotifyFlag( const str &flag_name , qboolean flag_value )
	{
	int flag;
	flag = NotifyFlag_string_to_int( flag_name );

	SetNotifyFlag( flag, flag_value );
	}

void Actor::SetNotifyFlag( Event *ev )
	{
	str flag_name;
	int flag;
	qboolean flag_bool;

	flag_name = ev->GetString(1);
	flag_bool = ev->GetBoolean(2);

	flag = NotifyFlag_string_to_int( flag_name );
	
	SetNotifyFlag( flag, flag_bool );	

	}

qboolean Actor::GetNotifyFlag( int flag )
	{
	unsigned int *flags;
	int index;

	if ( flag > NOTIFY_FLAG_MAX )
		{
		gi.WDPrintf( "Actor flag %d out of range\n", flag );
		return false;
		}

	index = flag / 32;

	switch( index )
		{
		case 0 :
			flags = &notify_flags1;
			break;

		default :
			gi.WDPrintf( "Notify flag %d out of range\n", flag );
			return false;
		}

	if ( *flags & ( 1 << flag ) )
		return true;
	else
		return false;
	}




void Actor::SetBounceOff( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_BOUNCE_OFF, true );
	}

void Actor::BounceOffEvent( Event *ev )
	{
	Vector object_origin;
	Vector object_angles;

	if ( bounce_off_effect.length() )
		{
		object_origin = ev->GetVector( 1 );

		//Calculate Angles as being a Vector from the centroid to point of impact;
		object_angles = object_origin - centroid;
		object_angles.toAngles();

		SpawnEffect( bounce_off_effect , object_origin, object_angles , 5.0f );		
		}
	}

void Actor::SetBounceOffEffect( Event *ev )
	{
	bounce_off_effect = ev->GetString( 1 );
	}

void Actor::GotoNextStage( Event *ev )
	{
	stage++;
	}

void Actor::GotoPrevStage( Event *ev )
	{
	stage--;

	if ( stage < 1 )
		stage = 1;
	}

void Actor::GotoStage( Event *ev )
	{
	stage = ev->GetInteger( 1 );
	}


//--------------------------------------------------------------
//
// Name:			GetStage
// Class:			Actor
//
// Description:		Added so the scripters can access the current stage
//					of this actor.
//
// Parameters:		Event *ev -- not used
//
// Returns:			None (stage number via event)
//
//--------------------------------------------------------------
void Actor::GetStage( Event *ev )
	{
	ev->ReturnFloat( (float)stage );
	}

void Actor::NotifyOthersAtDeath( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_NOTIFY_OTHERS_AT_DEATH, true );
	}

void Actor::NotifyOthersOfDeath( void )
	{
	int i;
	Actor *act;

	for( i = 1; i <= ActiveList.NumObjects(); i++ )
      {
      act = ActiveList.ObjectAt( i );

		//if ( name.length() && name == act->name && Vector( act->origin - origin ).length() < 1000 )
		if ( name.length() && ( name == act->name ) )
			act->AddStateFlag( STATE_FLAG_OTHER_DIED );
		}
	}

void Actor::Pickup( Event *ev )
   {
	str tag_name;
	int tag_num;
	Vector new_angles;

	tag_name = ev->GetString( 1 );
	tag_num  = gi.Tag_NumForName( edict->s.modelindex, tag_name.c_str() );

	new_angles = Vector(0, 0, 0);

	if ( pickup_ent )
		{
		pickup_ent->setAngles( new_angles );
		pickup_ent->attach( entnum, tag_num );
		}
	}

void Actor::Throw( Event *ev )
   {
	int i;
	int num;
	Entity *child;
	Vector pos;
	Vector forward;
	str tag_name;
	int tag_num;


	tag_name = ev->GetString( 1 );
	tag_num  = gi.Tag_NumForName( edict->s.modelindex, tag_name.c_str() );


	if ( bind_info )
		{
		for ( i=0,num = bind_info->numchildren; i < MAX_MODEL_CHILDREN; i++ )
			{
			if ( bind_info->children[i] == ENTITYNUM_NONE )
				{
				continue;
				}

			child = ( Entity * )G_GetEntity( bind_info->children[i] );

			if ( child->edict->s.tag_num == tag_num )
				{
				child->detach();

				child->setSolidType( SOLID_BBOX );

				child->setAngles( angles );

				child->groundentity = NULL;

				tag_num = gi.Tag_NumForName( edict->s.modelindex, tag_name.c_str() );
				GetTag( tag_num, &pos, &forward );

				child->velocity = orientation[0];
				child->velocity *= 500.0f;

				child->velocity.z = 400.0f;
				}

			num--;

			if ( !num )
				break;
			}
		}
	}

void Actor::SolidMask( Event *ev )
	{
	edict->clipmask = MASK_MONSTERSOLID;
	}

void Actor::IgnoreMonsterClip( Event *ev )
	{
	edict->clipmask &= ~CONTENTS_MONSTERCLIP;
	}

void Actor::NotSolidMask( Event *ev )
	{
	edict->clipmask = MASK_SOLID;
	}

void Actor::NoMask( Event *ev )
	{
	edict->clipmask = 0;
	}

void Actor::ResetMoveDir( Event *ev )
   {
   Vector newForward;
   angles.AngleVectors( &newForward );

   movementSubsystem->setMoveDir( newForward );
   }

void Actor::SetMask( Event *ev )
	{
	str mask_name;

	mask_name = ev->GetString( 1 );

	if ( mask_name == "monstersolid" )
		edict->clipmask = MASK_MONSTERSOLID;
	else if ( mask_name == "deadsolid" )
		edict->clipmask = MASK_DEADSOLID;
	else if ( mask_name == "none" )
		edict->clipmask = 0;
	else if ( mask_name == "pathsolid" )
		edict->clipmask = MASK_PATHSOLID;
	else
		gi.WDPrintf( "Unknown mask name - %s\n", mask_name.c_str() );
	}

void Actor::setSize( Vector min, Vector max )
	{
   Sentient::setSize( min * edict->s.scale, max * edict->s.scale );
   }

void Actor::SetHealth( Event *ev	)
	{
	health = ev->GetFloat( 1 ); //* edict->s.scale

   if (max_health < health )
		{
		max_health = health;
		}
	
	}

void Actor::SetMaxHealth( Event *ev	)
	{
	max_health = ev->GetFloat( 1 ); // * edict->s.scale;
	}

void Actor::SetVar( Event *ev	)
	{
	StateVar *checkVar = 0;
	str varName			 = ev->GetString(1);
	str varValue		 = ev->GetString(2);
	
	//First Check if we already have the Var and it just needs
	//to have its value updated
	for (int i = 1; i <= stateVarList.NumObjects(); i++ )
		{
		checkVar = stateVarList.ObjectAt(i);
		if( !stricmp( checkVar->varName, varName ) )
			{
			checkVar->varValue = varValue;
			return;
			}
		}
	
	//Didn't find one, so we have to create a new one.
	checkVar = new StateVar;
	checkVar->varName = varName;
	checkVar->varValue = varValue;
	
	stateVarList.AddObject( checkVar );

	}

//--------------------------------------------------------------
// Name:		SetVarTime
// Class:		Actor
//
// Description:	Sets the level time into a state var
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetVarTime( Event *ev )
{
	StateVar *checkVar = 0;
	str varName			 = ev->GetString(1);	
	
	//First Check if we already have the Var and it just needs
	//to have its value updated
	for (int i = 1; i <= stateVarList.NumObjects(); i++ )
		{
		checkVar = stateVarList.ObjectAt(i);
		if( !stricmp( checkVar->varName, varName ) )
			{
			checkVar->varTime = level.time;
			return;
			}
		}
	
	//Didn't find one, so we have to create a new one.
	checkVar = new StateVar;
	checkVar->varName = varName;
	checkVar->varTime = level.time;
	
	stateVarList.AddObject( checkVar );	
}

void Actor::SetTurnSpeed( Event *ev	)
	{
   movementSubsystem->setTurnSpeed(ev->GetFloat( 1 ) );	
	}

void Actor::SetMaxInactiveTime( Event *ev	)
	{
	max_inactive_time = ev->GetFloat( 1 );
	}

bool Actor::IsEntityAlive( const Entity *ent )
	{
	return ( ent && !ent->deadflag && ( ent->health > 0.0f ) && !(ent->flags & FL_NOTARGET) && level.ai_on );
	}

void Actor::Name(	Event *ev )
	{
	name = ev->GetString( 1 );
	}

void Actor::SetupTriggerField( Event *ev )
	{
	Vector min;
	Vector max;
	TouchField *trig;

	min = ev->GetVector( 1 );
	max = ev->GetVector( 2 );

	min = min + origin;
	max = max + origin;

	trig = new TouchField;
	trig->Setup( this, EV_ActorTriggerTouched, min, max, TRIGGER_PLAYERS | TRIGGER_MONSTERS );
	trigger = trig;
	}

void Actor::TriggerTouched( Event *ev )
	{
	Entity *other;

	other = ev->GetEntity( 1 );

	if (
         ( other->movetype != MOVETYPE_NONE ) &&
         ( other->movetype != MOVETYPE_STATIONARY ) &&
         ( IsEntityAlive( other ) )
      )
		AddStateFlag( STATE_FLAG_TOUCHED );
	}

void Actor::AddStateFlag( unsigned int flag )
	{
	int current_other_part;
	part_t *other_part;
	Entity *other_ent;
	Actor *other_act;
	int current_part;
	part_t *part;


	// Update my state flags

	state_flags |= flag;

	// Update all the other parts of my state flags

	for ( current_other_part = 1 ; current_other_part <= parts.NumObjects() ; current_other_part++ )
		{
		other_part = &parts.ObjectAt( current_other_part );

		other_ent = other_part->ent;
		other_act = (Actor *)other_ent;

		// Look for ourselves in this part's part list

		for ( current_part = 1 ; current_part <= other_act->parts.NumObjects() ; current_part++ )
			{
			part = &other_act->parts.ObjectAt( current_part );

			if ( part->ent == this )
				{
				// Found ourselves, update state flags

				part->state_flags |= flag;
				}
			}
		}
	}

void Actor::ClearStateFlags( void )
	{
	int current_part;
	part_t *part;


	// Clear my state flags

	state_flags = 0;

	// Clear all the other parts state flags

	for ( current_part = 1 ; current_part <= parts.NumObjects() ; current_part++ )
		{
		part = &parts.ObjectAt( current_part );

		part->state_flags = 0;
		}

	movementSubsystem->clearBlockingEntity();
	}

void Actor::NoChatterEvent( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_NOCHATTER, true );
	}

void Actor::Chatter( const char *snd, float chance, float volume,	int channel	)
	{
   str realname;

	if ( GetActorFlag( ACTOR_FLAG_NOCHATTER ) || ( chattime > level.time ) )
		{
		return;
		}

	if ( G_Random( 10.0f ) > chance )
		{
		chattime = level.time + 1.0f + G_Random( 2.0f );
		return;
		}

   realname = GetRandomAlias( snd );
	if ( realname.length() > 1 )
		{
      float delay;

      delay = gi.SoundLength( realname.c_str() );

		if ( delay < 0.0f )
			gi.WDPrintf( "Lip file not found for dialog %s\n", realname.c_str() );

		chattime = level.time + delay + 4.0f + G_Random( 5.0f );
		Sound( realname, channel, volume );
		}
	else
		{
      // set it into the future, so we don't check it again right away
		chattime = level.time + 1.0f;
		}
	}

void Actor::ActivateEvent(	Event *ev )
	{
	if ( ( deadflag ) && ( actortype != IS_INANIMATE ) )
		{
		return;
		}

	ProcessEvent( EV_Actor_AttackPlayer );

	AddStateFlag( STATE_FLAG_ACTIVATED );
	}

void Actor::UseEvent( Event *ev )
{
	Entity *entity;

	// Can only be used once every 1/4 second
	if ( last_used_time + 0.25f >= level.time )
		return;

	if ( GetActorFlag(ACTOR_FLAG_CANNOT_USE) )
		return;

	//Can't switch to talk mode if a cinematic is going on
	if ( level.cinematic )
		return;

	// Actors can't be used by equipment

	entity = ev->GetEntity( 1 );

	if ( entity->isSubclassOf( Equipment ) )
		return;

	last_used_time = level.time;

	AddStateFlag( STATE_FLAG_USED );

	if ( onuse_thread_name.length() > 0 )
	{
		RunThread(onuse_thread_name);
	}

	if ( entity->isSubclassOf( Sentient ) && getSolidType() == SOLID_BBOX && !hidden() )
	{
		Sentient *user;
		user = (Sentient *)entity;
		
		StartTalkBehavior( user );
	}
}

void Actor::StartTalkBehavior(Sentient *user)
{
	Talk *talk;

	if ( !ModeAllowed( ACTOR_MODE_TALK ) )
		return;

	StartMode( ACTOR_MODE_TALK );

	talk = new Talk;
	talk->SetUser( user );	
	SetBehavior( talk );
}

void Actor::SetOnUseThread( Event *ev )
	{
	onuse_thread_name = ev->GetString( 1 );
	}

void Actor::ClearOnUseThread( Event *ev )
	{
	onuse_thread_name = "";
	}

void Actor::Think( void	)
	{
	if ( !Director.PlayerReady() )
		{
		last_time_active = level.time;
		return;
		}
		
	if ( thinkStrategy )
		thinkStrategy->Think( *this );	

	if ( !level.ai_on )
		LevelAIOff();
	else
		LevelAIOn();

	/*
	Vector BS( 0 , 0 , 100 );
	
	
	G_DrawDebugNumber( origin + BS , currentHelperNode.nodeID , 1 , 0 , 1, 0 );
	if ( currentHelperNode.node )
		{
		if ( currentHelperNode.node->isReserved() )
			G_DebugLine( centroid, currentHelperNode.node->origin, 1.0f, 1.0f, 1.0f, 1.0f );
		}
	*/
	


/*
	str pState;
	switch ( movementSubsystem->getPostureState() )
		{
		case POSTURE_TRANSITION_STAND_TO_CROUCH:	
			pState = "POSTURE_TRANSITION_STAND_TO_CROUCH\n";
		break;

		case POSTURE_TRANSITION_STAND_TO_PRONE:
			pState = "POSTURE_TRANSITION_STAND_TO_PRONE\n";
		break;

		case POSTURE_TRANSITION_STAND_TO_LEAN_LEFT_DUAL:
			pState = "POSTURE_TRANSITION_STAND_TO_LEAN_LEFT_DUAL\n";
		break;

		case POSTURE_TRANSITION_STAND_TO_LEAN_RIGHT_DUAL:
			pState = "POSTURE_TRANSITION_STAND_TO_LEAN_RIGHT_DUAL\n";
		break;

		case POSTURE_TRANSITION_CROUCH_TO_STAND:
			pState = "POSTURE_TRANSITION_CROUCH_TO_STAND\n";
		break;

		case POSTURE_TRANSITION_CROUCH_TO_PRONE:
			pState = "POSTURE_TRANSITION_CROUCH_TO_PRONE\n";
		break;

		case POSTURE_TRANSITION_PRONE_TO_CROUCH:
			pState = "POSTURE_TRANSITION_PRONE_TO_CROUCH\n";
		break;

		case POSTURE_TRANSITION_PRONE_TO_STAND:
			pState = "POSTURE_TRANSITION_PRONE_TO_STAND\n";
		break;

		case POSTURE_TRANSITION_LEAN_LEFT_DUAL_TO_STAND:
			pState = "POSTURE_TRANSITION_LEAN_LEFT_DUAL_TO_STAND\n";
		break;

		case POSTURE_TRANSITION_LEAN_RIGHT_DUAL_TO_STAND:
			pState = "POSTURE_TRANSITION_LEAN_RIGHT_DUAL_TO_STAND\n";
		break;

		case POSTURE_STAND:
			pState = "POSTURE_STAND\n";
		break;

		case POSTURE_CROUCH:
			pState = "POSTURE_CROUCH\n";
		break;

		case POSTURE_PRONE:
			pState = "POSTURE_PRONE\n";
		break;

		case POSTURE_LEAN_LEFT_DUAL:
			pState = "POSTURE_LEAN_LEFT_DUAL\n";
		break;

		case POSTURE_LEAN_RIGHT_DUAL:
			pState = "POSTURE_LEAN_RIGHT_DUAL\n";
		break;
		}

	gi.Printf( pState.c_str() );	
	*/
	}

qboolean Actor::GetClosestTag( const str &tag_name, int number_of_tags, const Vector &target, Vector *orig )
	{
	str temp_tag_name;
	Vector temp_orig;
	Vector diff;
	float dist;
	float best_dist = -1;
	qboolean found = false;
	int i;
	char number[5];

	if ( number_of_tags == 1 )
      {
		return GetTag( tag_name.c_str(), orig );
      }

	for( i = 1 ; i <= number_of_tags ; i++ )
		{
		snprintf( number, sizeof( number ), "%d", i );

		temp_tag_name = tag_name + str( number );

		if ( GetTag( temp_tag_name.c_str(), &temp_orig ) )
			{
			diff = target - temp_orig;
			dist = diff * diff;

			if ( ( dist < best_dist ) || ( best_dist < 0 ) )
				{
				best_dist = dist;
				found = true;
				*orig = temp_orig;
				}
			}
		}

	return found;
	}

void Actor::Active( Event *ev )
	{
	int active_flag;

	if ( ev->NumArgs() > 0 )
		{
		active_flag = ev->GetInteger( 1 );

		if ( active_flag )
			SetActorFlag( ACTOR_FLAG_INACTIVE, false );
		else
			SetActorFlag( ACTOR_FLAG_INACTIVE, true );
		}
	}

void Actor::SpawnActorAboveEnemy( Event *ev )
	{
	str model_name;
	int how_many;
	qboolean attack;
	float width;
	float height;
	float how_far;
	trace_t trace;
	
	Vector spawn_mins;
	Vector spawn_maxs;
	Vector new_orig;
	Vector new_dir;
	Vector Enemy_orig;
	Vector Enemy_dir;
	
	model_name = ev->GetString( 1 );
	how_many   = ev->GetInteger( 2 );
	attack     = ev->GetBoolean( 3 );
	width	     = ev->GetFloat( 4 );
	height	  = ev->GetFloat( 5 );
	how_far    = ev->GetFloat( 6 );

	//Set Spawn Thing Origin and Angles to make it above the player
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( currentEnemy->isSubclassOf (Player ) )
		{
		Player* player;
		player = (Player*)(Entity*)currentEnemy;
		Enemy_orig = player->origin;
		Enemy_dir = player->angles;
		}
	else
		{
		Actor* act;
		act = (Actor*)(Entity*)currentEnemy;
		Enemy_orig = act->origin;
		Enemy_dir = act->angles;
		}
	
	new_orig = Enemy_orig;
	new_orig.z += how_far;	
	
	new_dir = Enemy_dir;

	spawn_mins.x = -width;
	spawn_mins.y = -width;
	spawn_mins.z = 0;

	spawn_maxs.x = width;
	spawn_maxs.y = width;
	spawn_maxs.z = height;
	
   trace = G_Trace( Enemy_orig, spawn_mins, spawn_maxs, new_orig, NULL, MASK_MONSTERSOLID, false, "SpawnActorAbovePlayer" );
   
	SpawnActor( model_name, trace.endpos, new_dir, how_many, attack, width, height, true);
	}

void Actor::SpawnActorAtLocation( Event *ev )
	{
	str model_name;
	str pathnode_name;
	qboolean attack;
	Vector orig;
	Vector ang;
	float width;
	float height;
	PathNode *goal;
	int number_of_pathnodes;
	Entity *effect;
	trace_t trace;
	Vector spawn_mins;
	Vector spawn_maxs;


	model_name          = ev->GetString( 1 );
	pathnode_name       = ev->GetString( 2 );
	number_of_pathnodes = ev->GetInteger( 3 );
	attack              = ev->GetBoolean( 4 );
	width	              = ev->GetFloat( 5 );
	height	           = ev->GetFloat( 6 );

	// Get the pathnode name to spawn in to

	pathnode_name += (int)G_Random( (float)number_of_pathnodes ) + 1;

	// Find the path node

	goal = thePathManager.FindNode( pathnode_name );

	if ( !goal )
		{
		gi.WPrintf( "Can't find position %s\n", pathnode_name.c_str() );
		return;
		}

	// Set the spawn in position/direction

	orig = goal->origin;
	ang = goal->angles;

	spawn_mins.x = -width;
	spawn_mins.y = -width;
	spawn_mins.z = 0;

	spawn_maxs.x = width;
	spawn_maxs.y = width;
	spawn_maxs.z = height;

	trace = G_Trace( orig + Vector( "0 0 64" ), spawn_mins, spawn_maxs, orig - Vector( "0 0 128" ), NULL, MASK_MONSTERSOLID, false, "SpawnActorAtLocation" );

	if ( trace.allsolid )
		return;

	orig = trace.endpos;

	SpawnActor( model_name, orig, ang, 1, attack, width, height );

	// Spawn in teleport effect

	effect = new Entity( ENTITY_CREATE_FLAG_ANIMATE );
	effect->setModel( "fx_teleport3.tik" );
	effect->setOrigin( orig );
	effect->setSolidType( SOLID_NOT );
	effect->animate->RandomAnimate( "idle", EV_Remove );
	effect->Sound( "snd_teleport" );
	}

void Actor::SpawnActorAtTag( Event *ev	)
	{
	str model_name;
	str tag_name;
	int how_many;
	qboolean attack;
	float spawn_offset = 0;
	Vector tag_orig;
	Vector tag_dir;
	Vector new_orig;
	Vector new_dir;
	float width;
	float height;
   qboolean force;
	float addHeight;

	model_name = ev->GetString( 1 );
	tag_name   = ev->GetString( 2 );
	how_many   = ev->GetInteger( 3 );
	attack     = ev->GetBoolean( 4 );
	width	     = ev->GetFloat( 5 );
	height	  = ev->GetFloat( 6 );

	if ( ev->NumArgs() > 6 )
		spawn_offset = ev->GetFloat( 7 );
	else
		spawn_offset = 0.0f;
	
	if ( spawn_offset < 0.0f ) spawn_offset = 0.0f;

	if ( ev->NumArgs() > 7 )
		force = ev->GetBoolean( 8 );
	else
	   force = false;

	if ( ev->NumArgs() > 8 )
		addHeight = ev->GetFloat( 9 );
	else
		addHeight = 0;


	// Calculate a good origin/angles


	GetTag( tag_name.c_str(), &tag_orig, &tag_dir );
	
	if(spawn_offset)
		{
		new_orig = tag_orig + tag_dir * spawn_offset;		
		new_orig[2] = new_orig[2] + addHeight;

		new_dir  = tag_dir * -1.0f;
		
		SpawnActor( model_name, new_orig, new_dir, how_many, attack, width, height, force );
		return;
		}
	
	float offset = 250.0f;
	for ( int i = 0; i < how_many; i++)
		{
		Vector side;
		origin.AngleVectors(NULL,&side,NULL);
		side.normalize();

		new_orig = side*offset+origin;

		if ( i%2 == 0 )
			new_orig*=-1.0f;
		else
			offset*=2.25f;

		new_dir  = tag_dir * -1.0f;
		SpawnActor( model_name, new_orig, new_dir, how_many, attack, width, height, force );
		}
	}

void Actor::SpawnActor(	const str &model_name, const Vector	&orig, const Vector &ang, int	how_many,
	                     qboolean attack, float width, float height, qboolean force )
	{
	Actor *new_actor;
	int current_actor;
	trace_t trace;
	Vector spawn_mins;
	Vector spawn_maxs;


	// Make sure this origin is reasonable
	spawn_mins[0] = -width;
	spawn_mins[1] = -width;
	spawn_mins[2] = 0;

	spawn_maxs[0] = width;
	spawn_maxs[1] = width;
	spawn_maxs[2] = height;

	trace = G_Trace( orig, spawn_mins, spawn_maxs, orig, NULL, MASK_MONSTERSOLID, false, "Actor::SpawnActor" );
	
	
	if ( (trace.fraction != 1.0f || trace.allsolid) && !force )
		return;
	

	// Spawn in all new actors

	for( current_actor = 0 ; current_actor < how_many ; current_actor++ )
		{
		new_actor = new Actor;
		new_actor->setModel( model_name );

		new_actor->setOrigin( orig );
		new_actor->setAngles( ang );

		// Make new actor attack player if requested

		if ( attack )
			new_actor->PostEvent( EV_Actor_AttackPlayer, 0.0f );

		// Update number of spawns

		num_of_spawns++;

		// Save our parent

		new_actor->spawnparent = this;

		// Give the new actor a targetname

		new_actor->targetname = targetname;
		new_actor->targetname += "_spawned";

		new_actor->SetTargetName( new_actor->targetname );
		}
	}

void Actor::TryTalkToPlayer( void )
	{
	int player_near = false;
	Entity *ent_in_range;
   int i;
	Vector delta;
	gentity_t *ed;
	float dist2;
	Sentient	*user = NULL;
	Talk *talk;


	// See if we should even bother looking for players

	if ( level.cinematic )
		next_player_near = level.time + 5.0f;

	if ( deadflag || actortype != IS_FRIEND || next_player_near > level.time || !ModeAllowed( ACTOR_MODE_TALK ) )
		return;

	next_player_near = level.time + .2f + G_Random( .1f );

	// See if we are near the player

	for( i = 0 ; i < game.maxclients; i++ )
      {
      ed = &g_entities[ i ];

		if ( !ed->inuse || !ed->entity )
			continue;

		ent_in_range = ed->entity;

		if ( EntityHasFireType( ent_in_range, FT_MELEE ) || EntityHasFireType( ent_in_range, FT_BULLET ) ||
			  EntityHasFireType( ent_in_range, FT_PROJECTILE ) )
			continue;

		if ( IsEntityAlive( ent_in_range ) && ( ent_in_range->velocity == vec_zero ) && sensoryPerception)
         {
         delta = centroid - ent_in_range->centroid;

		   // dot product returns length squared

			dist2 = delta * delta;

		   if ( ( dist2 <= 100.0f * 100.0f ) && sensoryPerception->CanSeeEntity( this , ent_in_range , true , true ) )
				{
				player_near = true;
				user = (Sentient *)ent_in_range;
				}
         }
		}

	if ( !player_near )
		{
		SetActorFlag( ACTOR_FLAG_LAST_TRY_TALK, false );
		return;
		}

	if ( !GetActorFlag( ACTOR_FLAG_LAST_TRY_TALK ) )
		{
		SetActorFlag( ACTOR_FLAG_LAST_TRY_TALK, true );
		return;
		}

	SetActorFlag( ACTOR_FLAG_LAST_TRY_TALK, false );

	// Go to talk mode

	StartMode( ACTOR_MODE_TALK );

	talk = new Talk;
	talk->SetUser( user );
	SetBehavior( talk );
	}

void Actor::AllowTalk( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_ALLOW_TALK, ev->GetBoolean( 1 ) );
	}

void Actor::AllowHangBack( Event *ev )
	{
	SetActorFlag( ACTOR_FLAG_ALLOW_HANGBACK, ev->GetBoolean( 1 ) );
	}

qboolean Actor::CheckBottom( void )
	{
	//Vector	test_mins, test_maxs;
	Vector	start, stop;
	trace_t	trace;
	int		x, y;
	int		corners_ok;
	int		middle_ok;
	float		width;
	int			mask;


	width = maxs[0];

	// First see if the origin is on a solid (this is the really simple test)

	start = origin - Vector( 0.0f, 0.0f, 1.0f );

	if ( gi.pointcontents( start, 0 ) == CONTENTS_SOLID )
		return true;

	// Next see if at least 3 corners are on a solid (this is the simple test)

	corners_ok = 0;

	start[ 2 ] = absmin[ 2 ] - 1.0f;

	for( x = 0; x <= 1; x++ )
		{
		for( y = 0; y <= 1; y++ )
			{
			start[ 0 ] = x ? absmax[ 0 ] : absmin[ 0 ];
			start[ 1 ] = y ? absmax[ 1 ] : absmin[ 1 ];

			if ( gi.pointcontents( start, 0 ) == CONTENTS_SOLID )
				corners_ok++;
			}
		}

	if ( corners_ok >= 3 )
		return true;

	// Next do the hard test

	corners_ok = 0;
	middle_ok = 0;

	// Test the origin (if it is close to ground is a plus)

	start = origin;
	stop = start - Vector( 0.0f, 0.0f, width ); // Test down as far as the actor is wide

	// Build the correct mask (the actor's normal mask without body)

	mask = edict->clipmask & ~CONTENTS_BODY;

	trace = G_Trace( start, vec_zero, vec_zero, stop, this, mask, false, "CheckBottom 1" );

	if ( trace.fraction < 1.0f && trace.plane.normal[2] > .7f )
		middle_ok = 1;

	// Test all of the corners

	for( x = 0; x <= 1; x++ )
		{
		for( y = 0; y <= 1; y++ )
			{
			start[ 0 ] = x ? absmax[ 0 ] : absmin[ 0 ];
			start[ 1 ] = y ? absmax[ 1 ] : absmin[ 1 ];
			start[ 2 ] = origin[ 2 ];

			stop = start - Vector( 0.0f, 0.0f, 2.0f * width );

			trace = G_Trace( start, vec_zero, vec_zero, stop, this, mask, false, "CheckBottom 2" );

			if ( ( trace.fraction < 1.0f ) && ( trace.plane.normal[2] > .7f ) )
				corners_ok++;

			if ( ( middle_ok && corners_ok >= 1 ) || ( corners_ok >= 3 ) )
				return true;
			}
		}

	return false;
	}

void Actor::ChangeType( Event *ev )
	{
	velocity = vec_zero;
	setModel( ev->GetString( 1 ) );
	PostEvent( EV_Actor_Wakeup, FRAMETIME );
	NoLerpThisFrame();
	}

void Actor::GetStateAnims( Container<const char *> *c )
   {
	if ( statemap )
		statemap->GetAllAnims( c );
   }

void Actor::Touched(	Event *ev )
	{
	Entity *other;

	other = ev->GetEntity( 1 );

	sensoryPerception->Stimuli( STIMULI_SIGHT, other );

   if ( other->isSubclassOf( Player) )
      {
      AddStateFlag( STATE_FLAG_TOUCHED_BY_PLAYER );
      }

	}

int Actor::ActorFlag_string_to_int(	const str &actorflagstr ) const
	{
	str test;

	for (int i = 0; i < ACTOR_FLAG_MAX; i++)
		{
		test = actor_flag_strings[i];
		if ( !actorflagstr.icmp( actor_flag_strings[ i ] ) )
			return i;
		}
	
	gi.WDPrintf( "Unknown actor flag - %s\n", actorflagstr.c_str() );
	return -1;
	}


int Actor::NotifyFlag_string_to_int( const str &notifyflagstr )
   {
	str test;

	for (int i = 0; i < NOTIFY_FLAG_MAX; i++)
		{
		test = actor_notify_strings[i];
		if ( !notifyflagstr.icmp( actor_notify_strings[ i ] ) )
			return i;
		}
	
	gi.WDPrintf( "Unknown Notify Flag - %s\n", notifyflagstr.c_str() );
	return -1;   
   }

void Actor::ArmorDamage( Event *ev )
	{	
	
	AddStateFlag( STATE_FLAG_ATTACKED );

	//if (!TakeDamage())  
	//	return;
	
	Entity *enemy;
	enemy = ev->GetEntity( 3 );
	
	if ( enemy->isSubclassOf( Player) )
		{
		//Teammates don't count MOD explosion, because it might
		//be splash damage
		if ( actortype == IS_TEAMMATE )
			{
			int MOD = ev->GetInteger(9);
			if ( MOD != MOD_EXPLOSION )
				AddStateFlag( STATE_FLAG_ATTACKED_BY_PLAYER );
			}
		else
			{
			AddStateFlag( STATE_FLAG_ATTACKED_BY_PLAYER );
			}
		}

	if ( !enemy )
		return;

	::Damage damage(ev);

	// Only react to an attack if we respond to pain
	if ( sensoryPerception && sensoryPerception->ShouldRespondToStimuli( STIMULI_PAIN ) )
	{
		enemyManager->TryToAddToHateList( enemy );
	}

	enemyManager->AdjustDamageCaused( enemy , damage.damage );
	strategos->NotifyDamageChanged( enemy , damage.damage );

	if( GetActorFlag( ACTOR_FLAG_RESPONDING_TO_HITSCAN ) )
		return;

	//Okay, if we're about take damage from a hitscan weapon, we need to give the actor a chance to
	//respond to it.  If we get a 'true' back, then that means the function handled it and we can bail,
	//if not, then we need to deal with the damage
	if ( GetActorFlag(ACTOR_FLAG_INCOMING_HITSCAN) )
		{
		if ( RespondToHitscan() )
			return;
		}

	//Here for Legacy
	if ( ondamage_thread.length() )
		{
		RunDamageThread();
		}

	//New Way
	RunCustomThread( "damaged" );

	//Handle the GameSpecificStuff
	if ( gameComponent )
		gameComponent->HandleArmorDamage( ev ); // What's this?

   if ( GetNotifyFlag(NOTIFY_FLAG_DAMAGED) )
      _notifyGroupOfDamage();
  
	//Now Check if the damage is coming from another Actor, if so, we may need to modifiy it.
	//This is because the some enemies are so haus, they could knock the living crap out of each other
	//if we don't modifiy the damage
	/*Entity* ent = ev->GetEntity(3);
	
	if (ent->isSubclassOf(Actor) )
		{
		float modDamage = (ev->GetFloat(1)) * actor_to_actor_damage_modifier;
		
		Event *event = 0;  //Shut up compiler... sheesh...
		event = new Event( EV_Damage );
      event->AddFloat(modDamage);
		event->AddEntity(ev->GetEntity(2));
		event->AddEntity(ev->GetEntity(3));
		event->AddVector(ev->GetVector(4));
		event->AddVector(ev->GetVector(5));
		event->AddVector(ev->GetVector(6));
		event->AddInteger(ev->GetInteger(7));
		event->AddInteger(ev->GetInteger(8));
		event->AddInteger(ev->GetInteger(9));

		Sentient::ArmorDamage(event);
		delete event;
		return;
		}*/
	

	Sentient::ArmorDamage(damage);
	sensoryPerception->Stimuli( STIMULI_PAIN , enemy );
	}


Actor *GetActor (	const str &actor_name )
	{
	Actor* testActor;
	int i;

	for ( i = 1; i <= SleepList.NumObjects(); i++ )
		{
		testActor = (Actor*)SleepList.ObjectAt( i );
		if (testActor->targetname == actor_name)
			return testActor;
				
		}		

	for ( i = 1; i <= ActiveList.NumObjects(); i++ )
		{
		testActor = (Actor*)ActiveList.ObjectAt( i );
		if (testActor->targetname == actor_name)
			return testActor;

		}
	
	return NULL;
	}

void Actor::SetFlagOnEnemy( Event *ev )
	{
	str flag_name;
	int flag;
	qboolean flag_bool;
	Actor* act = 0;

	flag_name = ev->GetString(1);
	flag_bool = ev->GetBoolean(2);

	flag = ActorFlag_string_to_int( flag_name );
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !currentEnemy->isSubclassOf( Actor ) )
		return;

	act = (Actor*)(Entity*)currentEnemy;
	
	if ( act )
		act->SetActorFlag( flag, flag_bool );	
	}

void Actor::TurnOnEnemyAI(	Event *ev )
	{
	Actor* act = 0;
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !currentEnemy->isSubclassOf( Actor ) )
		return;

	act = (Actor*)(Entity*)currentEnemy;
	
	if ( act )
		act->TurnAIOn();
	}

void Actor::TurnOffEnemyAI( Event *ev )
	{
	Actor* act = 0;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !currentEnemy->isSubclassOf( Actor ) )
		return;

	act = (Actor*)(Entity*)currentEnemy;
	
	if ( act )
		act->TurnAIOff();
	}

void Actor::PickupThrowObject( Event *ev )
	{
	
	Entity *ent;
	str bone;

	ent = (Entity*)enemyManager->GetAlternateTarget();
	if (!ent->isSubclassOf(ThrowObject) )
		return;
	
	ThrowObject* tobj = 0;
	tobj = (ThrowObject*)ent;

	if (!tobj) return;
	
	bone = ev->GetString( 1 );
	tobj->Pickup(this , bone );
	haveThrowObject = true;
	
	}

void Actor::TossThrowObject( Event *ev	)
	{
	// Due to the changes with enemy management, throw object stuff no longer works!!!
	ThrowObject* tobj = 0;
	float speed = 0;
	float gravity = 1;
	float damage = 25;
	
	Entity* currentEnt;
	currentEnt = enemyManager->GetCurrentEnemy();
	if ( !currentEnt )
		return;

	tobj = (ThrowObject*)(Entity*)enemyManager->GetAlternateTarget();
	if(!tobj || !currentEnt->isSubclassOf(Sentient)) return;
	
	speed = ev->GetFloat( 1 );
	gravity = ev->GetFloat( 2 );
	if (ev->NumArgs() > 2 )
		damage = ev->GetFloat( 3 );
	
	//Throw requires a Sentient Pointer, so we need to cast.  However, we should
	//probably look into changing Throw to take an entity instead
	tobj->Throw(this, speed , (Sentient*)currentEnt , gravity, damage );
		
	}

void Actor::SetTurretMode(	Event *ev )
	{
	qboolean tmode;

	if (ev->NumArgs() > 0 )
		tmode = ev->GetBoolean( 1 );
	else
		tmode = true;

	SetActorFlag( ACTOR_FLAG_TURRET_MODE , tmode );
	}

void Actor::SetOnDamageThread( Event *ev )
	{
	ondamage_thread = ev->GetString( 1 );

	if ( ev->NumArgs() > 1 )
		ondamage_threshold = ev->GetInteger( 2 );
	}

void Actor::SetTimeBetweenSleepChecks( Event *ev )
{
	timeBetweenSleepChecks = ev->GetFloat( 1 );
}



void Actor::AttachCurrentEnemy( Event *ev	)
	{
	Actor *act = 0;
	Vector offset;
	str bone;
	int tagnum;

	bone = ev->GetString( 1 );
	offset = ev->GetVector( 2 );
	tagnum = gi.Tag_NumForName( this->edict->s.modelindex, bone );
	
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	if ( !currentEnemy->isSubclassOf( Actor ) )
		return;

	act = (Actor*)(Entity*)currentEnemy;

	if ( act )
		{
		act->attach(this->entnum , tagnum , false , offset );
	   haveAttached = true;
		}
	}

void Actor::AttachActor( Event *ev )	
	{
	Actor* new_actor = 0;
	new_actor = new Actor;

	if ( !new_actor )
		return;
	
	str modelName = ev->GetString( 1 );
	str targetName = ev->GetString( 2 );
	str bone = ev->GetString( 3 );
	Vector offset;

	new_actor->setModel( modelName );
	new_actor->SetTargetName( targetName.c_str() );

	if ( ev->NumArgs() > 3 )
		offset = ev->GetVector( 4 );

	int tagnum = gi.Tag_NumForName( this->edict->s.modelindex, bone );

	new_actor->attach(this->entnum , tagnum , false , offset );	

	}

void Actor::SetEnemyAttached( Event *ev )
	{
   haveAttached = ev->GetBoolean( 1 );
	}

void Actor::GiveActorWeapon( Event *ev	)
	{
	const char	*type;
	float       amount;
	float		skillLevel;
	
	amount = 1.0;
	skillLevel = 1.0f;
	type     = ev->GetString( 1 );
	
	if ( ev->NumArgs() > 1 )
		skillLevel = ev->GetFloat( 2 );

	giveItem( type, (int)amount, false, skillLevel );
	}

void Actor::RemoveActorWeapon( Event *ev )
	{
	takeItem( ev->GetString( 1 ) );
	}

void Actor::PutawayWeapon( Event *ev )
{
	weaponhand_t hand = WEAPON_RIGHT;
	if ( ev->NumArgs() > 0 )
		hand = WeaponHandNameToNum(ev->GetString( 1 ));

	Sentient::DeactivateWeapon(hand);
}

void Actor::UseActorWeapon( Event *ev )
	{
	str weaponName;
	str handToUse;
	weaponhand_t hand;
	
	weaponName = ev->GetString( 1 );
	hand = WEAPON_DUAL;
		
	if ( ev->NumArgs() > 1 )
		{
		handToUse = ev->GetString( 2 );

		if ( !stricmp( handToUse.c_str() , "right" ) )		
			hand = WEAPON_RIGHT;

		if ( !stricmp( handToUse.c_str() , "left" ) )
			hand = WEAPON_LEFT;

		if ( !stricmp( handToUse.c_str() , "dual" ) )
			hand = WEAPON_DUAL;
		}
		
	combatSubsystem->UseActorWeapon( weaponName , hand );
	}

void Actor::AttachModelToTag( const str &modelName , const str &tagName )
	{
	Event *attach_event;
	attach_event = new Event( EV_AttachModel );

	attach_event->AddString( modelName );
	attach_event->AddString( tagName );
	PostEvent( attach_event, 0.0f );
	}

void Actor::DetachModelFromTag( const str &tagName )
	{
	Event *detach_event;
	detach_event = new Event( EV_RemoveAttachedModel );
	
	detach_event->AddString( tagName );
	PostEvent ( detach_event, 0.0f );
	}

//==============================================
// Sensory Perception Initilization 
//==============================================


void Actor::SetFOV( Event *ev )
	{
	sensoryPerception->SetFOV( ev->GetFloat( 1 ) );	
	}

void Actor::SetVisionDistance( Event *ev )
   {
   sensoryPerception->SetVisionDistance( ev->GetFloat( 1 ) );
	}

void Actor::ClearCurrentEnemy( Event *ev )
	{
	enemyManager->ClearCurrentEnemy();
	}


//
// Name:        SetAbsoluteMax()
// Parameters:  Event *ev
// Description: Sets an absoluteMax variable that can be used to "leash" 
//              an actor to an entity
//
void Actor::SetAbsoluteMax( Event *ev )
	{
	absoluteMax = ev->GetFloat( 1 );
	}


//
// Name:        SetAbsoluteMin()
// Parameters:  Event *ev
// Description: Sets an absoluteMin variable that can be used to "leash" 
//              an actor to an entity
//
void Actor::SetAbsoluteMin( Event *ev )
	{
	absoluteMin = ev->GetFloat( 1 );
	}


//
// Name:        SetPreferredMax()
// Parameters:  Event *ev
// Description: Sets a preferredMax variable that can be used to "leash" 
//              an actor to an entity
//
void Actor::SetPreferredMax( Event *ev )
	{
	preferredMax = ev->GetFloat( 1 );
	}


//
// Name:        SetPreferredMin()
// Parameters:  Event *ev
// Description: Sets a preferredMin variable that can be used to "leash" 
//              an actor to an entity
//
void Actor::SetPreferredMin( Event *ev )
	{
   preferredMin = ev->GetFloat( 1 );
	}


void Actor::SetDisabled( Event *ev )
	{
	qboolean disabled = ev->GetBoolean( 1 );
	
	SetActorFlag(ACTOR_FLAG_DISABLED , disabled );
	}

void Actor::SetCrippled( Event *ev )
   {
   qboolean crippled = ev->GetBoolean( 1 );

   SetActorFlag(ACTOR_FLAG_CRIPPLED , crippled );
   }

void Actor::SetInAlcove( Event *ev )
	{
	qboolean inalcove = ev->GetBoolean( 1 );

	SetActorFlag( ACTOR_FLAG_IN_ALCOVE , inalcove );
	}

void Actor::SetAimLeadFactors( Event *ev )
	{
	minLeadFactor = ev->GetFloat( 1 );
	maxLeadFactor = ev->GetFloat( 2 );
	}
										
void Actor::SetActorType( Event *ev )
	{
	str aType;
	aType = ev->GetString( 1 );

	if ( !Q_stricmp( aType.c_str() , "inanimate" ) )
		{
		// Inanimates are special... be sure to clear the 
		// monster flag, don't let them move, bleed, or 
		// gib.
		actortype = IS_INANIMATE;	
		edict->svflags	&= ~SVF_MONSTER;
      setMoveType( MOVETYPE_STATIONARY );
      flags &= ~FL_BLOOD;
		flags &= ~FL_DIE_GIBS;
		return;
		}
	else if ( !Q_stricmp( aType.c_str() , "monster" ) )
		{
		actortype = IS_MONSTER;
		edict->s.eFlags |= EF_ENEMY;

		level.enemySpawned( this );
		}
	else if ( !Q_stricmp( aType.c_str() , "enemy" ) )
		{
		actortype = IS_ENEMY;
		edict->s.eFlags |= EF_ENEMY;

		level.enemySpawned( this );
		}
	else if ( !Q_stricmp( aType.c_str() , "civilian" ) )
		{
		actortype = IS_CIVILIAN;
		edict->s.eFlags |= EF_FRIEND;
		}
	else if ( !Q_stricmp( aType.c_str() , "friend" ) )
		{
		actortype = IS_FRIEND;
		edict->s.eFlags |= EF_FRIEND;
		}
	else if ( !Q_stricmp( aType.c_str() , "animal" ) )
		{
		actortype = IS_ANIMAL;
		edict->s.eFlags |= EF_FRIEND;
		}
	else if ( !Q_stricmp( aType.c_str() , "teammate" ) )
		{
      TeamMateList.AddUniqueObject(this);
      actortype = IS_TEAMMATE;

      // Teammates Never Go To Sleep
      max_inactive_time = -1.0f;

		edict->s.eFlags |= EF_FRIEND;
      edict->clipmask = MASK_MONSTERSOLID | MASK_PLAYERSOLID;
		}

	}

void Actor::DebugStates( Event *ev )
	{
	int state = ev->GetInteger( 1 );

	if ( state >= MAX_DEBUG_TYPES )
		return;

	showStates = ( stateDebugType_t )ev->GetInteger( 1 );
	}


//***********************************************************************************************
//
// Combat functions
//
//***********************************************************************************************

void Actor::IncomingProjectile( Event *ev )
	{
	incoming_proj = ev->GetEntity( 1 );
	incoming_time = level.time + .1f; //+ G_Random( .1 );
	}

void Actor::FireProjectile( Event *ev )
	{
	Vector orig;
	Vector dir;
	str tag_name;
	str projectile_name;
	int number_of_tags = 1;
	qboolean arc = false;
	float speed = 0.0f;
	float offset = 0.0f;
	bool leadTarget = false;
	float spread = 0.0f;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();

	if ( !currentEnemy )
		enemyManager->FindHighestHateEnemy();

	if ( !currentEnemy )
		return;


	tag_name        = ev->GetString( 1 );
	projectile_name = ev->GetString( 2 );

	if ( ev->NumArgs() > 2 )
		number_of_tags = ev->GetInteger( 3 );

	if ( ev->NumArgs() > 3 )
		arc = ev->GetBoolean( 4 );

	if ( ev->NumArgs() > 4 )
		speed = ev->GetFloat( 5 );

	if ( ev->NumArgs() > 5 )
		offset = ev->GetFloat( 6 );

	if ( ev->NumArgs() > 6 )
		leadTarget = ev->GetBoolean( 7 );

	if ( ev->NumArgs() > 7 )
		spread = ev->GetFloat( 8 );


	// Find the closest tag

	if ( !GetClosestTag( tag_name, number_of_tags, currentEnemy->centroid, &orig ) )
		{
		// Could not find the tag so just use the centroid of the actor
		orig[0] = edict->centroid[0];
		orig[1] = edict->centroid[1];
		orig[2] = edict->centroid[2];
		}


		// Add projectile to world
		Vector targetVelocity = currentEnemy->velocity;
		Vector targetPos = currentEnemy->centroid;
		Vector newTargetPos = targetPos;

	if ( leadTarget )
		{
		float projSpeed = speed;
		if ( projSpeed <= 0 )
			projSpeed = 1;

		newTargetPos = combatSubsystem->GetLeadingTargetPos( projSpeed , currentEnemy->centroid , currentEnemy );
		}


	//Apply Spread
	if ( spread > 0 )
		{
		newTargetPos.x = newTargetPos.x + ( G_CRandom(spread) );
		newTargetPos.y = newTargetPos.y + ( G_CRandom(spread) );
		newTargetPos.z = newTargetPos.z + ( G_CRandom(spread) );
		}

		dir = newTargetPos - orig;

	if ( arc )
		{
		Vector xydir;
		float traveltime;
		float vertical_speed;
		Vector proj_velocity;

		xydir = dir;
		xydir.z = 0.0f;

		if ( speed == 0.0f )
			speed = 500.0f;

		traveltime = xydir.length() / speed;

      vertical_speed = ( dir.z  / traveltime ) + ( 0.5f * gravity * sv_currentGravity->value * traveltime );

		xydir.normalize();

		proj_velocity = speed * xydir;
		proj_velocity.z = vertical_speed;

		speed = proj_velocity.length();
		proj_velocity.normalize();	
		dir = proj_velocity;
		}
   
	if ( offset )
		{
		Vector offset_angle = dir.toAngles();
		offset_angle[YAW] += offset;		
		offset_angle.AngleVectors( &dir );		
		}



	dir.normalize();

	ProjectileAttack( orig, dir, this, projectile_name.c_str(), 1.0f, speed );

	SaveAttack( orig, dir );
	}

void Actor::FireRadiusAttack ( Event *ev )
   {
   str tagName        = ev->GetString( 1 );
   str meansOfDeath  = ev->GetString( 2 );
   float damage      = ev->GetFloat( 3 );
   float radius      = ev->GetFloat( 4 );
   float knockback   = ev->GetFloat( 5 );
   qboolean constant = ev->GetBoolean( 6 );

   int MOD = MOD_NameToNum( meansOfDeath );
   RadiusDamage( this , this, damage, this, MOD, radius, knockback, constant );

   }

void Actor::FireBullet( Event *ev )
	{
	str tag_name;
	qboolean use_current_pitch;
	float range = 1000;
	float damage;
	float knockback;
	str means_of_death_string;
	int attack_means_of_death;
	Vector spread;
	Vector pos;
	Vector forward;
	Vector left;
	Vector right;
	Vector up;
	Vector attack_angles;
	Vector dir;
	Vector enemy_angles;

	tag_name						= ev->GetString( 1 );
	use_current_pitch			= ev->GetBoolean( 2 );
	damage						= ev->GetFloat( 3 );
	knockback					= ev->GetFloat( 4 );
	means_of_death_string	= ev->GetString( 5 );
	spread						= ev->GetVector( 6 );

	if ( ev->NumArgs() > 6 )
		range = ev->GetFloat( 7 );

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	
	// Get the position where the bullet starts

	GetTag( tag_name, &pos, &forward, &left, &up );

	right = left * -1.0f;

	// Get the real pitch of the bullet attack

	if ( !use_current_pitch && currentEnemy )
		{
		attack_angles = forward.toAngles();

		dir = currentEnemy->centroid - pos;
		// Temporary Change ( 10/3/01 -- SK )
		dir.z += 10;

		enemy_angles = dir.toAngles();

		attack_angles[PITCH] = enemy_angles[PITCH];

		// Temporary Change (10/3/01 -- SK )
		//attack_angles.AngleVectors( &forward, &left, &up );
		enemy_angles.AngleVectors( &forward, &left, &up );

		right = left * -1.0f;
		}

	//Little Sanity Check
	if ( shotsFired > 1000 )
	   shotsFired = 1000;

	attack_means_of_death = MOD_NameToNum( means_of_death_string );

	BulletAttack( pos, forward, right, up, range, damage, knockback, 0, attack_means_of_death, spread, 1, this );

	SaveAttack( pos, forward );
	}

void Actor::SaveAttack( const Vector &orig, const Vector &dir )
	{
	Vector attack_mins;
	Vector attack_maxs;
	Vector end;
	trace_t trace;
	qboolean hit;
	Entity *ent;
	
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		{
		SetActorFlag( ACTOR_FLAG_LAST_ATTACK_HIT, true );
		return;
		}

	// Do trace

	attack_mins = Vector( -1.0f, -1.0f, -1.0f );
   attack_maxs = Vector( 1.0f ,1.0f ,1.0f );

	end = orig + ( dir * 8192.0f );

	trace = G_Trace( orig, attack_mins, attack_maxs, end, this, MASK_SHOT, false, "Actor::SaveAttack" );

	// See what we hit

	last_attack_entity_hit = NULL;

	if ( trace.ent )
		{
		ent = trace.ent->entity;

		if ( ent == currentEnemy )
			{
			hit = true;
			}
		else if ( ent->isSubclassOf( Entity ) && ( ent != world ) )
			{
			last_attack_entity_hit = ent;
			last_attack_entity_hit_pos = ent->origin;
			hit = false;
			}
		else
			{
			hit = false;
			}
		}
	else
		{
		hit = false;
		}

	// Do an extra check because of NOCLIP

	if ( currentEnemy->movetype == MOVETYPE_NOCLIP )
		hit = true;

	// Save last attack info

	last_attack_pos = origin;

	last_attack_enemy_pos = currentEnemy->origin;

	SetActorFlag( ACTOR_FLAG_LAST_ATTACK_HIT, hit );
	}

qboolean Actor::TestAttack( const str &tag_name )
	{
	qboolean hit;
	trace_t trace;
	Vector attack_mins;
	Vector attack_maxs;
	Vector start;


	// Make sure we still have an enemy and he is hitable
	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return false;

	if ( currentEnemy->movetype == MOVETYPE_NOCLIP )
		return false;

	// Make sure we won't hit any friends

	attack_mins = Vector( -1.0f, -1.0f, -1.0f );
   attack_maxs = Vector( 1.0f, 1.0f, 1.0f );

	if ( tag_name.length() )
		{
		GetTag( tag_name.c_str(), &start );
		}
	else
		{
		start = centroid;
		}

	trace = G_Trace( start, attack_mins, attack_maxs, currentEnemy->centroid, this, MASK_SHOT, false, "Actor::TestAttack" );

	if ( trace.ent && ( trace.ent->entity != currentEnemy ) && trace.ent->entity->isSubclassOf( Sentient ) && !enemyManager->IsValidEnemy( trace.ent->entity ) )
		return false;

	// See if we hit last time

	hit = GetActorFlag( ACTOR_FLAG_LAST_ATTACK_HIT );

	if ( hit )
		return true;

	// Didn't hit last time so see if anything has changed

	// See if actor has moved

	if ( last_attack_pos != origin )
		return true;

	// See if enemy has moved

	if ( last_attack_enemy_pos != currentEnemy->origin )
		return true;

	// See if entity in the way has moved

	if ( last_attack_entity_hit && ( last_attack_entity_hit_pos != last_attack_entity_hit->origin ) )
		return true;

	// See if entity in the way was a door and has opened

	if ( last_attack_entity_hit && last_attack_entity_hit->isSubclassOf( Door ) )
		{
		Door *door;

		door = (Door *)(Entity *)last_attack_entity_hit;

		if ( door->isOpen() )
			return true;
		}

	// See if entity in the way has become non-solid

	if ( last_attack_entity_hit && ( last_attack_entity_hit->edict->solid == SOLID_NOT ) )
		return true;

	// Nothing has changed so this attack should fail too

	return false;
	}

void Actor::MeleeEvent( Event *ev )
   {
	Vector pos;
	Vector end;
	Vector   dir;
	float damage = 20;
	qboolean success;
	str tag_name;
	Vector attack_vector;
	float attack_width  = 0;
	float attack_max_height = 0;
	float attack_min_height = 0;
	float attack_length = 100;
	str means_of_death_string;
	meansOfDeath_t attack_means_of_death;
	float knockback;
	qboolean use_pitch_to_enemy = false;
	float attack_final_height;

	// Get our current enemy
	Entity *currentEnemy;
	currentEnemy = enemyManager->GetCurrentEnemy();

	// See if we should really attack

	if ( GetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON ) && GetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_DAMAGED ) )
		return;

	if ( !GetActorFlag( ACTOR_FLAG_DAMAGE_ALLOWED ) )
		return;

	// Get all of the parameters

	if ( ev->NumArgs() > 0 )
		damage = ev->GetFloat( 1 );

	if ( _useWeaponDamage != WEAPON_ERROR )
		{
		Weapon *weap = GetActiveWeapon(_useWeaponDamage);
		if ( weap )
			damage = weap->GetBulletDamage();
		}

	if ( ev->NumArgs() > 1 )
		tag_name = ev->GetString( 2 );

	if ( ev->NumArgs() > 2 )
		means_of_death_string = ev->GetString( 3 );

	if ( ev->NumArgs() > 3 )
		{
		attack_vector = ev->GetVector( 4 );

		attack_width      = attack_vector[0];
		attack_length     = attack_vector[1];
		attack_max_height = attack_vector[2];
		}

	if ( ev->NumArgs() > 4 )
		{
		knockback = ev->GetFloat( 5 );
		}
	else
		{
		knockback = damage * 8.0f;
		}

	if ( ev->NumArgs() > 5 )
		{
		use_pitch_to_enemy = ev->GetInteger( 6 );
		}

	if ( ev->NumArgs() > 6 )
		attack_min_height = ev->GetFloat( 7 );
	else
		attack_min_height = -attack_max_height;

	if ( ev->NumArgs() > 7 )
		attack_final_height = ev->GetFloat( 8 );
	else
		attack_final_height = 50.0f;

	if ( tag_name.length() && GetTag( tag_name.c_str(), &pos, &dir ) )
		{
		end = pos + ( dir * attack_length );
		}
	else
		{
		pos = edict->centroid;
		dir = orientation[0];
		dir.normalize();
		end = pos + ( dir * attack_length );

		if ( attack_length )
			end[2] += attack_final_height;
		}

	if ( use_pitch_to_enemy )
		{
		if ( currentEnemy )
			{
			Vector enemy_dir;
			Vector angles;
			Vector enemy_angles;
			float length;

			dir    = end - pos;
			length = dir.length();
			angles = dir.toAngles();

			enemy_dir    = currentEnemy->centroid - pos;
			enemy_angles = enemy_dir.toAngles();

			angles[PITCH] = enemy_angles[PITCH];
			angles.AngleVectors( &dir );
			end = pos + ( dir * length );
			}
		}

	if ( means_of_death_string.length() > 0 )
		attack_means_of_death = (meansOfDeath_t)MOD_NameToNum( means_of_death_string );
	else
		attack_means_of_death = MOD_CRUSH;

	// Do the actual attack
	Weapon *weap = 0;
	if ( _useWeaponDamage != WEAPON_ERROR )
		weap = GetActiveWeapon(_useWeaponDamage);

	if ( weap )
		success = MeleeAttack( pos, end, damage, this, attack_means_of_death, attack_width, attack_min_height, attack_max_height, knockback, true, NULL, weap );
	else
		success = MeleeAttack( pos, end, damage, this, attack_means_of_death, attack_width, attack_min_height, attack_max_height, knockback );

	if ( success )
		{
		AddStateFlag( STATE_FLAG_MELEE_HIT );

		RunCustomThread( "meleehit" );

		if ( GetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON ) )
			SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_DAMAGED, true );
		}
	}

void Actor::ChargeWater( Event *ev )
	{
	int cont;
	float damage;
	float radius;
	Entity *ent;
	int brushnum;
	int entity_brushnum;
	float real_damage;
	Vector dir;
	float dist;

	// See if we are standing in water

	cont = gi.pointcontents( origin, 0 );

	if ( !(cont & MASK_WATER) )
		return;

	// Get parms

	damage = ev->GetFloat( 1 );
	radius = ev->GetFloat( 2 );

	if ( !damage || !radius )
		return;

	// Determine what brush we are in

	brushnum = gi.pointbrushnum( origin, 0 );

	// Find everything in radius

	ent = NULL;

	for( ent = findradius( ent, origin, radius ) ; ent ; ent = findradius( ent, origin, radius ) )
		{
		if ( ent->takedamage )
			{
			entity_brushnum = gi.pointbrushnum( origin, 0 );

			if ( brushnum == entity_brushnum )
				{
				dir = ent->origin - origin;
				dist = dir.length();

				if ( dist < radius )
					{
					real_damage = damage - ( damage * ( dist / radius ) );
					ent->Damage( this, this, real_damage, origin, dir, vec_zero, 0, 0, MOD_ELECTRICWATER );
					}
				}
			}
		}
	}

void Actor::DamageOnceStart( Event *ev )
   {
	SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON, true );
	SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_DAMAGED, false );
	}

void Actor::DamageOnceStop( Event *ev )
   {
	SetActorFlag( ACTOR_FLAG_DAMAGE_ONCE_ON, false );
	}

void Actor::DamageAllowed( Event *ev )
   {
	SetActorFlag( ACTOR_FLAG_DAMAGE_ALLOWED, ev->GetBoolean( 1 ) );
	}

qboolean Actor::CanAttackFrom( const Vector &pos, const Entity *ent, qboolean usecurrentangles )
	{
   int      mask;
	Vector	delta;
	Vector	start;
	Vector	end;
	float		len;
	trace_t	trace;
	Entity	*t;
   Vector   ang;

	if ( usecurrentangles )
		{
   	Vector	dir;

		// Fixme ?
      //start = pos + GunPosition() - origin;
		start = pos + centroid - origin;
		end = ent->centroid;
		end.z += ( ent->absmax.z - ent->centroid.z ) * 0.75f;
		delta = end - start;
      ang = delta.toAngles();
      ang.x = ang.x;
      ang.y = angles.y;
		len = delta.length();
   	ang.AngleVectors( &dir, NULL, NULL );
      dir *= len;
      end = start + dir;
		}
	else
		{
		// Fixme ?
      //start = pos + GunPosition() - origin;
		start = pos + centroid - origin;
		end = ent->centroid;
		end.z += ( ent->absmax.z - ent->centroid.z ) * 0.75f;
      delta = end - start;
      len = delta.length();
		}

	// shoot past the guy we're shooting at
	end += delta * 4.0f;

	// Check if he's visible
   mask = MASK_SHOT;
	trace = G_Trace( start, vec_zero, vec_zero, end, this, mask, false, "Actor::CanShootFrom" );
	if ( trace.startsolid )
		{
		return false;
		}

   // see if we hit anything at all
   if ( !trace.ent )
      {
      return false;
      }

	// If we hit the guy we wanted, then shoot
	if ( trace.ent == ent->edict )
		{
		return true;
		}

	// If we hit someone else we don't like, then shoot
	t = trace.ent->entity;
	if ( enemyManager->IsValidEnemy( t ) )
		{
		return true;
		}

	// if we hit something breakable, check if shooting it will
   // let us shoot someone.
	if ( t->isSubclassOf( Object ) ||
		t->isSubclassOf( ScriptModel ) )
		{
      trace = G_Trace( Vector( trace.endpos ), vec_zero, vec_zero, end, t, mask, false, "Actor::CanShootFrom 2" );
	   if ( trace.startsolid )
		   {
		   return false;
		   }
      // see if we hit anything at all
      if ( !trace.ent )
         {
         return false;
         }

	   // If we hit the guy we wanted, then shoot
	   if ( trace.ent == ent->edict )
		   {
		   return true;
		   }

	   // If we hit someone else we don't like, then shoot
	   if ( enemyManager->IsValidEnemy( trace.ent->entity ) )
		   {
		   return true;
		   }

      // Forget it then
      return false;
		}

	return false;
	}

qboolean Actor::CanAttack( Entity *ent,	qboolean usecurrentangles )
	{
   return CanAttackFrom( origin, ent, usecurrentangles );
	}

qboolean Actor::EntityHasFireType( Entity *ent, firetype_t fire_type	)
	{
	Player *player;
	Weapon *weapon;
	firetype_t weapon_fire_type;


	if ( !ent )
		return false;

	if ( !ent->isSubclassOf( Player ) )
		return true;

	player = (Player *)(Entity *)ent;

	// Try left hand

	weapon = player->GetActiveWeapon( WEAPON_LEFT );

	if ( weapon )
		{
		weapon_fire_type = weapon->GetFireType( FIRE_MODE1 );

		if ( weapon_fire_type == fire_type )
			return true;
		}

	// Try right hand

	weapon = player->GetActiveWeapon( WEAPON_RIGHT );

	if ( weapon )
		{
		weapon_fire_type = weapon->GetFireType( FIRE_MODE1 );

		if ( weapon_fire_type == fire_type )
			return true;
		}

	// Try dual weapons

	weapon = player->GetActiveWeapon( WEAPON_DUAL );

	if ( weapon )
		{
		weapon_fire_type = weapon->GetFireType( FIRE_MODE1 );

		if ( weapon_fire_type == fire_type )
			return true;
		}

	return false;
	}

void Actor::DamageEnemy( Event *ev )
	{
	// Get our current enemy
	Entity *currentEnemy;
	Vector dir;

	currentEnemy = enemyManager->GetCurrentEnemy();
	if ( !currentEnemy )
		return;

	dir = currentEnemy->origin - origin;
	dir.normalize();

	float damage = 0.0f;
	float knockback = 0.0f;
	
	if ( ev->NumArgs() > 0 )
		damage = ev->GetFloat( 1 );

	if ( ev->NumArgs() > 1 )
		{
		str modelName = ev->GetString( 2 );

		Event *attachEvent = new Event(EV_SpawnEffect);
		if ( !attachEvent )
			return;

		attachEvent->AddString( modelName );
		attachEvent->AddString( "Bip01" );
		attachEvent->AddFloat( 2.5 );
		
		currentEnemy->ProcessEvent( attachEvent );
		}


	if ( ev->NumArgs() > 2 )
		knockback = ev->GetFloat( 3 );


	if ( damage > 0.0f )
		currentEnemy->Damage( this, this, damage, vec_zero, dir, vec_zero, (int)knockback, 0, MOD_CRUSH );

	}

void Actor::DamageSelf( Event *ev )
	{
	float damage  = 0;
	str MOD_String = "crush";
	int attack_means_of_death;
	Event* event;

	if (ev->NumArgs() > 0 )
		damage = ev->GetFloat( 1 );

	if (ev->NumArgs() > 1 )
		MOD_String = ev->GetString( 2 );

	attack_means_of_death = MOD_NameToNum( MOD_String );
	
	event = new Event( EV_Damage );
	event->AddFloat(damage);
	event->AddEntity(this);
	event->AddEntity(this);
	event->AddVector(vec_zero);
	event->AddVector(vec_zero);
	event->AddVector(vec_zero);
	event->AddInteger( 0 );
	event->AddInteger( 0 );
	event->AddInteger( attack_means_of_death );
	ProcessEvent( event );
	}

qboolean Actor::IsImmortal ( void )
   {
	return GetActorFlag( ACTOR_FLAG_IMMORTAL );
	}


qboolean Actor::TakeDamage ( void )
	{
	return GetActorFlag( ACTOR_FLAG_TAKE_DAMAGE );
	}


void Actor::FireWeapon( Event *ev )
	{
	combatSubsystem->FireWeapon();
	}

void Actor::StopFireWeapon( Event *ev )
	{
	combatSubsystem->StopFireWeapon();
	}

//===================================================================================
// Init Functions For Helper Classes
//===================================================================================

//
// Name:        InitGameComponent()
// Parameters:  None
// Description: Initalizes the actor's GameComponent
//
void Actor::InitGameComponent()
   {
	//Here is where the subclass of actorgamecomponents gets set.  If you change the 
	//game (i.e. a mod or new game ) Change this here too
	
	gameComponent = NULL;
	gameComponent = new EFGameComponent( this );

	if ( !gameComponent )
		gi.Error( ERR_FATAL, "Actor Could not create gameComponent" );
	
	}


//
// Name:        InitSensoryPerception()
// Parameters:  None
// Description: Initalizes the actor's SensoryPerception
//
void Actor::InitSensoryPerception()
	{
	sensoryPerception = NULL;
	sensoryPerception = new SensoryPerception( this );

	if ( !sensoryPerception )
		gi.Error( ERR_FATAL, "Actor Could not create sensoryPerception" );

	}


//
// Name:        InitThinkStrategy()
// Parameters:  None
