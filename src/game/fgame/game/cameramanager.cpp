// GAME-11: Decomposed from camera.cpp
#include "_pch_cpp.h"
#include "entity.h"
#include "trigger.h"
#include "camera.h"
#include "bspline.h"
#include "player.h"

CameraManager CameraMan;


/******************************************************************************

  Camera Manager

******************************************************************************/

Event EV_CameraManager_NewPath
(
	"new",
	EV_CONSOLE,
	NULL,
	NULL,
	"Starts a new path."
);
Event EV_CameraManager_SetPath
(
	"setpath",
	EV_CONSOLE,
	"e",
	"path",
	"Sets the new path."
);
Event EV_CameraManager_SetTargetName
(
	"settargetname",
	EV_CONSOLE,
	"s",
	"targetname",
	"Set the targetname."
);
Event EV_CameraManager_SetTarget
(
	"settarget",
	EV_CONSOLE,
	"s",
	"target",
	"Set the trigger target."
);
Event EV_CameraManager_AddPoint
(
	"add",
	EV_CONSOLE,
	NULL,
	NULL,
	"Add a new point to the camera path where the player is standing."
);
Event EV_CameraManager_DeletePoint
(
	"delete",
	EV_CONSOLE,
	NULL,
	NULL,
	"Delete the current path node."
);
Event EV_CameraManager_MovePlayer
(
	"moveplayer",
	EV_CONSOLE,
	NULL,
	NULL,
	"Move the player to the current path node position."
);
Event EV_CameraManager_ReplacePoint
(
	"replace",
	EV_CONSOLE,
	NULL,
	NULL,
	"Replace the current path node position/angle with the player's."
);	
Event EV_CameraManager_NextPoint
(
	"next",
	EV_CONSOLE,
	NULL,
	NULL,
	"Go to the next path node."
);
Event EV_CameraManager_PreviousPoint
(
	"prev",
	EV_CONSOLE,
	NULL,
	NULL,
	"Go to the previous path node."
);
Event EV_CameraManager_ShowPath
(
	"showpath",
	EV_CONSOLE,
	"E",
	"path",
	"Shows the specified path."
);
Event EV_CameraManager_ShowingPath
(
	"_showing_path",
	EV_CONSOLE,
	NULL,
	NULL,
	"Internal event for showing the path."
);
Event EV_CameraManager_HidePath
(
	"hidepath",
	EV_CONSOLE,
	NULL,
	NULL,
	"Hides the paths."
);
Event EV_CameraManager_PlayPath
(
	"play",
	EV_CONSOLE,
	"E",
	"path",
	"Play the current path or the specified one once."
);
Event EV_CameraManager_PlayKFCPath
(
	"playKFCpath",
	EV_CONSOLE,
	"sFV",
	"kfc_filename yaw_offset origin_offset",
	"Loads a key-framed camera path (.KFC) file.  Yaw_offset and origin_offset are optional."
);
Event EV_CameraManager_DestroyKFCPath
(
	"destroyKFCpath",
	EV_CODEONLY,
	"E",
	"path",
	"Delete the specified .kfc file."
);
Event EV_CameraManager_LoopPath
(
	"loopPath",
	EV_CONSOLE,
	"E",
	"path",
	"Loop the current path or the specified one."
);
Event EV_CameraManager_StopPlayback
(
	"stop",
	EV_CONSOLE | EV_SCRIPTONLY,
	NULL,
	NULL,
	"Stop the camera playing path."
);
Event EV_CameraManager_Watch
(
	"watch",
	EV_SCRIPTONLY,
	"s",
	"watch",
	"Set the current path node to watch something."
);
Event EV_CameraManager_NoWatch
(
	"nowatch",
	EV_CONSOLE | EV_SCRIPTONLY,
	NULL,
	NULL,
	"Set the current path node to watch nothing."
);
Event EV_CameraManager_Fov
(
	"setfov",
	EV_CONSOLE,
	"s",
	"newFOV",
	"Set the fov at the current path node."
);
Event EV_CameraManager_FadeTime
(
	"setfadetime",
	EV_CONSOLE,
	"f",
	"newFadeTime",
	"Set the fadetime of the current path node."
);
Event EV_CameraManager_Speed
(
	"setspeed",
	EV_CONSOLE,
	"f",
	"speed",
	"Set the speed of the camera at the current path node."
);
Event EV_CameraManager_Save
(
	"save",
	EV_CONSOLE,
	"s",
	"filename",
	"Saves the camera path."
);
Event EV_CameraManager_Load
(
	"load",
	EV_CONSOLE,
	"s",
	"filename",
	"Loads a camera path."
);
Event EV_CameraManager_SaveMap
(
	"savemap",
	EV_CONSOLE,
	"s",
	"filename",
	"Saves the camera path to a map file."
);
Event EV_CameraManager_SetThread
(
	"setthread",
	EV_SCRIPTONLY,
	"s",
	"thread",
	"Sets the thread for the current path node."
);
Event EV_CameraManager_UpdateInput
(
	"updateinput",
	EV_CONSOLE,
	NULL,
	NULL,
	"Updates the current node with user interface values."
);
Event EV_CameraManager_NextPath
(
	"nextpath",
	EV_CONSOLE,
	NULL,
	NULL,
	"Go to the next path."
);
Event EV_CameraManager_PreviousPath
(
	"prevpath",
	EV_CONSOLE,
	NULL,
	NULL,
	"Go to the previous path."
);
Event EV_CameraManager_RenamePath
(
	"renamepath",
	EV_CONSOLE,
	"s",
	"newName",
	"Rename the path to the new name."
);

