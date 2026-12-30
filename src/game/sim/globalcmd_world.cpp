// GAME-11: Decomposed from globalcmd.cpp
#include <climits>
#include "src/server/hz_asset_bridge.h"
#include "_pch_cpp.h"
#include "globalcmd.h"
#include "scriptmaster.h"
#include "player.h"
#include "actor.h"
#include "gameplaymanager.h"
#include "cinematic_armature.h"

void CThread::Spawn( Event *ev )
{
	Entity		   *ent;
	Entity         *tent;
	const char	   *name;
	ClassDef		   *cls;
	int			   n;
	int			   i;
	const char     *targetname;
	const char	   *value;
	
	if ( ev->NumArgs() < 1 )
	{
		ev->Error( "Usage: spawn entityname [keyname] [value]..." );
		return;
	}
	
	// create a new entity
	SpawnArgs args;
	
	name = ev->GetString( 1 );
	
	if ( name )
	{
		cls = getClassForID( name );
		if ( !cls )
		{
			cls = getClass( name );
		}
		
		if ( !cls )
		{
			str n;
			
			n = name;
			if ( !strstr( n.c_str(), ".tik" ) )
            {
				n += ".tik";
            }
			args.setArg( "model", n.c_str() );
		}
		else
		{
			args.setArg( "classname", name );
		}
	}
	
	if ( ev->NumArgs() > 2 )
	{
		n = ev->NumArgs();
		for( i = 2; i <= n; i += 2 )
		{
			args.setArg( ev->GetString( i ), ev->GetString( i + 1 ) );
		}
	}
	
	cls = args.getClassDef();
	if ( !cls )
	{
		ev->Error( "'%s' is not a valid entity name", name );
		return;
	}
	
	// If there is a spawntarget set, then use that entity's origin and angles
	targetname = args.getArg( "spawntarget" );
	
	if ( targetname )
	{
		tent = G_FindTarget( NULL, targetname );
		if ( tent )
		{
			args.setArg( "origin", va( "%f %f %f", tent->origin[ 0 ], tent->origin[ 1 ], tent->origin[ 2 ] ) );
			args.setArg( "angle", va( "%f", tent->angles[1] ) );
		}
		else
		{
			ev->Error( "Can't find targetname %s", targetname );
		}
	}
	
	//
	// make sure to setup spawnflags properly
	//
	level.spawnflags = 0;
	value = args.getArg( "spawnflags" );
	if ( value )
	{
		level.spawnflags = atoi( value );
	}
	
	ent = args.Spawn();
	
	ev->ReturnEntity( ent );
}

void CThread::Letterbox( Event *ev )
{
	float time;
	float fraction;
	
	if ( ev->NumArgs() < 1 )
	{
		warning ("CThread::Letterbox", "time parameter required!\n");
		return;
	}
	
	fraction = 1.0f/8.0f;
	
	time = ev->GetFloat( 1 );
	
	if ( ev->NumArgs() > 1 )
	{
		fraction = ev->GetFloat( 2 );
	}
	
	// this is now handled server side
	//gi.SendServerCommand( NULL, va( "letterbox %0.2f 1 %0.2f",time,fraction ) );
	level.m_letterbox_time_start = time;
	level.m_letterbox_dir = letterbox_in;
	
	level.m_letterbox_time = time;
	level.m_letterbox_fraction = fraction;
}

void CThread::ClearLetterbox( Event *ev )
{
	float time;
	
	time = ev->GetFloat( 1 );
	
	// this is now handled server side
	//gi.SendServerCommand( NULL, va( "letterbox %0.2f -1 %0.2f",time,level.m_letterbox_fraction ) );
	level.m_letterbox_time_start = time;
	level.m_letterbox_dir = letterbox_out;
	
	level.m_letterbox_time = time;
}

void CThread::FadeIn( Event *ev )
{
	level.m_fade_time_start = ev->GetFloat( 1 );
	level.m_fade_time       = ev->GetFloat( 1 );
	level.m_fade_color[0]   = ev->GetFloat( 2 );
	level.m_fade_color[1]   = ev->GetFloat( 3 );
	level.m_fade_color[2]   = ev->GetFloat( 4 );
	level.m_fade_alpha      = ev->GetFloat( 5 );
	level.m_fade_type       = fadein;
	level.m_fade_style      = alphablend;
	
	if ( ev->NumArgs() > 5 )
	{
		level.m_fade_style   = (fadestyle_t)ev->GetInteger( 6 );
	}
}

void CThread::ClearFade( Event * )
{
	// this is now handled server side
	//gi.SendServerCommand( NULL, "clearfade" );
	level.m_fade_time = -1;
	level.m_fade_type = fadein;
}

void CThread::FadeOut( Event *ev )
{
	// Make sure we are not already faded or fading out

	if ( ( level.m_fade_type == fadeout ) && ( level.m_fade_time_start > 0.0f ) )
	{
		float alpha;

		alpha = 1.0f - ( level.m_fade_time / level.m_fade_time_start );

		if ( alpha > 0.0f )
			return;
	}

	level.m_fade_time_start = ev->GetFloat( 1 );
	level.m_fade_time       = ev->GetFloat( 1 );
	level.m_fade_color[0]   = ev->GetFloat( 2 );
	level.m_fade_color[1]   = ev->GetFloat( 3 );
	level.m_fade_color[2]   = ev->GetFloat( 4 );
	level.m_fade_alpha      = ev->GetFloat( 5 );
	level.m_fade_type       = fadeout;
	level.m_fade_style      = alphablend;
	
	if ( ev->NumArgs() > 5 )
	{
		level.m_fade_style   = (fadestyle_t)ev->GetInteger( 6 );
	}
}

void CThread::FadeIsActive( Event *ev )
{
	if ( level.m_fade_time > 0.0f )
		ev->ReturnInteger( true );
	else
		ev->ReturnInteger( false );
}

void CThread::MusicEvent( Event *ev )
{
	const char *current;
	const char *fallback;
	
	current = ev->GetString( 1 );
	
	fallback = NULL;
	if ( ev->NumArgs() > 1 )
	{
		fallback = ev->GetString( 2 );
	}
	
	ChangeMusic( current, fallback, false );
}

void CThread::MusicVolumeEvent( Event *ev )
{
	float volume;
	float fade_time;
	
	volume    = ev->GetFloat( 1 );
	fade_time = ev->GetFloat( 2 );
	
	ChangeMusicVolume( volume, fade_time );
}

