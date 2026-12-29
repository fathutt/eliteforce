// GAME-10: Decomposed from actor_dialog.cpp/actor_ai.cpp (Actor dialog nodes, speech, context and chatter)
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

//***********************************************************************************************
//
// Actor type script commands
//
//***********************************************************************************************

void Actor::SetDialogMode( Event *ev )
	{
	str modeType = ev->GetString(1);
	if(stricmp(modeType,"anxious") == 0 )
		{
		DialogMode = DIALOG_MODE_ANXIOUS;
		return;
		}

	if(stricmp(modeType,"normal") == 0 )
		{
		DialogMode = DIALOG_MODE_NORMAL;
		return;
		}

	if(stricmp(modeType,"ignore") == 0)
		{
		DialogMode = DIALOG_MODE_IGNORE;
		SetActorFlag( ACTOR_FLAG_ALLOW_TALK, 0 );
		return;
		}
	
	gi.WDPrintf( "SetDialogMode has an unknown dialog type - - Valid strings are 'anxious', 'normal', or 'ignore'\n");
	gi.WDPrintf( "Defaulting to type 'normal'");
	
	DialogMode = DIALOG_MODE_NORMAL;
	}




//
//=================================================================================================
//                               Context Dialog Functionality
//=================================================================================================
//



//
// Name:        InContext()
// Class:       Actor
//
// Description: Generates the proper event based on the context provided in the event
//
// Parameters:  Event *ev -- Event containing the context
//
// Returns:     None
//
void Actor::InContext( Event *ev )
{  
  str theContext = ev->GetString( 1 );
  bool useDefaultMinDist = false;

  if ( ev->NumArgs() > 1 )
	  useDefaultMinDist = ev->GetBoolean( 2 );
  
  InContext( theContext , useDefaultMinDist );
} 

void Actor::InContext( const str &theContext , bool useDefaultMinDist )
{
   Event *ignoreEvent;   
   Event *broadcastEvent;   
   str realDialog;
   float dialogLength;

   if ( !WantsToTalk() ) return;

   if ( GetActorFlag( ACTOR_FLAG_DIALOG_PLAYING ) ) return;
   
   if ( _nextContextTime > level.time ) return;

   if ( _ignoreNextContext )
	{
	   if ( !stricmp( theContext.c_str() , _nextContextToIgnore.c_str() ) )
		{
		_ignoreNextContext = false;		
		_nextContextToIgnore = "";
		return;
	   }
	}

	realDialog = FindDialog( this, DIALOG_TYPE_CONTEXT_INITIATOR, theContext );

	if ( !realDialog.length() )
		return;

	ignoreEvent = new Event ( EV_ContextDialog_IgnoreNextContext );
	ignoreEvent->AddInteger( 1 );
	ignoreEvent->AddString( theContext );
	groupcoordinator->SendEventToGroup( ignoreEvent , GetGroupID() );

	char localizedDialogName[MAX_QPATH];
	gi.LocalizeFilePath( realDialog, localizedDialogName );

	_nextContextTime = level.time + G_Random() + _contextInterval;

	dialogLength = gi.SoundLength( localizedDialogName );
	broadcastEvent = new Event ( EV_Actor_BroadcastDialog );
	broadcastEvent->AddString( theContext );
	PostEvent( broadcastEvent, dialogLength );


	if ( useDefaultMinDist )
		PlayDialog( this, DEFAULT_VOL, DEFAULT_MIN_DIST, realDialog.c_str() , NULL );
	else
		PlayDialog( this, DEFAULT_VOL, CONTEXT_WIDE_MIN_DIST, realDialog.c_str() , NULL );
	
}

//
// Name:        BroadcastDialog()
// Class:       Actor
//
// Description: Broadcasts the dialog to nearby actors so that they can "hear" it
//
// Parameters:  dialogContexts_t context -- The context
//              ContextDialogType_t contextType -- the context type
//
// Returns:     None
//
void Actor::BroadcastDialog(Event *ev)
	{
	Entity *ent;
	Actor *act;
	Actor *bestAct = NULL;
	Vector delta;
	float dist;
	float bestDist;
	str context = ev->GetString( 1 );
	str responseDialog;
	str bestResponseDialog;
	
	bestDist = SOUND_RADIUS;
	for( int i = 1; i <= SentientList.NumObjects(); i++ )
		{
		ent = SentientList.ObjectAt( i );
		if ( ( ent == this ) || ent->deadflag )
			{
			continue;
			}

		if ( ent->isSubclassOf( Actor ) )
			{
			act = (Actor*)ent;
			delta = origin - act->centroid;
			dist = delta.length();

			if ( dist <= SOUND_RADIUS && dist < bestDist )
				{
				if ( edict->areanum == ent->edict->areanum || gi.AreasConnected( edict->areanum, ent->edict->areanum ) )
					{
					responseDialog = act->FindDialog( act, DIALOG_TYPE_CONTEXT_RESPONSE, context );
					if ( responseDialog.length() )
						{
						bestAct = act;
						bestDist = dist;
						bestResponseDialog = responseDialog;
						}
					}
				}
		
			}
		}

	if ( bestAct )
		{
		//
		// Play the Response
		//
		bestAct->PlayDialog( bestAct, DEFAULT_VOL, -1.0f, bestResponseDialog.c_str() , NULL );
		}

	}