CLASS_DECLARATION( Listener, CameraManager, NULL )
{
	{ &EV_CameraManager_NewPath,			&CameraManager::NewPath },
	{ &EV_CameraManager_SetPath,			&CameraManager::SetPath },
	{ &EV_CameraManager_SetTargetName,		&CameraManager::SetTargetName },
	{ &EV_CameraManager_SetTarget,			&CameraManager::SetTarget },
	{ &EV_CameraManager_SetThread,			&CameraManager::SetThread },
	{ &EV_CameraManager_SetPath,			&CameraManager::SetPath },
	{ &EV_CameraManager_AddPoint,			&CameraManager::AddPoint },
	{ &EV_CameraManager_ReplacePoint,		&CameraManager::ReplacePoint },
	{ &EV_CameraManager_DeletePoint,		&CameraManager::DeletePoint },
	{ &EV_CameraManager_MovePlayer,			&CameraManager::MovePlayer },
	{ &EV_CameraManager_NextPoint,			&CameraManager::NextPoint },
	{ &EV_CameraManager_PreviousPoint,		&CameraManager::PreviousPoint },
	{ &EV_CameraManager_ShowPath,			&CameraManager::ShowPath },
	{ &EV_CameraManager_ShowingPath,		&CameraManager::ShowingPath },
	{ &EV_CameraManager_HidePath,			&CameraManager::HidePath },
	{ &EV_CameraManager_PlayPath,			&CameraManager::PlayPath },
	{ &EV_CameraManager_PlayKFCPath,		&CameraManager::PlayKFCPath },
	{ &EV_CameraManager_DestroyKFCPath,		&CameraManager::DestroyKFCPath },
	{ &EV_CameraManager_LoopPath,			&CameraManager::LoopPath },
	{ &EV_CameraManager_StopPlayback,		&CameraManager::StopPlayback },
	{ &EV_CameraManager_Watch,				&CameraManager::Watch },
	{ &EV_CameraManager_NoWatch,			&CameraManager::NoWatch },
	{ &EV_CameraManager_Fov,				&CameraManager::Fov },
	{ &EV_CameraManager_FadeTime,			&CameraManager::FadeTime },
	{ &EV_CameraManager_Speed,				&CameraManager::Speed },
	{ &EV_CameraManager_Save,				&CameraManager::Save },
	{ &EV_CameraManager_Load,				&CameraManager::Load },
	{ &EV_CameraManager_SaveMap,			&CameraManager::SaveMap },
	{ &EV_CameraManager_UpdateInput,		&CameraManager::UpdateEvent },
	{ &EV_CameraManager_NextPath,			&CameraManager::NextPath },
	{ &EV_CameraManager_PreviousPath,		&CameraManager::PreviousPath },
	{ &EV_CameraManager_RenamePath,			&CameraManager::RenamePath },

	{ NULL, NULL }
};


//---------------------------------------------------------------------------
// CameraManager_GetPlayer
//---------------------------------------------------------------------------
Player *CameraManager_GetPlayer( void )
{
	assert( g_entities[ 0 ].entity && g_entities[ 0 ].entity->isSubclassOf( Player ) );
	if ( !g_entities[ 0 ].entity || !( g_entities[ 0 ].entity->isSubclassOf( Player ) ) )
	{
		gi.WPrintf( "No player found.\n" );
		return NULL;
	}

	return ( Player * )g_entities[ 0 ].entity;
}


//---------------------------------------------------------------------------
// CameraManager::CameraManager()
//---------------------------------------------------------------------------
CameraManager::CameraManager()
{
	pathList.ClearObjectList();
	path = NULL;
	current = NULL;
	cameraPath_dirty = true;
	speed = 1;
	watch = 0;
	cam = NULL;
	isPreviewPlaybackRunning = false;
}