void CThread::RestoreMusicVolumeEvent( Event *ev )
{
	float fade_time;
	
	fade_time = ev->GetFloat( 1 );
	
	RestoreMusicVolume( fade_time );
}

//----------------------------------------------------------------
// Name:			allowMusicDucking
// Class:			CThread
//
// Description:		Specifies whether or not music ducking is allowed
//
// Parameters:		Event *ev				- contains bool, specifies whether or not music ducking is allowed
//
// Returns:			none
//----------------------------------------------------------------

void CThread::allowMusicDucking( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		G_AllowMusicDucking( ev->GetBoolean( 1 ) );
	else
		G_AllowMusicDucking( true );
}

//----------------------------------------------------------------
// Name:			allowActionMusic
// Class:			CThread
//
// Description:		Specifies whether or not action music is allowed
//
// Parameters:		Event *ev				- contains bool, specifies whether or not action music is allowed
//
// Returns:			none
//----------------------------------------------------------------

void CThread::allowActionMusic( Event *ev )
{
	if ( ev->NumArgs() > 0 )
		G_AllowActionMusic( ev->GetBoolean( 1 ) );
	else
		G_AllowActionMusic( true );
}

void CThread::ForceMusicEvent( Event *ev )
{
	const char *current;
	const char *fallback;
	
	current = ev->GetString( 1 );
	fallback = NULL;
	if ( ev->NumArgs() > 1 )
	{
		fallback = ev->GetString( 2 );
	}
	
	ChangeMusic( current, fallback, true );
}

void CThread::SoundtrackEvent( Event *ev )
{
	ChangeSoundtrack( ev->GetString( 1 ) );
}

void CThread::RestoreSoundtrackEvent( Event * )
{
	RestoreSoundtrack();
}

void CThread::SetCinematic( Event * )
{
	G_StartCinematic();
}

void CThread::SetNonCinematic( Event * )
{
	G_StopCinematic();
	//level.cinematic = false;
}

void CThread::SetLevelAI( Event *ev )
{
	qboolean ai = false;
	
	if ( ev->NumArgs() > 0 )
		ai = ev->GetBoolean( 1 );
	
	if ( ai )
		level.ai_on = true;
	else
		level.ai_on = false;
}

void CThread::SetSkipThread( Event *ev )
{
	world->skipthread = ev->GetString( 1 );
}

void CThread::PassToPathmanager( Event *ev )
{
	thePathManager.ProcessEvent( ev );
}

void CThread::StuffCommand( Event *ev )
{
	int i;
	str command;
	
	for( i = 1; i <= ev->NumArgs(); i++ )
	{
		command += ev->GetString( i );
		command += " ";
	}
	
	if ( command.length() )
	{
		gi.SendConsoleCommand( command.c_str() );
	}
}

void CThread::KillEnt( Event * ev )
{
	int num;
	Entity *ent;
	
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "No args passed in" );
		return;
	}
	
	num = ev->GetInteger( 1 );
	if ( ( num < 0 ) || ( num >= globals.max_entities ) )
	{
		ev->Error( "Value out of range.  Possible values range from 0 to %d.\n", globals.max_entities );
		return;
	}
	
	ent = G_GetEntity( num );
	ent->Damage( world, world, ent->max_health + 25.0f, vec_zero, vec_zero, vec_zero, 0, 0, 0 );
}

void CThread::RemoveEnt( Event * ev )
{
	int num;
	Entity *ent;
	
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "No args passed in" );
		return;
	}
	
	num = ev->GetInteger( 1 );
	if ( ( num < 0 ) || ( num >= globals.max_entities ) )
	{
		ev->Error( "Value out of range.  Possible values range from 0 to %d.\n", globals.max_entities );
		return;
	}
	
	ent = G_GetEntity( num );
	ent->PostEvent( Event( EV_Remove ), 0.0f );
}

void CThread::KillClass( Event * ev )
{
	int except;
	str classname;
	gentity_t * from;
	Entity *ent;
	
	if ( ev->NumArgs() < 1 )
	{
		ev->Error( "No args passed in" );
		return;
	}
	
	classname = ev->GetString( 1 );
	
	except = 0;
	if ( ev->NumArgs() == 2 )
	{
		except = ev->GetInteger( 2 );
	}
	
	for ( from = &g_entities[ game.maxclients ]; from < &g_entities[ globals.num_entities ]; from++ )
	{
		if ( !from->inuse )
		{
			continue;
		}
		
		assert( from->entity );
		
		ent = from->entity;
		
		if ( ent->entnum == except )
		{
			continue;
		}
		
		if ( ent->inheritsFrom( classname.c_str() ) )
		{
			ent->Damage( world, world, ent->max_health + 25.0f, vec_zero, vec_zero, vec_zero, 0, 0, 0 );
		}
	}
}

// RemoveActorsNamed - remove all actors in the game that have a matching name field
void CThread::RemoveActorsNamed( Event* ev )
{
	if ( ev->NumArgs() < 1 )
	{
		ev->Error( "No args passed in" );
		return;
	}
	
	str removename = ev->GetString( 1 );

	for( gentity_t* gent = &g_entities[ game.maxclients ]; 
		gent < &g_entities[ globals.num_entities ]; 
		gent++ )
	{
		if( !gent->inuse ) continue;
		assert( gent->entity );
		if( !gent->entity->inheritsFrom( "Actor" ) ) continue;

		Actor* act = static_cast< Actor* >( gent->entity );
		if( act->getName() == removename )
		{
			gent->entity->PostEvent( Event( EV_Remove ), 0.0f );
		}
	}
}

void CThread::RemoveClass( Event * ev )
{
	int except;
	str classname;
	gentity_t * from;
	Entity *ent;
	
	if ( ev->NumArgs() < 1 )
	{
		ev->Error( "No args passed in" );
		return;
	}
	
	classname = ev->GetString( 1 );
	
	except = 0;
	if ( ev->NumArgs() == 2 )
	{
		except = ev->GetInteger( 2 );
	}
	
	for ( from = &g_entities[ game.maxclients ]; from < &g_entities[ globals.num_entities ]; from++ )
	{
		if ( !from->inuse )
		{
			continue;
		}
		
		assert( from->entity );
		
		ent = from->entity;
		
		if ( ent->entnum == except )
			continue;
		
		if ( ent->inheritsFrom( classname.c_str() ) )
		{
			ent->PostEvent( Event( EV_Remove ), 0.0f );
		}
	}
}