//
// Name:        WantsToTalk()
// Class:       Actor
//
// Description: Checks if the actor "wants" to talk -- based on his personality
//
// Parameters:  None
//
// Returns:     true or false
//
qboolean Actor::WantsToTalk()
   {
   return ( G_Random() <= personality->GetTalkiness() );
   }

//--------------------------------------------------------------
// Name:		SetIgnoreNextContext()
// Class:		Actor
//
// Description:	Sets the _ignoreNextContext flag
//
// Parameters:	Event *ev
//
// Returns:		None
//--------------------------------------------------------------
void Actor::SetIgnoreNextContext( Event *ev )
{
	_ignoreNextContext = ev->GetBoolean( 1 );
	_nextContextToIgnore = ev->GetString( 2 );
}




//--------------------------------------------------------------
// Name:		FindDialog
// Class:		Actor
//
// Description:	Finds an appropriate dialog alias based on the dialogType
//
// Parameters:	DialogType_t -- The type of dialog to find
//
// Returns:		const str
//--------------------------------------------------------------
const str Actor::FindDialog( Sentient *user, DialogType_t dialogType , const str& context )
{
	DialogNode_t *dialog_node;
	int good_dialog;
	ScriptVariable *script_var;
	const char* the_dialog;
	str dialog_name;
	bool usingContext = false;

	dialog_node = dialog_list;

	while(dialog_node != NULL)
		{
		// See if we should play the current dialog
		good_dialog = true;

		if ( dialogType == DIALOG_TYPE_NORMAL )
			{
			//If we're looking for normal dialog, 
			//We don't play radius dialog.
			if ( dialog_node->dType != DIALOG_TYPE_NORMAL )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}
		
		if ( dialogType == DIALOG_TYPE_RADIUS )
			{
			//If we're looking for radius dialog
			//It's got to be radius dialog
			if ( dialog_node->dType != DIALOG_TYPE_RADIUS )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}

		if ( dialogType == DIALOG_TYPE_GREETING )
			{
			//If we're looking for greeting dialog
			//It's got to be greeting dialog
			if ( dialog_node->dType != DIALOG_TYPE_GREETING )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}

		if ( dialogType == DIALOG_TYPE_COMBAT )
			{
			//If we're looking for combat dialog
			//It's got to be combat dialog
			if ( dialog_node->dType != DIALOG_TYPE_COMBAT )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}

		if ( dialogType == DIALOG_TYPE_CONTEXT_INITIATOR || dialogType == DIALOG_TYPE_CONTEXT_RESPONSE )
			{
			//
			// If we're context dialog we HAVE to have at least 1 parameter
			//
			if ( dialog_node->number_of_parms < 1 )
				{
				dialog_node = dialog_node->next;
				continue;
				}
			}

		for(int i = 0 ; i < dialog_node->number_of_parms ; i++)
			{
			// Test to see if this parm passes
			switch(dialog_node->parms[ i ].type)
   				{
				case DIALOG_PARM_TYPE_PLAYERHAS :
					if (!user || !user->HasItem(dialog_node->parms[ i ].parm))
						good_dialog = false;
					break;
				case DIALOG_PARM_TYPE_PLAYERHASNOT :
					if (!user || user->HasItem(dialog_node->parms[ i ].parm))
						good_dialog = false;
					break;
				case DIALOG_PARM_TYPE_HAS :
					if (!HasItem(dialog_node->parms[ i ].parm))
						good_dialog = false;
					break;
				case DIALOG_PARM_TYPE_HASNOT :
					if (HasItem(dialog_node->parms[ i ].parm))
						good_dialog = false;
					break;
				case DIALOG_PARM_TYPE_DEPENDS :
					script_var = NULL;

					if ( strnicmp( dialog_node->parms[ i ].parm, "game.", 5 ) == 0 )
						script_var = gameVars.GetVariable( dialog_node->parms[ i ].parm + 5 );
					else if ( strnicmp( dialog_node->parms[ i ].parm, "level.", 6 ) == 0 )
						script_var = levelVars.GetVariable( dialog_node->parms[ i ].parm + 6 );
					
					if ( !script_var || !script_var->intValue() )
						good_dialog = false;

					break;
				case DIALOG_PARM_TYPE_DEPENDSNOT :
					script_var = NULL;

					if ( strnicmp( dialog_node->parms[ i ].parm, "game.", 5 ) == 0 )
						script_var = gameVars.GetVariable( dialog_node->parms[ i ].parm + 5 );
					else if ( strnicmp( dialog_node->parms[ i ].parm, "level.", 6 ) == 0 )
						script_var = levelVars.GetVariable( dialog_node->parms[ i ].parm + 6 );
					
					if ( script_var && script_var->intValue() )
						good_dialog = false;

					break;
				case DIALOG_PARM_TYPE_DEPENDSINT :
					script_var = NULL;

					if ( strnicmp( dialog_node->parms[ i ].parm, "game.", 5 ) == 0 )
						script_var = gameVars.GetVariable( dialog_node->parms[ i ].parm + 5 );
					else if ( strnicmp( dialog_node->parms[ i ].parm, "level.", 6 ) == 0 )
						script_var = levelVars.GetVariable( dialog_node->parms[ i ].parm + 6 );
					
					if ( !script_var || ( script_var->intValue() != atoi( dialog_node->parms[ i ].parm2 ) ) )
						good_dialog = false;

					break;

					case DIALOG_PARM_TYPE_CONTEXT_INITIATOR:
						if ( dialogType != DIALOG_TYPE_CONTEXT_INITIATOR )
							good_dialog = false;

						if ( stricmp( dialog_node->parms[i].parm , context.c_str() ) )
							good_dialog = false;

						usingContext = true;
					break;

					case DIALOG_PARM_TYPE_CONTEXT_RESPONSE:
						if ( dialogType != DIALOG_TYPE_CONTEXT_RESPONSE )
							good_dialog = false;

						if ( stricmp( dialog_node->parms[i].parm , context.c_str() ) )
							good_dialog = false;

						usingContext = true;
					break;
	   				}


				// If dialog is already not good go to next dialog
				if (!good_dialog)
					break;
			}


			if ( ( dialog_node->random_percent < 1.0f ) && ( G_Random() > dialog_node->random_percent ) )
				good_dialog = false;
			
			if ( dialogType == DIALOG_TYPE_CONTEXT_INITIATOR || dialogType == DIALOG_TYPE_CONTEXT_RESPONSE )
			{
				if ( !usingContext )
					good_dialog = false;
			}

			if (good_dialog)
				{
				// Found a good dialog now get the real sound name from the alias
				the_dialog = NULL;
				the_dialog = gi.Alias_FindDialog( edict->s.modelindex, dialog_node->alias_name, dialog_node->random_flag, entnum);
			
				if ( the_dialog )
					{
					dialog_name = the_dialog;
					break;
					}
				}

			// Try the next dialog in the list
			dialog_node = dialog_node->next;
		}

	return dialog_name;
}

void Actor::SetTalkWatchMode( Event *ev )
{
	str mode = ev->GetString( 1 );

	if ( mode == "ignore" )
		talkMode = TALK_IGNORE;

	if ( mode == "headwatchonly" )
		talkMode = TALK_HEADWATCH;

	if ( mode == "turnto" )
		talkMode = TALK_TURNTO;

	if ( ev->NumArgs() > 1 )
		useConvAnims = ev->GetBoolean(2);
}

void Actor::SetContextInterval( Event *ev )
{
	SetContextInterval(ev->GetFloat(1));
}

void Actor::SetContextInterval( float interval )
{
	_contextInterval = interval;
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

			temp_float = Q_atof(token);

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

void Actor::StopDialog(	Event * )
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

void Actor::SetRadiusDialogRange( Event *ev )
	{
	radiusDialogRange = ev->GetFloat(1);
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



void Actor::DialogDone( Event * )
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

void Actor::GotoNextStage( Event * )
	{
	stage++;
	}

void Actor::GotoPrevStage( Event * )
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

void Actor::NotifyOthersAtDeath( Event * )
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

void Actor::NoChatterEvent( Event * )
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

void Actor::ActivateEvent(	Event * )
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