//---------------------------------------------------------------------------
// CameraManager::UpdateUI
//---------------------------------------------------------------------------
void CameraManager::UpdateUI( void )
{
	int   num;
	SplinePath *next;
	float temp;

	//
	// set path name
	//
	gi.cvar_set( "cam_filename", pathName );
	if ( current )
	{
		gi.cvar_set( "cam_origin", va( "%.2f %.2f %.2f", current->origin[ 0 ], current->origin[ 1 ], current->origin[ 2 ] ) );
		gi.cvar_set( "cam_angles_yaw", va( "%.1f", current->angles[ YAW ] ) );
		gi.cvar_set( "cam_angles_pitch", va( "%.1f", current->angles[ PITCH ] ) );
		gi.cvar_set( "cam_angles_roll", va( "%.1f", current->angles[ ROLL ] ) );
		gi.cvar_set( "cam_thread", current->thread.c_str() );
		gi.cvar_set( "cam_target", current->triggertarget.c_str() );
		gi.cvar_set( "cam_watch", current->watchEnt.c_str() );
		gi.cvar_set( "cam_playbacktime", va( "0" ) );
		temp = current->GetFov();
		if ( temp )
		{
			gi.cvar_set( "cam_fov", va( "%.1f", temp ) );
		}
		else
		{
			gi.cvar_set( "cam_fov", "Default" );
		}

		temp = current->GetFadeTime();
		if ( temp != -1 )
		{
			gi.cvar_set( "cam_fadetime", va( "%.2f", temp ) );
		}
		else
		{
			gi.cvar_set( "cam_fadetime", "Default" );
		}

		gi.cvar_set( "cam_speed", va( "%.1f", current->speed ) );
		if ( EventPending( EV_CameraManager_ShowingPath ) )
		{
			gi.cvar_set( "cam_hiddenstate", "visible" );
		}
		else
		{
			gi.cvar_set( "cam_hiddenstate", "hidden" );
		}

		//
		// set node num
		//
		num = 0;
		next = path;
		while ( next && ( next != current ) )
		{
			next = next->GetNext();
			num++;
		}
		gi.cvar_set( "cam_nodenum", va( "%d", num ) );
	}
}


//---------------------------------------------------------------------------
// CameraManager::UpdateEvent
//---------------------------------------------------------------------------
void CameraManager::UpdateEvent( Event* )
{
	Vector tempvec;
	cvar_t * cvar;

	if ( !current )
		return;

	// get origin
	cvar = gi.cvar( "cam_origin", "", 0 );
	sscanf( cvar->string, "%f %f %f", &tempvec[ 0 ], &tempvec[ 1 ], &tempvec[ 2 ] );
	current->setOrigin( tempvec );

	// get angles yaw
	cvar = gi.cvar( "cam_angles_yaw", "", 0 );
	current->angles[ YAW ] = cvar->value;

	// get angles pitch
	cvar = gi.cvar( "cam_angles_pitch", "", 0 );
	current->angles[ PITCH ] = cvar->value;

	// get angles roll
	cvar = gi.cvar( "cam_angles_roll", "", 0 );
	current->angles[ ROLL ] = cvar->value;

	current->setAngles( current->angles );

	// get thread
	cvar = gi.cvar( "cam_thread", "", 0 );
	current->SetThread( cvar->string );

	// get target
	cvar = gi.cvar( "cam_target", "", 0 );
	current->SetTriggerTarget( cvar->string );

	// get watch
	cvar = gi.cvar( "cam_watch", "", 0 );
	current->SetWatch( cvar->string );

	// get fov
	cvar = gi.cvar( "cam_fov", "", 0 );
	current->SetFov( cvar->value );

	// get fadetime
	cvar = gi.cvar( "cam_fadetime", "", 0 );
	current->SetFadeTime( cvar->value );

	// get speed
	cvar = gi.cvar( "cam_speed", "", 0 );
	current->speed = cvar->value;
	speed = current->speed;
}