//===============================================================
// Name:		doesEntityExist
// Class:		CThread
//
// Description: Determines if an entity with the specified name
//				exists.  The return value for the event is either
//				a 1 or a 0 ( true or false ).
// 
// Parameters:	Event* -- the event that triggered this call.
//
// Returns:		None
// 
//===============================================================

void CThread::doesEntityExist( Event *ev )
{
	if ( ev->IsEntityAt( 1 ) )
		ev->ReturnFloat( 1.0f );
	else
		ev->ReturnFloat( 0.0f );
}

void CThread::GetEntityEvent( Event *ev )
{
	TargetList *tlist;
	
	str name( ev->GetString( 1 ) );
	if ( ( name.length() > 0 ) && name[ 0 ] == '*' )
	{
		ev->ReturnEntity( G_GetEntity( atoi( &name[ 1 ] ) ) );
		return;
	}
	tlist = world->GetTargetList( name, false );
	
	//FIXME
	//ev->ReturnInteger( ( int )tlist );
	if ( tlist )
	{
		ev->ReturnEntity( tlist->GetNextEntity( NULL ) );
	}
	else
	{
		ev->ReturnEntity( NULL );
	}
}

void CThread::GetNextEntityEvent( Event *ev )
{
	TargetList *tlist;
	
	Entity *ent = 0;
	ent = ev->GetEntity( 1 );
	
	if ( !ent )
	{
		ev->ReturnEntity( NULL );
		return;
	}
	
	tlist = world->GetTargetList( ent->targetname, false );
	
	if ( tlist )
		ev->ReturnEntity( tlist->GetNextEntity( ent ) );
	else
		ev->ReturnEntity( NULL );
}

void CThread::CosDegrees( Event *ev )
{
	float degrees = ev->GetFloat( 1 );
	float radians = DEG2RAD( degrees );
	float result = cos( radians );
	
	ev->ReturnFloat( result );
}

void CThread::SinDegrees( Event *ev )
{
	float degrees = ev->GetFloat( 1 );
	float radians = DEG2RAD( degrees );
	float result = sin( radians );
	
	ev->ReturnFloat( result );
}

void CThread::CosRadians( Event *ev )
{
	float radians = ev->GetFloat( 1 );
	float result = cos( radians );
	
	ev->ReturnFloat( result );
}

void CThread::SinRadians( Event *ev )
{
	float radians = ev->GetFloat( 1 );
	float result = sin( radians );
	
	ev->ReturnFloat( result );
}

void CThread::ArcTanDegrees( Event *ev )
{
	float y = ev->GetFloat( 1 );
	float x = ev->GetFloat( 2 );
	float radians = atan2( y, x );
	float degrees = RAD2DEG( radians );
	
	ev->ReturnFloat( degrees );
}

void CThread::ScriptSqrt( Event *ev )
{
	/// Perform a sign-preserving square root ( i.e. sqrt( -16 ) = -4 )
	float x = ev->GetFloat( 1 );
	if( x < 0.0f )
	{
		x = static_cast<float>( -sqrt( -x ) );
	}
	else
	{
		x = static_cast<float>( sqrt( x ) );
	}
	ev->ReturnFloat( x );
}

void CThread::ScriptLog( Event *ev )
{
	float x = ev->GetFloat( 1 );

	ev->ReturnFloat( log( x ) );
}

void CThread::ScriptExp( Event *ev )
{
	float x = ev->GetFloat( 1 );

	ev->ReturnFloat( exp( x ) );
}

void CThread::RandomFloat( Event *ev )
{
	ev->ReturnFloat( G_Random( ev->GetFloat( 1 ) ) );
}

void CThread::RandomInteger( Event *ev )
{
	ev->ReturnFloat( (float)(int)G_Random( (float)ev->GetInteger( 1 ) ) );
}

void CThread::CameraCommand( Event * ev )
{
	Event *e;
	const char *cmd;
	int   i;
	int   n;
	
	if ( !ev->NumArgs() )
	{
		ev->Error( "Usage: cam [command] [arg 1]...[arg n]" );
		return;
	}
	
	cmd = ev->GetString( 1 );
	if ( Event::Exists( cmd ) )
	{
		e = new Event( cmd );
		e->SetSource( EV_FROM_SCRIPT );
		e->SetThread( this );
		e->SetLineNumber( ev->GetLineNumber() );
		
		n = ev->NumArgs();
		for( i = 2; i <= n; i++ )
		{
			e->AddToken( ev->GetToken( i ) );
		}
		
		CameraMan.ProcessEvent( e );
	}
	else
	{
		ev->Error( "Unknown camera command '%s'.\n", cmd );
	}
}

void CThread::SetLightStyle( Event *ev )
{
	lightStyles.SetLightStyle( ev->GetInteger( 1 ), ev->GetString( 2 ) );
}

void CThread::KillThreadEvent( Event *ev )
{
	str threadToKill;

	threadToKill = ev->GetString( 1 );

	if ( threadToKill == threadName )
	{
		gi.WDPrintf( "Trying to kill the current thread %s, this is very bad!\n", threadName.c_str() );
		return;
	}

	if ( threadToKill.length() == 0 )
	{
		gi.WDPrintf( "Trying to kill a thread with no name\n" );
		return;
	}

	Director.KillThread( threadToKill );
}

void CThread::SetThreadName( Event *ev )
{
	threadName = ev->GetString( 1 );
}

void CThread::GetCurrentEntity( Event *ev )
{
	if ( currentEntity )
		ev->ReturnEntity( currentEntity );
	else
		ev->ReturnEntity ( NULL );
}

void CThread::SetCurrentEntity( Entity *ent )
{
	if ( ent )
		currentEntity = ent;
}

void CThread::Parse( const char *filename )
{
	str      token;
	Script   script;
	int      eventnum;
	Event    *ev;

	// Native DF3 .dfscript (@version 1 / @kind data) path for camera_path and sound_manager.
	{
		char *raw = NULL;
		const int len = gi.FS_ReadFile( filename, (void **)&raw, true );
		if ( len >= 8 && raw && strncmp( raw, "@version", 8 ) == 0 )
		{
			hz_sv::DataTree doc;
			if ( hz_sv::ParseDataTree( raw, (size_t)len, filename, doc ) )
			{
				const int spawnEv = Event::FindEvent( "spawn" );
				for ( const hz_sv::DataNode &sec : doc.sections )
				{
					if ( !sec.isBlock || !spawnEv ) continue;
					const bool isCam = ( sec.name == "camera_path" );
					const bool isSnd = ( sec.name == "sound_manager" );
					if ( !isCam && !isSnd ) continue;
					for ( const hz_sv::DataNode &entry : sec.kids )
					{
						if ( !entry.isBlock ) continue;
						std::string cls = isCam ? "SplinePath" : "";
						if ( const hz_sv::DataNode *cn = entry.Kid( "classname" ) )
							if ( !cn->items.empty() ) cls = cn->items[0].text;
						if ( cls.empty() ) continue;
						Event *sev = new Event( spawnEv );
						sev->AddToken( cls.c_str() );
						for ( const hz_sv::DataNode &prop : entry.kids )
						{
							if ( prop.isBlock || prop.name == "classname" || prop.items.empty() ) continue;
							sev->AddToken( prop.name.c_str() );
							const hz_sv::DataItem &it = prop.items[0];
							if ( it.isVector )
							{
								std::string joined;
								for ( size_t vi = 0; vi < it.vec.size(); ++vi )
								{
									if ( vi > 0 ) joined.push_back( ' ' );
									joined += it.vec[vi];
								}
								sev->AddToken( joined.c_str() );
							}
							else
							{
								sev->AddToken( it.text.c_str() );
							}
						}
						ProcessEvent( sev );
					}
				}
				gi.FS_FreeFile( raw );
				return;
			}
			gi.FS_FreeFile( raw );
		}
		else if ( raw )
		{
			gi.FS_FreeFile( raw );
		}
	}

	script.LoadFile( filename );
	while( script.TokenAvailable( true ) )
	{
		token = script.GetToken( true );
		if ( token == "end" )
		{
			break;
		}
		
		eventnum = Event::FindEvent( token );
		if ( !eventnum )
		{
			gi.WDPrintf( "Unknown command '%s' in %s\n", token.c_str(), filename );
			script.SkipToEOL();
		}
		else
		{
			ev = new Event( eventnum );
			while( script.TokenAvailable( false ) )
            {
				ev->AddToken( script.GetToken( false ) );
            }
			
			ProcessEvent( ev );
		}
	}
}

void CThread::SendCommandToSlaves( const char *name, Event *ev )
{
	Event		   *sendevent;
	Entity	   *ent;
	TargetList  *tlist;
	int         i;
	int         num;
	
	if ( name && name[ 0 ] )
	{
		updateList.ClearObjectList();
		
		tlist = world->GetTargetList( str( name + 1 ) );
		num = tlist->list.NumObjects();
		for ( i = 1; i <= num; i++ )
		{
			ent = tlist->list.ObjectAt( i );
			
			assert( ent );
			
			sendevent = new Event( *ev );
			
			if ( !updateList.ObjectInList( ent->entnum ) )
			{
				updateList.AddObject( ent->entnum );
				
				// Tell the object that we're about to send it some orders
				ent->ProcessEvent( EV_Script_NewOrders );
			}
			
			// Send the command
			ent->ProcessEvent( sendevent );
		}
		
		if ( !num )
		{
			warning( "SendCommandToSlaves", "Could not find target %s in world.\n", name );
		}
	}
	
	//
	// free up the event
	//
	delete ev;
}

void CThread::ProcessCommand( int argc, const char **argv )
{
	str		command;
	str		name;
	Event		*event;
	Entity	*ent;
	
	if ( argc < 1 )
	{
		return;
	}
	
	name = argv[ 0 ];
	if ( argc > 1 )
	{
		command = argv[ 1 ];
	}
	
	// Check for object commands
	if ( name[ 0 ] == '$' )
	{
		if ( Event::FindEvent( command.c_str() ) )
		{
			event = new Event( command );
			event->SetSource( EV_FROM_SCRIPT );
			event->SetThread( this );
			event->SetLineNumber( 0 );
			event->AddTokens( argc - 2, &argv[ 2 ] );
			SendCommandToSlaves( name.c_str(), event );
		}
		return;
	}
	
	// Check for entnum commands
	if ( name[ 0 ] == '*' )
	{
		if ( !IsNumeric( &name[ 1 ] ) )
		{
			gi.WPrintf( "Expecting numeric value for * command, but found '%s'\n", &name[ 1 ] );
		}
		else if ( Event::FindEvent( command.c_str() ) )
		{
			ent = G_GetEntity( atoi( &name[ 1 ] ) );
			if ( ent )
            {
				event = new Event( command );
				event->SetSource( EV_FROM_SCRIPT );
				event->SetThread( this );
				event->SetLineNumber( 0 );
				event->AddTokens( argc - 2, &argv[ 2 ] );
				ent->ProcessEvent( event );
            }
			else
            {
				gi.WPrintf( "Entity not found for * command\n" );
            }
		}
		return;
	}
	
	// Handle global commands
	if ( Event::FindEvent( name.c_str() ) )
	{
		event = new Event( name );
		event->SetSource( EV_FROM_SCRIPT );
		event->SetThread( this );
		event->SetLineNumber( 0 );
		event->AddTokens( argc - 1, &argv[ 1 ] );
		if ( !ProcessEvent( event ) )
		{
			gi.WPrintf( "Invalid global command '%s'\n", name.c_str() );
		}
	}
}

void CThread::Archive( Archiver &arc )
{
	Interpreter::Archive( arc );
	
	arc.ArchiveFloat( &waitUntil );
	
	// save waiting for thread
	
	arc.ArchiveSafePointer( &waitingForThread );
	
	arc.ArchiveString( &waitingForDeath );
	arc.ArchiveBoolean( &waitingForPlayer );
	
	arc.ArchiveSafePointer( &waitingFor );
	
	arc.ArchiveInteger( &waitingNumObjects );
	
	arc.ArchiveSafePointer( &currentEntity );
}

void CThread::SetFloatVar( Event *ev )
{
	str var_name;
	const char *real_var_name;
	float value;
	
	var_name = ev->GetString( 1 );
	value    = ev->GetFloat( 2 );
	
	if ( strncmp( var_name.c_str(), "level.", 6 ) == 0 )
	{
		real_var_name = var_name.c_str() + 6;
		levelVars.SetVariable( real_var_name, value );
	}
	else if ( strncmp( var_name.c_str(), "game.", 5 ) == 0 )
	{
		real_var_name = var_name.c_str() + 5;
		gameVars.SetVariable( real_var_name, value );
	}
}