//---------------------------------------------------------------------------
// CameraManager::SetPathName
//---------------------------------------------------------------------------
void CameraManager::SetPathName( const str& name )
{
	pathName = name;
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::NewPath
//---------------------------------------------------------------------------
void CameraManager::NewPath( Event* )
{
	if ( path )
	{
		cameraPath_dirty = true;
		path = NULL;
		current = NULL;
	}
	SetPathName( "untitled" );
	ShowPath();
}


//---------------------------------------------------------------------------
// CameraManager::RenamePath
//---------------------------------------------------------------------------
void CameraManager::RenamePath( Event* ev )
{
	str name;

	if ( !ev->NumArgs() )
	{
		cvar_t * cvar;

		//
		// get the path name from the cvar
		//
		cvar = gi.cvar( "cam_filename", "", 0 );
		if ( cvar->string[ 0 ] )
		{
			name = cvar->string;
		}
		else
		{
			ev->Error( "Usage: cam renamepath [pathname]" );
			return;
		}
	}
	else
	{
		name = ev->GetString( 1 );
	}

	if ( pathList.ObjectInList( name ) )
	{
		// remove the old name
		pathList.RemoveObject( name );
	}
	SetPathName( name );
	pathList.AddUniqueObject( name );
}


//---------------------------------------------------------------------------
// CameraManager::SetPath
//---------------------------------------------------------------------------
void CameraManager::SetPath( const str& pathName )
{
	Entity * ent;
	SplinePath *node;

	ent = G_FindTarget( NULL, pathName );

	if ( !ent )
	{
		warning( "SetPath", "Could not find path named '%s'.", pathName.c_str() );
		return;
	}

	if ( !ent->isSubclassOf( SplinePath ) )
	{
		warning( "SetPath", "'%s' is not a camera path.", pathName.c_str() );
		return;
	}

	node = ( SplinePath * )ent;

	SetPathName( pathName );
	cameraPath_dirty = true;
	path = node;
	current = node;
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::SetPath
//---------------------------------------------------------------------------
void CameraManager::SetPath( Event* ev )
{
	if ( !ev->NumArgs() )
	{
		ev->Error( "Usage: cam setpath [pathname]" );
		return;
	}

	SetPath( ev->GetString( 1 ) );
}


//---------------------------------------------------------------------------
// CameraManager::SetTargetName
//---------------------------------------------------------------------------
void CameraManager::SetTargetName( Event* ev )
{
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: cam targetname [name]" );
		return;
	}

	if ( !path )
	{
		ev->Error( "Camera path not set." );
		return;
	}

	path->SetTargetName( ev->GetString( 1 ) );
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::SetTarget
//---------------------------------------------------------------------------
void CameraManager::SetTarget( Event* ev )
{
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: cam target [name]" );
		return;
	}

	if ( !current )
	{
		ev->Error( "Camera path not set." );
		return;
	}

	current->SetTriggerTarget( ev->GetString( 1 ) );
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::SetThread
//---------------------------------------------------------------------------
void CameraManager::SetThread( Event* ev )
{
	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: cam thread [name]" );
		return;
	}

	if ( !current )
	{
		ev->Error( "Camera path not set." );
		return;
	}

	current->SetThread( ev->GetString( 1 ) );
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::AddPoint
//---------------------------------------------------------------------------
void CameraManager::AddPoint( Event* )
{
	Player *player;
	SplinePath *prev;
	SplinePath *next;
	Vector ang;
	Vector pos;

	player = CameraManager_GetPlayer();
	if ( player )
	{
		prev = current;
		if ( current )
		{
			next = current->GetNext();
		}
		else
		{
			next = NULL;
		}

		player->GetPlayerView( &pos, &ang );

		current = new SplinePath;
		current->setOrigin( pos );
		current->setAngles( ang );
		current->speed = speed;
		current->SetPrev( prev );
		current->SetNext( next );

		if ( !path )
		{
			path = current;
		}

		ShowPath();
	}
	cameraPath_dirty = true;
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::ReplacePoint
//---------------------------------------------------------------------------
void CameraManager::ReplacePoint( Event* )
{
	Player *player;
	Vector ang;
	Vector pos;

	player = CameraManager_GetPlayer();
	if ( current && player )
	{
		player->GetPlayerView( &pos, &ang );

		current->setOrigin( pos );
		current->setAngles( ang );
		current->speed = speed;
	}
	cameraPath_dirty = true;
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::DeletePoint
//---------------------------------------------------------------------------
void CameraManager::DeletePoint( Event* )
{
	SplinePath *node;

	if ( current )
	{
		node = current->GetNext();
		if ( !node )
		{
			node = current->GetPrev();
		}

		if ( ( SplinePath * )path == ( SplinePath * )current )
		{
			path = current->GetNext();
		}

		delete current;
		current = node;
	}
	cameraPath_dirty = true;
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::MovePlayer
//---------------------------------------------------------------------------
void CameraManager::MovePlayer( Event* )
{
	Player *player;
	Vector pos;

	player = CameraManager_GetPlayer();
	if ( current && player )
	{
		player->GetPlayerView( &pos, NULL );
		player->setOrigin( current->origin - pos + player->origin );
		player->SetViewAngles( current->angles );
		player->SetFov( current->fov );
	}
}


//---------------------------------------------------------------------------
// CameraManager::NextPoint
//---------------------------------------------------------------------------
void CameraManager::NextPoint( Event* )
{
	SplinePath *next;

	if ( current )
	{
		next = current->GetNext();
		if ( next )
		{
			current = next;
		}
	}
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::PreviousPoint
//---------------------------------------------------------------------------
void CameraManager::PreviousPoint( Event* )
{
	SplinePath *prev;

	if ( current )
	{
		prev = current->GetPrev();
		if ( prev )
		{
			current = prev;
		}
	}
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::NextPath
//---------------------------------------------------------------------------
void CameraManager::NextPath( Event* )
{
	int index;

	//
	// find current path in container of paths
	//
	index = pathList.IndexOfObject( pathName );
	if ( index < pathList.NumObjects() )
		index++;

	if ( index > 0 )
	{
		SetPath( pathList.ObjectAt( index ) );
		UpdateUI();
	}
}


//---------------------------------------------------------------------------
// CameraManager::PreviousPath
//---------------------------------------------------------------------------
void CameraManager::PreviousPath( Event* )
{
	int index;

	//
	// find current path in container of paths
	//
	index = pathList.IndexOfObject( pathName );
	if ( index > 1 )
		index--;

	if ( index > 0 )
	{
		SetPath( pathList.ObjectAt( index ) );
		UpdateUI();
	}
}


//---------------------------------------------------------------------------
// CameraManager::ShowingPath
//---------------------------------------------------------------------------
void CameraManager::ShowingPath( Event* )
{
	int        count;
	SplinePath *node;
	SplinePath *prev;
	Vector mins( -8.0f, -8.0f, -8.0f );
	Vector maxs( 8.0f, 8.0f, 8.0f );

	prev = NULL;
	for( node = path; node != NULL; node = node->GetNext() )
	{
		if ( prev )
		{
			G_LineStipple( 4, ( unsigned short )( 0xF0F0F0F0 >> ( 7 - ( level.framenum & 7 ) ) ) );
			G_DebugLine( prev->origin, node->origin, 0.4f, 0.4f, 0.4f, 0.1f );
			G_LineStipple( 1, 0xffff );
		}

		if ( current == node )
		{
			G_DrawDebugNumber( node->origin + Vector( 0.0f, 0.0f, 20.0f ), node->speed, 0.5f, 0.0f, 1.0f, 0.0f, 1 );
			if ( current->GetFov() )
				G_DrawDebugNumber( node->origin + Vector( 0.0f, 0.0f, 30.0f ), node->GetFov(), 0.5f, 0.0f, 0.0f, 1.0f, 0 );

			G_DebugBBox( node->origin, mins, maxs, 1.0f, 1.0f, 0.0f, 1.0f );
		}
		else
		{
			G_DebugBBox( node->origin, mins, maxs, 1.0f, 0.0f, 0.0f, 1.0f );
		}

		//
		// draw watch
		//
		if ( node->doWatch )
		{
			Entity *watchEnt;
			Vector ang;
			Vector delta;
			Vector left;
			Vector up;
			Vector endpoint;

			watchEnt = GetWatchEntity( node->GetWatch() );
			if ( watchEnt )
			{
				delta.x = watchEnt->origin.x;
				delta.y = watchEnt->origin.y;
				delta.z = watchEnt->absmax.z;
				delta -= node->origin;
				delta.normalize();
				ang = delta.toAngles();
				ang.AngleVectors( NULL, &left, &up );

				G_LineWidth( 1.0f );
				endpoint = node->origin + ( delta * 48.0f );
				G_DebugLine( node->origin, endpoint, 0.5, 1, 1, 1 );
				G_DebugLine( endpoint, endpoint + (left * 8) - (delta * 8), 0.5f, 1.0f, 1.0f, 1.0f );
				G_DebugLine( endpoint, endpoint - (left * 8) - (delta * 8), 0.5f, 1.0f, 1.0f, 1.0f );
				G_DebugLine( endpoint, endpoint - (up * 8) - (delta * 8), 0.5f, 1.0f, 1.0f, 1.0f );
				G_DebugLine( endpoint, endpoint + (up * 8) - (delta * 8), 0.5f, 1.0f, 1.0f, 1.0f );
			}
		}

		G_LineWidth( 3.0f );
		G_DebugLine( node->origin, node->origin + ( Vector( node->orientation[ 0 ] ) * 16 ), 1.0f, 0.0f, 0.0f, 1.0f );
		G_DebugLine( node->origin, node->origin + ( Vector( node->orientation[ 1 ] ) * 16 ), 0.0f, 1.0f, 0.0f, 1.0f );
		G_DebugLine( node->origin, node->origin + ( Vector( node->orientation[ 2 ] ) * 16 ), 0.0f, 0.0f, 1.0f, 1.0f );
		G_LineWidth( 1.0f );

		prev = node;
	} // for

	if ( cameraPath_dirty )
	{
		cameraPath_dirty = false;
		cameraPath.Clear();
		cameraPath.SetType( SPLINE_CLAMP );

		node = path;
		while( node != NULL )
		{
			cameraPath.AppendControlPoint( node->origin, node->angles, node->speed );
			node = node->GetNext();

			if ( node == path )
				break;
		}
	}

	// draw the curve itself
	G_Color3f( 1.0f, 1.0f, 0.0f );
	cameraPath.DrawCurve( 10 );

	// draw all the nodes
	for( node = path, count = -1; node != NULL; node = node->GetNext(), count++ )
	{
		Vector dir, angles;

		dir = cameraPath.Eval( ( float )count - 0.9f ) - cameraPath.Eval( count - 1 );
		angles = dir.toAngles();
		if ( node->doWatch || node->GetFov() || ( node->thread != "" ) || ( node->triggertarget != "" ) )
		{
			G_DebugOrientedCircle( cameraPath.Eval( count - 1 ), 5.0f, 0.0f, 1.0f, 1.0f, 1.0f, angles );
		}
		else
		{
			G_DebugOrientedCircle( cameraPath.Eval( count - 1 ), 2.0f, 0.0f, 0.0f, 1.0f, 0.2f, angles );
		}

		// if we are the first node, we need to skip the count so that we properly go to the next node
		if ( count == -1 )
		{
			count = 0;
		}
	}

	// update time console variable
	if( isPreviewPlaybackRunning )
		gi.cvar_set( "cam_playbacktime", va( "%.2f", level.time - playbackStartTime ) );

	PostEvent( EV_CameraManager_ShowingPath, FRAMETIME );
}


//---------------------------------------------------------------------------
// CameraManager::ShowPath
//---------------------------------------------------------------------------
void CameraManager::ShowPath( void )
{
	CancelEventsOfType( EV_CameraManager_ShowingPath );
	PostEvent( EV_CameraManager_ShowingPath, FRAMETIME );
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::ShowPath
//---------------------------------------------------------------------------
void CameraManager::ShowPath( Event* ev )
{
	if ( ev->NumArgs() )
	{
		SetPath( ev->GetString( 1 ) );
	}

	ShowPath();
}


//---------------------------------------------------------------------------
// CameraManager::HidePath
//---------------------------------------------------------------------------
void CameraManager::HidePath( Event* )
{
	CancelEventsOfType( EV_CameraManager_ShowingPath );
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::StopPlayback
//---------------------------------------------------------------------------
void CameraManager::StopPlayback( Event* )
{
	isPreviewPlaybackRunning = false;

	if ( cam )
	{
		cam->Stop();
		SetCamera( NULL, 0.0f );
	}
}


//---------------------------------------------------------------------------
// CameraManager::PlayPath
//---------------------------------------------------------------------------
void CameraManager::PlayPath( Event* ev )
{
	if ( cam )
	{
		SetCamera( NULL, 0.0f );
	}

	if ( ev->NumArgs() )
	{
		SetPath( ev->GetString( 1 ) );
	}

	if ( path )
	{
		if ( !cam )
		{
			cam = new Camera;
			cam->SetTargetName( "_loadedcamera" );
			cam->ProcessPendingEvents();
		}

		isPreviewPlaybackRunning = true;
		playbackStartTime = level.time;

		cam->Reset( path->origin, path->angles );
		cam->FollowPath( path, false, NULL );
		cam->Cut( NULL );
		SetCamera( cam, 0.0f );
	}
}


//---------------------------------------------------------------------------
// CameraManager::PlayKFCPath
//---------------------------------------------------------------------------
void CameraManager::PlayKFCPath( Event* ev )
{
	cam = new Camera;
	cam->SetTargetName( "_loadedcamera" );
	cam->ProcessPendingEvents();

	str kfc_filename = ev->GetString( 1 );
	Event* camEv = new Event( EV_Camera_LoadKFC );
	camEv->AddString( kfc_filename );
	cam->ProcessEvent( camEv );

	/// Check if optional playback offset parameters were included
	if( ev->NumArgs() >= 3 )
	{
		float yawOffsetDegrees = ev->GetFloat( 2 );
		Vector originOffset = ev->GetVector( 3 );
		cam->SetPlaybackOffsets( yawOffsetDegrees, originOffset );
	}

	cam->Cut( NULL );
	SetCamera( cam, 0.0f );

	/// Post a future event to the Camera Manager to destroy this camera
	Event* camKillEv = new Event( EV_CameraManager_DestroyKFCPath );
	camKillEv->AddEntity( (Entity*)cam );
	float timeDelaySeconds = cam->GetPathLengthInSeconds();
	PostEvent( camKillEv, timeDelaySeconds );
}


//---------------------------------------------------------------------------
// CameraManager::DestroyKFCPath
//---------------------------------------------------------------------------
void CameraManager::DestroyKFCPath( Event* ev )
{
	Camera* cam;
	cam = (Camera*) ev->GetEntity( 1 );
	delete cam;
	SetCamera( NULL, 0.0f );
}


//---------------------------------------------------------------------------
// CameraManager::LoopPath
//---------------------------------------------------------------------------
void CameraManager::LoopPath( Event* ev )
{
	if ( cam )
	{
		SetCamera( NULL, 0.0f );
	}

	if ( ev->NumArgs() )
	{
		SetPath( ev->GetString( 1 ) );
	}

	if ( path )
	{
		if ( !cam )
		{
			cam = new Camera;
			cam->SetTargetName( "_loadedcamera" );
			cam->ProcessPendingEvents();
		}

		cam->Reset( path->origin, path->angles );
		cam->FollowPath( path, true, NULL );
		cam->Cut( NULL );
		SetCamera( cam, 0.0f );
	}
}


//---------------------------------------------------------------------------
// CameraManager::Watch
//---------------------------------------------------------------------------
void CameraManager::Watch( Event* ev )
{
	if ( current )
	{
		current->SetWatch( ev->GetString( 1 ) );
	}

	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::NoWatch
//---------------------------------------------------------------------------
void CameraManager::NoWatch( Event* )
{
	if ( current )
	{
		current->NoWatch();
	}

	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::Fov
//---------------------------------------------------------------------------
void CameraManager::Fov( Event* ev )
{
	if ( current )
	{
		current->SetFov( ev->GetFloat( 1 ) );
	}

	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::FadeTime
//---------------------------------------------------------------------------
void CameraManager::FadeTime( Event* ev )
{
	if ( current )
	{
		current->SetFadeTime( ev->GetFloat( 1 ) );
	}

	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::Speed
//---------------------------------------------------------------------------
void CameraManager::Speed( Event* ev )
{
	speed = ev->GetFloat( 1 );
	if ( current )
	{
		current->speed = speed;
	}

	cameraPath_dirty = true;
	UpdateUI();
}


//---------------------------------------------------------------------------
// CameraManager::SavePath
//---------------------------------------------------------------------------
void CameraManager::SavePath( const str& pathName )
{
	SplinePath  *node;
	str         buf;
	str         filename;
	int         num;
	int         index;

	num = 0;
	for( node = path; node != NULL; node = node->GetNext() )
	{
		num++;
	}

	if ( num == 0 )
	{
		warning( "CameraManager::SavePath", "Can't save.  No points in path." );
		return;
	}

	filename = "cams/";
	filename += pathName;
	filename += ".cam";

	path->SetTargetName( pathName );

	gi.Printf( "Saving camera path to '%s'...\n", filename.c_str() );

	buf = "";
	buf += va( "//\n" );
	buf += va( "// Camera Path \"%s\", %d Nodes.\n", pathName.c_str(), num );
	buf += va( "//\n" );

	index = 0;
	for( node = path; node != NULL; node = node->GetNext() )
	{
		//
		// start off the spawn command
		//
		buf += "spawn SplinePath";

		//
		// set the targetname
		//
		if ( !index )
		{
			buf += va( " targetname %s", pathName.c_str() );
		}
		else
		{
			buf += va( " targetname camnode_%s_%d", pathName.c_str(), index );
		}

		//
		// set the target
		//
		if ( index < ( num - 1 ) )
		{
			buf += va( " target camnode_%s_%d", pathName.c_str(), index + 1 );
		}

		//
		// set the trigger target
		//
		if ( node->triggertarget != "" )
		{
			buf += va( " triggertarget %s", node->triggertarget.c_str() );
		}

		//
		// set the thread
		//
		if ( node->thread != "" )
		{
			buf += va( " thread %s", node->thread.c_str() );
		}

		//
		// set the origin
		//
		buf += va( " origin \"%.2f %.2f %.2f\"", node->origin.x, node->origin.y, node->origin.z );

		//
		// set the angles
		//
		buf += va( " angles \"%.1f %.1f %.1f\"", AngleMod( node->angles.x ), AngleMod( node->angles.y ), AngleMod( node->angles.z ) );

		//
		// set the speed
		//
		buf += va( " speed %.1f", node->speed );

		//
		// set the watch
		//
		if ( node->doWatch && ( node->watchEnt != "" ) )
		{
			buf += va( " watch %s", node->watchEnt.c_str() );
		}

		//
		// set the fov
		//
		if ( node->GetFov() )
		{
			buf += va( " fov %.1f", node->GetFov() );
		}

		//
		// set the fadetime
		//
		if ( node->GetFadeTime() )
		{
			buf += va( " fadetime %.1f", node->GetFadeTime() );
		}

		buf += "\n";
		index++;
	}
	buf += "end\n";

	gi.FS_WriteFile( filename.c_str(), buf.c_str(), buf.length() + 1 );
	gi.Printf( "done.\n" );
}


//---------------------------------------------------------------------------
// CameraManager::Save
//---------------------------------------------------------------------------
void CameraManager::Save( Event* ev )
{
	str filename;
	str name;

	if ( ev->NumArgs() != 1 )
	{
		cvar_t * cvar;

		//
		// get the path name from the cvar
		//
		cvar = gi.cvar( "cam_filename", "", 0 );
		if ( cvar->string[ 0 ] )
		{
			name = cvar->string;
		}
		else
		{
			ev->Error( "Usage: cam save [filename]" );
			return;
		}
	}
	else
	{
		name = ev->GetString( 1 );
	}
	SavePath( name );
	pathList.AddUniqueObject( name );
}


//---------------------------------------------------------------------------
// CameraManager::Load
//---------------------------------------------------------------------------
void CameraManager::Load( Event* ev )
{
	qboolean show;
	str		filename;
	str      name;

	if ( ev->NumArgs() != 1 )
	{
		cvar_t * cvar;

		//
		// get the path name from the cvar
		//
		cvar = gi.cvar( "cam_filename", "", 0 );
		if ( cvar->string[ 0 ] )
		{
			show = true;
			name = cvar->string;
		}
		else
		{
			ev->Error( "Usage: cam load [filename]" );
			return;
		}
	}
	else
	{
		show = false;
		name = ev->GetString( 1 );
	}

	if ( pathList.ObjectInList( name ) && show )
	{
		gi.Printf( "Camera path '%s' already loaded...\n", name.c_str() );
		return;
	}

	filename = "cams/";
	filename += name;
	filename += ".dfscript";

	gi.Printf( "Loading camera path from '%s'...\n", filename.c_str() );

	level.consoleThread->Parse( filename.c_str() );

	pathList.AddUniqueObject( name );
	if ( show )
	{
		Event * ev;

		ev = new Event( EV_CameraManager_SetPath );
		ev->AddString( name );
		PostEvent( ev, 0.0f );
		ShowPath();
	}
}


//---------------------------------------------------------------------------
// CameraManager::SaveMap
//---------------------------------------------------------------------------
void CameraManager::SaveMap( Event* ev )
{
	SplinePath  *node;
	str         buf;
	str         filename;
	int         num;
	int         index;

	if ( ev->NumArgs() != 1 )
	{
		ev->Error( "Usage: cam savemap [filename]" );
		return;
	}

	num = 0;
	for( node = path; node != NULL; node = node->GetNext() )
	{
		num++;
	}

	if ( num == 0 )
	{
		ev->Error( "Can't save.  No points in path." );
		return;
	}

	filename = "cams/";
	filename += ev->GetString( 1 );
	filename += ".map";

	if ( !path->targetname.length() )
	{
		path->SetTargetName( ev->GetString( 1 ) );
		gi.Printf( "Targetname set to '%s'\n", path->targetname.c_str() );
	}

	gi.Printf( "Saving camera path to map '%s'...\n", filename.c_str() );

	buf = "";
	index = 0;
	for( node = path; node != NULL; node = node->GetNext() )
	{
		buf += va( "// pathnode %d\n", index );
		buf += "{\n";
		buf += va( "\"classname\" \"info_splinepath\"\n" );
		if ( index < ( num - 1 ) )
		{
			buf += va( "\"target\" \"camnode_%s_%d\"\n", ev->GetString( 1 ), index + 1 );
		}

		if ( !index )
		{
			buf += va( "\"targetname\" \"%s\"\n", ev->GetString( 1 ) );
		}
		else
		{
			buf += va( "\"targetname\" \"camnode_%s_%d\"\n", ev->GetString( 1 ), index );
		}

		if ( node->triggertarget != "" )
		{
			buf += va( "\"triggertarget\" \"%s\"\n", node->triggertarget.c_str() );
		}

		if ( node->thread != "" )
		{
			buf += va( "\"thread\" \"%s\"\n", node->thread.c_str() );
		}

		buf += va( "\"origin\" \"%d %d %d\"\n", ( int )node->origin.x, ( int )node->origin.y, ( int )node->origin.z );
		buf += va( "\"angles\" \"%d %d %d\"\n", ( int )AngleMod( node->angles.x ), ( int )AngleMod( node->angles.y ), ( int )AngleMod( node->angles.z ) );
		buf += va( "\"speed\" \"%.3f\"\n", node->speed );
		buf += "}\n";
		index++;
	}

	gi.FS_WriteFile( filename.c_str(), buf.c_str(), buf.length() + 1 );
	gi.Printf( "done.\n" );
}