void CThread::SetVectorVar( Event *ev )
{
	str var_name;
	const char *real_var_name;
	Vector value;
	
	var_name = ev->GetString( 1 );
	value    = ev->GetVector( 2 );
	
	if ( strncmp( var_name.c_str(), "level.", 6 ) == 0 )
	{
		real_var_name = var_name.c_str() + 6;
		levelVars.SetVariable( real_var_name, value );
	}
	else if ( strncmp( var_name.c_str(), "game.", 5 ) == 0 )
	{
		real_var_name = var_name.c_str() + 5;
		gameVars.SetVariable( real_var_name, value );
	}
}

void CThread::SetStringVar( Event *ev )
{
	str var_name;
	const char *real_var_name;
	str value;
	
	var_name = ev->GetString( 1 );
	value    = ev->GetString( 2 );
	
	if ( strncmp( var_name.c_str(), "level.", 6 ) == 0 )
	{
		real_var_name = var_name.c_str() + 6;
		levelVars.SetVariable( real_var_name, value );
	}
	else if ( strncmp( var_name.c_str(), "game.", 5 ) == 0 )
	{
		real_var_name = var_name.c_str() + 5;
		gameVars.SetVariable( real_var_name, value );
	}
}

void CThread::RemoveVariable( Event* ev )
{
	str var_name;
	const char* real_var_name;

	var_name = ev->GetString( 1 );

	if ( strncmp( var_name.c_str(), "level.", 6 ) == 0 )
	{
		real_var_name = var_name.c_str() + 6;
		levelVars.RemoveVariable( real_var_name );
	}
	else if ( strncmp( var_name.c_str(), "game.", 5 ) == 0 )
	{
		real_var_name = var_name.c_str() + 5;
		gameVars.RemoveVariable( real_var_name );
	}
}

void CThread::GetFloatVar( Event *ev )
{
	str var_name;
	const char *real_var_name;
	ScriptVariable *var = NULL;
	
	var_name = ev->GetString( 1 );
	
	if ( strncmp( var_name.c_str(), "level.", 6 ) == 0 )
	{
		real_var_name = var_name.c_str() + 6;
		var = levelVars.GetVariable( real_var_name );
	}
	else if ( strncmp( var_name.c_str(), "game.", 5 ) == 0 )
	{
		real_var_name = var_name.c_str() + 5;
		var = gameVars.GetVariable( real_var_name );
	}
	
	if ( var )
		ev->ReturnFloat( var->floatValue() );
	else
	{
		gi.WDPrintf( "%s variable not found\n", var_name.c_str() );
		ev->ReturnFloat( 0.0f );
	}
}

void CThread::GetVectorVar( Event *ev )
{
	str var_name;
	const char *real_var_name;
	ScriptVariable *var = NULL;
	
	var_name = ev->GetString( 1 );
	
	if ( strncmp( var_name.c_str(), "level.", 6 ) == 0 )
	{
		real_var_name = var_name.c_str() + 6;
		var = levelVars.GetVariable( real_var_name );
	}
	else if ( strncmp( var_name.c_str(), "game.", 5 ) == 0 )
	{
		real_var_name = var_name.c_str() + 5;
		var = gameVars.GetVariable( real_var_name );
	}
	
	if ( var )
		ev->ReturnVector( var->vectorValue() );
	else
	{
		gi.WDPrintf( "%s variable not found\n", var_name.c_str() );
		ev->ReturnVector( vec_zero );
	}
}

void CThread::GetStringVar( Event *ev )
{
	str var_name;
	const char *real_var_name;
	ScriptVariable *var = NULL;
	
	var_name = ev->GetString( 1 );
	
	if ( strncmp( var_name.c_str(), "level.", 6 ) == 0 )
	{
		real_var_name = var_name.c_str() + 6;
		var = levelVars.GetVariable( real_var_name );
	}
	else if ( strncmp( var_name.c_str(), "game.", 5 ) == 0 )
	{
		real_var_name = var_name.c_str() + 5;
		var = gameVars.GetVariable( real_var_name );
	}
	
	if ( var )
		ev->ReturnString( var->stringValue() );
	else
	{
		gi.WDPrintf( "%s variable not found\n", var_name.c_str() );
		ev->ReturnString( "\n" );
	}
}

void CThread::doesVarExist( Event *ev )
{
	str var_name;
	const char *real_var_name;
	ScriptVariable *var = NULL;
	
	var_name = ev->GetString( 1 );
	
	if ( strncmp( var_name.c_str(), "level.", 6 ) == 0 )
	{
		real_var_name = var_name.c_str() + 6;
		var = levelVars.GetVariable( real_var_name );
	}
	else if ( strncmp( var_name.c_str(), "game.", 5 ) == 0 )
	{
		real_var_name = var_name.c_str() + 5;
		var = gameVars.GetVariable( real_var_name );
	}
	
	if ( var )
		ev->ReturnFloat( 1.0f );
	else
		ev->ReturnFloat( 0.0f );
}

void CThread::CenterPrint( Event *ev )
{
	int         j;
	gentity_t   *other;
	
	for( j = 0; j < game.maxclients; j++ )
	{
		other = &g_entities[ j ];
		if ( other->inuse && other->client )
		{
			gi.centerprintf( other, CENTERPRINT_IMPORTANCE_NORMAL, ev->GetString( 1 ) );
		}
	}
}

void CThread::isActorDead( Event *ev )
{
	ev->ReturnInteger( isActorDead( ev->GetString( 1 ) ) );
}

qboolean CThread::isActorDead( const str &actor_name )
{
	Actor *act;
	
	act = GetActor( actor_name );
	
	if ( !act || act->deadflag || ( act->health <= 0 ) )
		return true;
	
	return false;
}

void CThread::isActorAlive( Event *ev )
{
	ev->ReturnFloat( isActorAlive( ev->GetString( 1 ) ) );
}

qboolean CThread::isActorAlive( const str &actor_name )
{
	Actor *act;
	
	act = GetActor( actor_name );
	
	if ( !act || act->deadflag || ( act->health <= 0 ) )
		return false;
	
	return true;
}

void CThread::SendClientCommand( Event *ev )
{
	Entity	*entity;
	Player	*player;
	str		builtCommand;
	int		i;
	
	
	// Get the player
	
	entity = ev->GetEntity( 1 );
	
	if ( !entity->isSubclassOf( Player ) )
		return;
	
	player = (Player *)entity;
	
	// Build the command
	
	builtCommand += "stufftext";
	
	builtCommand += " \"";
	
	for ( i = 2 ; i <= ev->NumArgs() ; i++ )
	{
		builtCommand += " ";
		
		builtCommand += ev->GetString( i );
	}
	
	builtCommand += "\"\n";
	
	gi.SendServerCommand( player->edict - g_entities, builtCommand.c_str() );
}

void CThread::GetNumFreeReliableServerCommands( Event* ev )
{
	Entity* entity;
	Player* player;
	int i;

	entity = ev->GetEntity( 1 );
	if( !entity->isSubclassOf( Player ) )
	{
		ev->ReturnFloat( 0.0 );
		return;
	}

	player = (Player*) entity;

	i = gi.GetNumFreeReliableServerCommands( player->edict - g_entities );
	ev->ReturnFloat( i );
}

void CThread::SendClientVar( Event *ev )
{
	Entity	*entity;
	Player	*player;
	str		builtCommand;
	str		varName;
	str		realVarName;
	ScriptVariable *var = NULL;
	str		levelVarPrefix = "level.";
	
	
	// Get the player
	
	entity = ev->GetEntity( 1 );
	
	if ( !entity->isSubclassOf( Player ) )
		return;
	
	player = (Player *)entity;
	
	// Build the command
	
	builtCommand += "stufftext";
	
	builtCommand += " \"SetClientVar ";
	
	// Add the variable name
	
	varName = ev->GetString( 2 );
	
	if ( strnicmp( varName.c_str(), levelVarPrefix.c_str(), levelVarPrefix.length() ) != 0 )
	{
		gi.WDPrintf( "SendClientVar can only send level vars, %s not allowed\n", varName.c_str() );
		return;
	}
	
	realVarName = varName.c_str() + levelVarPrefix.length();
	
	builtCommand += realVarName;
	
	// Add the variable value
	
	builtCommand += " ";
	
	var = levelVars.GetVariable( realVarName );
	
	if ( var )
		builtCommand += var->stringValue();
	else
		return;
	
	builtCommand += "\"\n";
	
	// Send the command
	
	gi.SendServerCommand( player->edict - g_entities, builtCommand.c_str() );
}

//===============================================================
// Name:		ModEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_Mod event.
//				Gets the integer remainder of a division.
// 
// Parameters:	Event* -- Argument 1 is the nominator.
//						  Argument 2 is the denominator.
//						  Return cache is the integer remainder.
//
// Returns:		None
// 
//===============================================================
void CThread::ModEvent( Event *ev )
{
	assert( ev );
	if ( ev->NumArgs() != 2 )
	{
		ev->Error("Usage: variable = %s( nominator, denominator)\n", ev->getName());
		return ;
	}
	
	int	nominator	= ev->GetInteger( 1 );
	int	denominator = ev->GetInteger( 2 );
	if ( denominator == 0 || ( nominator == INT_MIN && denominator == -1 ) )
	{
		ev->ReturnFloat( 0.0f );
		return;
	}
	int	remainder	= nominator % denominator ;
	ev->ReturnFloat( static_cast<float>( remainder ) );
}

//===============================================================
// Name:		DivEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_Div event.
//				Gets the integer result of a division.
// 
// Parameters:	Event* -- Argument 1 is the nominator
//						  Argument 2 is the denominator
//						  Return cache is the integer result
//
// Returns:		None
// 
//===============================================================
void CThread::DivEvent( Event *ev )
{
	assert( ev );
	if ( ev->NumArgs() != 2 )
	{
		ev->Error("Usage: variable = %s( nominator, denominator )\n", ev->getName());
		return ;
	}
	
	int	nominator	= ev->GetInteger( 1 );
	int	denominator	= ev->GetInteger( 2 );
	if ( denominator == 0 || ( nominator == INT_MIN && denominator == -1 ) )
	{
		ev->ReturnFloat( 0.0f );
		return;
	}
	int	result		= nominator / denominator ;
	
	ev->ReturnFloat( static_cast<float>( result ) );
}

//===============================================================
// Name:		VectorScaleEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorScaleEvent.
//				Scales a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to scale (vector)
//						  Argument 2 is the amount to scale (float)
//						  Return cache is the scaled vector.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorScaleEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 2 )
	{
		ev->Error("Usage: vectorvariable = %s( vector, scale_value )\n", ev->getName());
		return ;
	}
	
	Vector	v		= ev->GetVector( 1 );
	float	scaler	= ev->GetFloat( 2 );
	Vector returnVector = v * scaler ;
	
	ev->ReturnVector( returnVector );
}

//===============================================================
// Name:		VectorDotEvent
// Class:		CThread
//
// Description: Handles EV_ScriptThread_VectorDotEvent.
//				Gets the dot product of two vectors.
// 
// Parameters:	Event* -- Argument 1 is the first vector.
//						  Argument 2 is the second vector.
//						  Return cache is the dot product value.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorDotEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 2 )
	{
		ev->Error("Usage: floatvariable = %s( vector, vector )\n", ev->getName());
		return ;
	}
	
	Vector	v1		= ev->GetVector( 1 );
	Vector	v2		= ev->GetVector( 2 );
	float	result	= Vector::Dot( v1, v2 );
	
	ev->ReturnFloat( result );
}

//===============================================================
// Name:		VectorCrossEvent
// Class:		CThread
//
// Description: Handles EV_ScriptThread_VectorCrossEvent.
//				Gets the cross product of two vectors.
// 
// Parameters:	Event* -- Argument 1 is the first vector.
//						  Argument 2 is the second vector.
//						  Return cache is the cross product value.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorCrossEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 2 )
	{
		ev->Error("Usage: vectorvariable = %s( vector, vector )\n", ev->getName());
		return ;
	}
	
	Vector	v1		= ev->GetVector( 1 );
	Vector	v2		= ev->GetVector( 2 );
	Vector	result ;
	result.CrossProduct( v1, v2 );
	
	ev->ReturnVector( result );
}

//===============================================================
// Name:		VectorLengthEvent
// Class:		CThread
//
// Description: Handles EV_ScriptThread_VectorLengthEvent.
//				Gets the length of a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to get the length of.
//						  Return cache is the vector length.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorLengthEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: floatvariable = %s( vector )\n", ev->getName());
		return ;
	}
	
	Vector v1 = ev->GetVector( 1 );
	ev->ReturnFloat( v1.length() );
}

//===============================================================
// Name:		VectorNormalizeEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorNormalizeEvent.  
//				Normalizes a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to normalize.
//						  Return cache is the normalized vector.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorNormalizeEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: vectorvariable = %s( vector )\n", ev->getName());
		return ;
	}
	
	Vector v1 = ev->GetVector( 1 );
	v1.normalize();
	ev->ReturnVector( v1 );
}

//===============================================================
// Name:		VectorGetXEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorGetXEvent.
//				Gets the x value from a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to get x from.
//						  Return cache is the x value.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorGetXEvent( Event *ev )
{
	assert( ev );
	
	if (ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: floatvariable = %s( vector )\n", ev->getName());
		return ;
	}
	
	Vector v1 = ev->GetVector( 1 );
	ev->ReturnFloat( v1.x ) ;
}

//===============================================================
// Name:		VectorGetYEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorGetXEvent.
//				Gets the y value from a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to get y from.
//						  Return cache is the y value.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorGetYEvent( Event *ev )
{
	assert( ev );
	
	if (ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: floatvariable = %s( vector )\n", ev->getName());
		return ;
	}
	
	Vector v1 = ev->GetVector( 1 );
	ev->ReturnFloat( v1.y ) ;
}

//===============================================================
// Name:		VectorGetZEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorGetXEvent.
//				Gets the z value from a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to get z from.
//						  Return cache is the z value.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorGetZEvent( Event *ev )
{
	assert( ev );
	
	if (ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: floatvariable = %s( vector )\n", ev->getName());
		return ;
	}
	
	Vector v1 = ev->GetVector( 1 );
	ev->ReturnFloat( v1.z ) ;
}

//===============================================================
// Name:		VectorSetXEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorSetXEvent.
//				Sets the x value for a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to set the x of.
//						  Argument 2 is the x value for the vector
//						  Return cache is the resulting vector.
//							
//
// Returns:		None
// 
//===============================================================
void CThread::VectorSetXEvent( Event *ev )
{
	assert( ev );
	
	if (ev->NumArgs() != 2 )
	{
		ev->Error( "Usage: vectorvariable = %s( vector, x_value )\n", ev->getName());
		return ;
	}
	
	Vector v1 = ev->GetVector( 1 );
	v1.x = ev->GetFloat( 2 );
	ev->ReturnVector( v1 );
}

//===============================================================
// Name:		VectorSetYEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorSetYEvent.
//				Sets the y value for a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to set the y of.
//						  Argument 2 is the y value for the vector
//						  Return cache is the resulting vector.
//							
//
// Returns:		None
// 
//===============================================================
void CThread::VectorSetYEvent( Event *ev )
{
	assert( ev );
	
	if (ev->NumArgs() != 2 )
	{
		ev->Error( "Usage: vectorvariable = %s( vector, y_value )\n", ev->getName());
		return ;
	}
	
	Vector v1 = ev->GetVector( 1 );
	v1.y = ev->GetFloat( 2 );
	ev->ReturnVector( v1 );
}

//===============================================================
// Name:		VectorSetZEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorSetZEvent.
//				Sets the z value for a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to set the z of
//						  Argument 2 is the z value for the vector
//						  Return cache is the resulting vector.
//							
// Returns:		None
// 
//===============================================================
void CThread::VectorSetZEvent( Event *ev )
{
	assert( ev );
	
	if (ev->NumArgs() != 2 )
	{
		ev->Error( "Usage: vectorvariable = %s( vector, z_value )\n", ev->getName());
		return ;
	}
	
	Vector v1 = ev->GetVector( 1 );
	v1.z = ev->GetFloat( 2 );
	ev->ReturnVector( v1 );
}

//===============================================================
// Name:		VectorForwardEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorForwardEvent.
//				Gets the forward vector of a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to get the forward of.
//						  Return cache is the forward vector.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorForwardEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: floatvariable = %s( vector )\n", ev->getName());
		return ;
	}
	
	Vector forward ;
	Vector v1 = ev->GetVector( 1 );
	v1.AngleVectors( &forward );
	ev->ReturnVector( forward );
}

//===============================================================
// Name:		VectorLeftEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorLeftEvent.
//				Gets the left vector of a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to get the left of.
//						  Return cache is the left vector.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorLeftEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: floatvariable = %s( vector )\n", ev->getName());
		return ;
	}
	
	Vector left ;
	Vector v1 = ev->GetVector( 1 );
	v1.AngleVectors( 0, &left );
	ev->ReturnVector( left );
}

//===============================================================
// Name:		VectorUpEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_VectorUpEvent.
//				Gets the up vector of a vector.
// 
// Parameters:	Event* -- Argument 1 is the vector to get the up of.
//						  Return cache is the up vector.
//
// Returns:		None
// 
//===============================================================
void CThread::VectorUpEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: floatvariable = %s( vector )\n", ev->getName());
		return ;
	}
	
	Vector up ;
	Vector v1 = ev->GetVector( 1 );
	v1.AngleVectors( 0, 0, &up );
	ev->ReturnVector( up );
}

//===============================================================
// Name:		vectorToString
// Class:		CThread
//
// Description: Converts a vector to a string
// 
// Parameters:	Event *ev				- contains a vector
//
// Returns:		None
// 
//===============================================================

void CThread::vectorToString( Event *ev )
{
	str stringResult;
	Vector vectorToConvert;
	
	vectorToConvert = ev->GetVector( 1 );
	
	stringResult = "\"";
	stringResult += vectorToConvert.x;
	stringResult += " ";
	stringResult += vectorToConvert.y;
	stringResult += " ";
	stringResult += vectorToConvert.z;
	stringResult += "\"";
	
	ev->ReturnString( stringResult );
}

//===============================================================
// Name:		TargetOfEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_TargetOfEvent.
//				Gets the target of an entity.
// 
// Parameters:	Event* -- Argument 1 is the entity whose target you want.
//						  Return cache is the name of the target,
//						  or the empty string if no target.
//
// Returns:		None
// 
//===============================================================
void CThread::TargetOfEvent( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: stringvariable = %s( entity )\n", ev->getName());
		return ;
	}
	
	Entity *entity = ev->GetEntity( 1 );
	if ( !entity )
	{
		ev->Error( "First argument of %s is not an entity!\n", ev->getName());
		return ;
	}
	
	const char *target = entity->Target();
	ev->ReturnString( target ? target : "" );
}

//===============================================================
// Name:		FloorEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_FloorEvent,
//				Floors the specified floor.
// 
// Parameters:	Event* -- Argument 1 is the float you want the
//						  floor of.
//
// Returns:		None
// 
//===============================================================
void CThread::FloorEvent( Event *ev )
{
	assert( ev );
	
	float value = ev->GetFloat( 1 );
	ev->ReturnFloat( floor( value ) );
}

//===============================================================
// Name:		CeilEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_CeilEvent,
//				Ceils the specified float.
// 
// Parameters:	Event* -- Argument 1 is the float you want the 
//						  ceil of.
//
// Returns:		None
// 
//===============================================================
void CThread::CeilEvent( Event *ev )
{
	assert( ev );
	float value = ev->GetFloat( 1 );
	ev->ReturnFloat( ceil( value ) );
}

//===============================================================
// Name:		RoundEvent
// Class:		CThread
//
// Description: Handles the EV_ScriptThread_RoundEvent.
//				Rounds the specified float.
// 
// Parameters:	Event* -- Argument 1 is the float you want to round.
//
// Returns:		None
// 
//===============================================================
void CThread::RoundEvent( Event *ev )
{
	assert( ev );
	
	float value = ev->GetFloat( 1 );
	float remainder = value - floor(value) ;
	ev->ReturnFloat( (remainder >= 0.5) ? ceil( value ) : floor( value ) );
}

//--------------------------------------------------------------
//
// Name:			SetGameplayFloat
// Class:			CThread
//
// Description:		Sets properties on the gameplay database.
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void CThread::SetGameplayFloat( Event *ev )
{
	const char *objname = 0;
	const char *propname = 0;
	float value = 1.0f;
	
	// Check for not enough args
	if ( ev->NumArgs() < 3 )
		return;
	
	objname = ev->GetString( 1 );
	propname = ev->GetString( 2 );
	value = ev->GetFloat( 3 );
	
	GameplayManager::getTheGameplayManager()->setFloatValue(objname, propname, value);
}

//--------------------------------------------------------------
//
// Name:			GetGameplayString
// Class:			CThread
//
// Description:		Gets a gameplay database property string value.
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void CThread::GetGameplayString( Event *ev )
{
	const char *objname = 0;
	const char *propname = 0;
	
	// Check for not enough args
	if ( ev->NumArgs() < 2 )
	{
		ev->Error( "getgameplaystring: Wrong number of arguments. getgameplaystring objname propertyname" );
		return;
	}
	
	objname = ev->GetString( 1 );
	propname = ev->GetString( 2 );
	
	str stringvalue = GameplayManager::getTheGameplayManager()->getStringValue( objname, propname );
	ev->ReturnString( stringvalue.c_str() );
}

//--------------------------------------------------------------
//
// Name:			GetGameplayFloat
// Class:			CThread
//
// Description:		Gets a gameplay database property float value.
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void CThread::GetGameplayFloat( Event *ev )
{
	const char *objname = 0;
	const char *propname = 0;
	
	// Check for not enough args
	if ( ev->NumArgs() < 2 )
	{
		ev->Error( "getgameplayfloat: Wrong number of arguments. getgameplayfloat objname propertyname" );
		return;
	}
	
	objname = ev->GetString( 1 );
	propname = ev->GetString( 2 );
	
	float floatvalue = GameplayManager::getTheGameplayManager()->getFloatValue( objname, propname );
	ev->ReturnFloat( floatvalue );
}

//--------------------------------------------------------------
//
// Name:			SetGameplayString
// Class:			CThread
//
// Description:		Sets properties on the gameplay database.
//
// Parameters:		Event *ev
//
// Returns:			None
//
//--------------------------------------------------------------
void CThread::SetGameplayString( Event *ev )
{
	const char *objname = 0;
	const char *propname = 0;
	const char *valuestr = 0;
	
	// Check for not enough args
	if ( ev->NumArgs() < 3 )
		return;
	
	objname = ev->GetString( 1 );
	propname = ev->GetString( 2 );
	valuestr = ev->GetString( 3 );
	
	GameplayManager::getTheGameplayManager()->setStringValue(objname, propname, valuestr);
}

//===============================================================
// Name:		GetIntegerFromString
// Class:		CThread
//
// Description: Retreives the first integer value found in the
//				event's first argument (which must be a string).
//
//				The value is returned in the event's return field.
// 
// Parameters:	Event -- the event that triggered this call
//
// Returns:		None
// 
//===============================================================
void CThread::GetIntegerFromString( Event *ev )
{
	assert( ev );
	
	const char  *valueText	= 0 ;
	char		*text		= 0 ;
	char		 buffer[256] ;
	
	Q_strncpyz( buffer, ev->GetString( 1 ), sizeof( buffer ) );
	text = buffer ;
	
	while ( text && *text )
	{
		if ( ( *text < '0' ) ||  ( *text > '9') )
		{
			text++ ;
			continue ;
		}
		valueText = text ;
		while ( text && *text )
		{
			if ( ( *text < '0') || ( *text > '9' ) )
			{
				*text = 0 ;
				break ;
			}
			text++ ;
		}
		break ;
	}
	
	int value = valueText ? atoi( valueText ) : 0;
	ev->ReturnInteger( value );
}

//===============================================================
// Name:		CreateCinematic
// Class:		CThread
//
// Description: Creates a new cinematic with the specified name.
//				Loads the corresponding cinematic from disk.  Once
//				loaded, events can be called on the cinematic directly
//				to set it up and play it.
// 
// Parameters:	Event* -- EV_ScriptThread_CreateCinematic.
//					- First argument must be string name without .cin extension.
//
// Returns:		None
// 
//===============================================================
void CThread::CreateCinematic( Event *ev )
{
	assert( ev );
	
	if ( ev->NumArgs() != 1 ) 
	{
		ev->Error( "script usage: entity cin = createCinematic <cinematicWithoutCinExtension\n" );
		return ;
	}
	
	str cinematicName = ev->GetString( 1 );
	Cinematic *cinematic = theCinematicArmature.createCinematic( cinematicName );
	ev->ReturnEntity( cinematic );
}

//===============================================================
// Name:		GetLevelTime
// Class:		CThread
//
// Description:	Returns the level.time to the script.
// Parameters:	Event* -- EV_ScriptThread_GetTime
// Returns:		none
//===============================================================
void CThread::GetLevelTime( Event* ev )
{
	assert( ev );
	ev->ReturnFloat( level.time );
}

void CThread::disconnectPathnodes( Event *ev )
{
	thePathManager.disconnectNodes( ev->GetString( 1 ), ev->GetString( 2 ) );
}

void CThread::connectPathnodes( Event *ev )
{
	thePathManager.connectNodes( ev->GetString( 1 ), ev->GetString( 2 ) );
}
