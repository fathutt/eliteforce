// GAME-11: Decomposed from CinematicArmature.cpp
#include "_pch_cpp.h"
#include "CinematicArmature.h"

Event EV_Cinematic_Begin
(
	"beginCinematic",
	EV_DEFAULT,
	"SB",
	"originName callStartThreadFlag",
	"Begins the cinematic at the specified named origin. If the"
	"origin name isn't specified, begins at 0,0,0 with 0 degrees of yaw rotation."
);

Event EV_Cinematic_BeginAt
(
	"beginCinematicAt",
	EV_DEFAULT,
	"VFB",
	"originVector yawRotation callStartThreadFlag",
	"Begins the cinematic at the specified origin with the specified rotation."
	"If they are not specified, begins at 0,0,0 with 0 degrees of yaw rotation."
);

Event EV_Cinematic_End
( 
	"endCinematic",
	EV_DEFAULT | EV_CONSOLE,
	"B",
	"callEndThreadFlag",
	"Stop the cinematic."
);

Event EV_Cinematic_SetBeginThread
(
	"setbeginthread",
	EV_DEFAULT,
	"s",
	"threadName",
	"Sets the thread to call when the cinematic begins."
);

Event EV_Cinematic_SetEndThread
(
	"setendthread",
	EV_DEFAULT,
	"s",
	"threadName",
	"Sets the thread to call when the cinematic ends."
);


CLASS_DECLARATION( Entity, Cinematic, "cinematic" )
{
	{ &EV_Cinematic_Begin,			&Cinematic::handleBeginEvent },
	{ &EV_Cinematic_BeginAt,		&Cinematic::handleBeginAtEvent },
	{ &EV_Cinematic_End,			&Cinematic::handleEndEvent },
	{ &EV_Cinematic_SetBeginThread,	&Cinematic::handleSetBeginThreadEvent },
	{ &EV_Cinematic_SetEndThread,	&Cinematic::handleSetEndThreadEvent },

	{ NULL,							NULL }
};


//===============================================================
// Name:		Cinematic
// Class:		Cinematic
//
// Description: Constructor
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
Cinematic::Cinematic( )
{
	init();
}


//===============================================================
// Name:		Cinematic
// Class:		Cinematic
//
// Description: Constructor.
// 
// Parameters:	const str& -- filename of cinematic file.
//
// Returns:		None
// 
//===============================================================
Cinematic::Cinematic( const str &filename ) :
	_filename( filename),
	_looping( false ),
	_playing( false ),
	_callStartThreadFlag( true ),
	_resetCamera( true ),
	_stage( CINEMATIC_STAGE_UNLOADED )
{
	init();
}

//===============================================================
// Name:		~Cinematic
// Class:		Cinematic
//
// Description: Destructor
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
Cinematic::~Cinematic( void )
{
	_actorList.FreeObjectList();
	_cameraList.FreeObjectList();
	_cutList.FreeObjectList();
	_originList.FreeObjectList();
}


//===============================================================
// Name:		init
// Class:		Cinematic
//
// Description: Initializes a newly constructed cinematic.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Cinematic::init()
{
	turnThinkOn();

	_stage = CINEMATIC_STAGE_UNLOADED ;

	setSolidType( SOLID_NOT );
	setMoveType( MOVETYPE_NONE );

	if ( sv_showcameras->integer )
	{
		setModel( "cinematic.tik" );
		showModel();
	}
	else
	{
		hideModel();
	}
}

//===============================================================
// Name:		reset
// Class:		Cinematic
//
// Description: Resets the internal state of the cinematic to
//				its state before the cinematic begins.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Cinematic::reset( void )
{
	int numCinematicActors = _actorList.NumObjects();
	for ( int cinematicActorIdx = 1; cinematicActorIdx <= numCinematicActors; ++cinematicActorIdx )
	{
		CinematicActor *cinematicActor = _actorList.ObjectAt( cinematicActorIdx );
		cinematicActor->reset();
	}

	int numCinematicCameras = _cameraList.NumObjects();
	for ( int cinematicCameraIdx = 1; cinematicCameraIdx <= numCinematicCameras; ++cinematicCameraIdx )
	{
		CinematicCamera *cinematicCamera = _cameraList.ObjectAt( cinematicCameraIdx );
		cinematicCamera->reset();
	}

	_stage		= CINEMATIC_STAGE_READY ;
	_playing	= false ;
}



//===============================================================
// Name:		Think
// Class:		Cinematic
//
// Description: Think routine for a cinematic
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Cinematic::Think()
{
	switch ( _stage )
	{
	case CINEMATIC_STAGE_WAITING_FOR_ACTORS:
		if ( areActorsAtTheirPlaces() ) 
			start() ;
		break ;
	case CINEMATIC_STAGE_ANIMATING:
		if ( checkForCompletion() ) 
			stop() ;
		break ;
	default: 
		break ;
	}

	if ( CinematicArmature::isInDebugMode() )
	{
		debug();
	}
}


//===============================================================
// Name:		getCinematicActorByName
// Class:		Cinematic
//
// Description: Retrieve an actor by its name.  Returns 0 (NULL)
//				if the actor isn't found.
//
//				This retrieves the first actor with the name.
// 
// Parameters:	const str& -- name of the actor to retrieve.
//
// Returns:		CinematicCamera* -- pointer to the actor with the
//									specified name.  0 (NULL) if
//									not found.
// 
//===============================================================
CinematicActor* Cinematic::getCinematicActorByName( const str &actorName )
{
	int numActors = _actorList.NumObjects();
	for ( int actorIdx = 1; actorIdx <= numActors; ++actorIdx )
	{
		CinematicActor *cinematicActor = _actorList.ObjectAt( actorIdx );
		if ( cinematicActor->getName() == actorName )
		{
			return cinematicActor ;
		}
	}

	return 0 ; // NULL 
}


//===============================================================
// Name:		getCinematicCameraByName
// Class:		Cinematic
//
// Description: Retrieve a camera from its name.  Returns 0 (NULL)
//				if the camera isn't found.  This is used by the
//				cinematic to attach cameras to camera cuts.
//
//				This retrieves the first camera with the name.
// 
// Parameters:	const str& -- name of the camera to retrieve.
//
// Returns:		CinematicCamera* -- pointer to the camera with the
//									specified name.  0 (NULL) if
//									not found.
// 
//===============================================================
CinematicCamera* Cinematic::getCinematicCameraByName( const str &cameraName )
{
	int numCameras = _cameraList.NumObjects();
	for ( int cameraIdx = 1; cameraIdx <= numCameras; ++cameraIdx )
	{
		CinematicCamera *cinematicCamera = _cameraList.ObjectAt( cameraIdx );
		if ( cinematicCamera->getName() == cameraName )
		{
			return cinematicCamera ;
		}
	}

	return 0 ; // NULL 
}

//===============================================================
// Name:		getCinematicOriginByName
// Class:		Cinematic
//
// Description: Retrieve an origin by its name.  Returns 0 (NULL)
//				if the origin isn't found.  This is used by the
//				cinematic to support the playback of a cinematic
//				at multiple origins in the world.
//
//				This retrieves the first origin with the name.
// 
// Parameters:	const str& -- name of the origin to retrieve.
//
// Returns:		CinematicOrigin* -- pointer to the origin with the
//									specified name.  0 (NULL) if
//									not found.
// 
//===============================================================
CinematicOrigin* Cinematic::getCinematicOriginByName( const str &originName )
{
	int numOrigins = _originList.NumObjects();
	for ( int originIdx = 1; originIdx <= numOrigins; ++originIdx )
	{
		CinematicOrigin *cinematicOrigin = _originList.ObjectAt( originIdx );
		if ( str::icmp( cinematicOrigin->getName().c_str(), originName.c_str() )==0 )
		{
			return cinematicOrigin ;
		}
	}

	return 0 ; // NULL 
}



//===============================================================
// Name:		_startAnimation
// Class:		Cinematic
//
// Description: Begins a cinematic actually playing.  At the point
//				this is called, all actors are in their places.
//				All cameras are loaded.  Now we tell all the actors
//				to begin their animations, and the cameras to 
//				begin their playing.
//
//				We set our state variable accordingly.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Cinematic::_startAnimation( void )
{
	int numCinematicActors = _actorList.NumObjects();
	for (int cinematicActorIdx = 1; cinematicActorIdx <= numCinematicActors; ++cinematicActorIdx )
	{
		CinematicActor *cinematicActor = _actorList.ObjectAt( cinematicActorIdx );
		cinematicActor->playAnimation();
	}

	int numCameras = _cameraList.NumObjects();
	for ( int cameraIdx = 1; cameraIdx <= numCameras; ++cameraIdx )
	{
		CinematicCamera *cinematicCamera = _cameraList.ObjectAt( cameraIdx );
		cinematicCamera->start();
	}

	int numCuts = _cutList.NumObjects();
	for ( int cutIdx = 1; cutIdx <= numCuts; ++cutIdx )
	{
		CinematicCut *cinematicCut = _cutList.ObjectAt( cutIdx );
		cinematicCut->postEvents();
	}
}

//===============================================================
// Name:		_endAnimation
// Class:		Cinematic
//
// Description: Ends the currently playing cinematic
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Cinematic::_endAnimation( void )
{
	int numCinematicActors = _actorList.NumObjects();
	for (int cinematicActorIdx = 1; cinematicActorIdx <= numCinematicActors; ++cinematicActorIdx )
	{
		CinematicActor *cinematicActor = _actorList.ObjectAt( cinematicActorIdx );
		cinematicActor->releaseControlOfActor();
	}

	// Tell CinematicCameras to delete their cameras here
	int numCinematicCameras = _cameraList.NumObjects();
	for ( int cinematicCameraIdx = 1; cinematicCameraIdx <= numCinematicCameras; ++cinematicCameraIdx )
	{
		CinematicCamera *cinematicCamera = _cameraList.ObjectAt( cinematicCameraIdx );
		cinematicCamera->releaseControlOfCamera();
	}

	int numCinematicCuts = _cutList.NumObjects();
	for ( int cinematicCutIdx = 1; cinematicCutIdx <= numCinematicCuts; ++cinematicCutIdx )
	{
		CinematicCut *cinematicCut = _cutList.ObjectAt( cinematicCutIdx );
		cinematicCut->stop();
	}
	
	// Restore the player's camera immediately if we've taken it
	if ( doesResetCamera() && numCinematicCuts )
	{
		SetCamera( NULL, 0.0f );
	}
}


//===============================================================
// Name:		isCompletion
// Class:		Cinematic
//
// Description: Checks to see if a cinematic is completed, done,
//				finished, over, kaput, no more, el tora mea braca.
// 
// Parameters:	None
//
// Returns:		bool -- true if completed.
// 
//===============================================================
bool Cinematic::checkForCompletion( void )
{
	int numCinematicActors = _actorList.NumObjects();
	for (int cinematicActorIdx = 1; cinematicActorIdx <= numCinematicActors; ++cinematicActorIdx )
	{
		CinematicActor *cinematicActor = _actorList.ObjectAt( cinematicActorIdx );
		if ( !cinematicActor->isAnimDone() ) return false ;
	}

	int numCinematicCameras = _cameraList.NumObjects();
	for ( int cinematicCameraIdx = 1; cinematicCameraIdx <= numCinematicCameras; ++cinematicCameraIdx )
	{
		CinematicCamera *cinematicCamera = _cameraList.ObjectAt( cinematicCameraIdx );
		if ( !cinematicCamera->isAnimDone() ) return false ;
	}

	return true ;
}



//===============================================================
// Name:		areActorsAtTheirPlaces
// Class:		Cinematic
//
// Description: Checks to see if all the actors are at their
//				places.
// 
// Parameters:	None
//
// Returns:		bool -- true
// 
//===============================================================
bool Cinematic::areActorsAtTheirPlaces( void )
{
	int numActors = _actorList.NumObjects();
	for (int actorIdx = 1; actorIdx <= numActors; actorIdx++)
	{
		CinematicActor *actor = _actorList.ObjectAt( actorIdx );
		if ( !actor->isAtSpot() ) return false ;
	}

	return true ;
}


//===============================================================
// Name:		startAtNamedOrigin
// Class:		Cinematic
//
// Description: Starts the cinematic at the origin specified by
//				name.  If the name isn't specified (or found) 
//				the cinematic's origin is the world origin.
// 
//				Cinematics can have origins named in their cinematic
//				file.  This enables an artist to determine the best
//				spots for the cinematic to play, and to alias them
//				to a name the game scripter can use to play them
//				back.
//
// Parameters:	const str& -- the name of the origin to use.
//
// Returns:		None
// 
//===============================================================
void Cinematic::startAtNamedOrigin( const str &originName, bool callStartThread )
{
	CinematicOrigin *cinematicOrigin = getCinematicOriginByName( originName );
	Vector			 origin( 0.0f, 0.0f, 0.0f );
	float			 yaw			 = 0.0f ;

	if ( cinematicOrigin )
	{
		origin	= cinematicOrigin->getOrigin();
		yaw		= cinematicOrigin->getYaw();
	}

	startAtOrigin( origin, yaw, callStartThread );
}



//===============================================================
// Name:		prepareToStart
// Class:		Cinematic
//
// Description: This begins by 
//				finding the actors involved in the scene.  Actors
//				that are not available are spawned at their 
//				designated spot. 
//
//				Actors are then told to run to their spots (marks
//				in stage terminology).  Once all actors are at
//				their marks, the actual animation begins.
// 
// Parameters:	None
//
// Returns:		float -- the level time the cinematic was begun.
// 
//===============================================================
void Cinematic::startAtOrigin( const Vector &origin, float yaw, bool callStartThread )
{
	reset();

	int numActors = _actorList.NumObjects();
	for ( int actorIdx = 1; actorIdx <= numActors; ++actorIdx )
	{
		CinematicActor *cinematicActor = _actorList.ObjectAt( actorIdx );
		cinematicActor->takeControlOfActor( origin, yaw );
		cinematicActor->getToPosition();
	}

	int numCameras = _cameraList.NumObjects();
	for ( int cameraIdx = 1; cameraIdx <= numCameras; ++cameraIdx )
	{
		CinematicCamera *cinematicCamera = _cameraList.ObjectAt( cameraIdx );
		cinematicCamera->takeControlOfCamera( origin, yaw );
	}

	int numCuts = _cutList.NumObjects();
	for ( int cutIdx = 1; cutIdx <= numCuts; ++cutIdx )
	{
		CinematicCut	*cut		= _cutList.ObjectAt( cutIdx );
		CinematicCamera *camera		= getCinematicCameraByName( cut->getCameraName() );

		cut->setCinematicCamera( camera );
	}

	_stage					= CINEMATIC_STAGE_WAITING_FOR_ACTORS ;
	_playing				= true ;
	_callStartThreadFlag	= callStartThread ;
}


//===============================================================
// Name:		start
// Class:		Cinematic
//
// Description: Starts the cinematic animation.  Calls the
//				start thread if a start thread has been specified
//				and start thread call flag is set (passed in).
//
//				When this function is called, the real cinematic
//				can begin because all of the actors are found and
//				at their places.
// 
// Parameters:	bool -- call the start thread if specified (defaults
//						to true).
//
// Returns:		None
// 
//===============================================================
void Cinematic::start( bool callStartThread )
{
	if ( _startThread.length() && callStartThread )
	{
		ExecuteThread( _startThread );
	}

	_stage = CINEMATIC_STAGE_ANIMATING ;

	_startAnimation();
}



//===============================================================
// Name:		stop
// Class:		Cinematic
//
// Description: Stops the playing of the current cinematic.  All
//				actors are switched back to AI mode.  Remaining
//				events are removed from the queue.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Cinematic::stop( bool callEndThread )
{
	// Make sure we don't stop this cinematic more than once

	if ( !_playing )
		return;

	_playing = false;

	_endAnimation();

	if ( _stopThread.length() && callEndThread )
	{
		ExecuteThread( _stopThread );
	}

	_stage = CINEMATIC_STAGE_FINISHED ;
}


//===============================================================
// Name:		handleBeginEvent
// Class:		Cinematic
//
// Description: Starts the playback of this cinematic.
// 
// Parameters:	Event* -- this event.  No arguments.
//
// Returns:		None
// 
//===============================================================
void Cinematic::handleBeginEvent( Event *ev )
{
	bool	callStartThread = true ;
	str		originName ;

	if ( ev->NumArgs() == 1 )
	{
		originName = ev->GetString( 1 );
	}
	if ( ev->NumArgs() == 2 )
	{
		callStartThread = ev->GetBoolean( 2 );
	}

	startAtNamedOrigin( originName, callStartThread );
}

//===============================================================
// Name:		handleBeginAtEvent
// Class:		Cinematic
//
// Description: Begins the playback of this cinematic at the
//				optionally specified origin and yaw rotation.
// 
// Parameters:	Event* -- EV_Cinematic_BeginAt event.
//							- Arg 1 Optional vector origin (default 0,0,0)
//							- Arg 2 Optional float yaw rotation (default 0 degrees)
//
// Returns:		None
// 
//===============================================================
void Cinematic::handleBeginAtEvent( Event *ev )
{
	Vector	origin( 0.0f, 0.0f, 0.0f );
	float	yawRotation		= 0.0f ;
	bool	callStartThread	= true ;

	if ( ev->NumArgs() >= 1 )
	{
		origin = ev->GetVector( 1 );
	}
	if ( ev->NumArgs() == 2 )
	{
		yawRotation = ev->GetFloat( 2 );
	}
	if ( ev->NumArgs() == 3 )
	{
		callStartThread = ev->GetBoolean( 3 );
	}

	startAtOrigin( origin, yawRotation, callStartThread );
}



//===============================================================
// Name:		handleEndEvent
// Class:		Cinematic
//
// Description: Ends the playback of this cinematic.
// 
// Parameters:	Event* -- EV_Cinematic_End
//
// Returns:		None
// 
//===============================================================
void Cinematic::handleEndEvent( Event *ev )
{
	bool callEndThread = true ;
	
	if ( ev->NumArgs() == 1 )	
	{
		callEndThread = ev->GetBoolean( 1 );
	}
	
	stop( callEndThread );
}


//===============================================================
// Name:		handleSetBeginThreadEvent
// Class:		Cinematic
//
// Description: Sets the name of the thread for this cinematic.
//				This thread will get called at the beginning of the
//				cinematic (after the actors reach their places).
// 
// Parameters:	Event* -- the event that triggered this call.  The
//						  first argument must be a string, naming
//						  the play thread.
//
// Returns:		None
// 
//===============================================================
void Cinematic::handleSetBeginThreadEvent( Event *ev )
{
	assert( ev );

	if (ev->NumArgs() != 1)
	{
		ev->Error( "Usage: setStartThread <threadname>");
		return ;
	}

	setStartThread( ev->GetString( 1 ) );
}


//===============================================================
// Name:		handleSetEndThreadEvent
// Class:		Cinematic
//
// Description: Sets the name of the stop thread for this cinematic.
//				This thread will get called when the cinematic
//				stops.
// 
// Parameters:	Event* -- the event that triggered this call.  The 
//						  first argument must be a string, naming 
//						  the stop thread.
//
// Returns:		None
// 
//===============================================================
void Cinematic::handleSetEndThreadEvent( Event *ev )
{
	assert( ev );

	if (ev->NumArgs() != 1)
	{
		ev->Error( "Usage: setStopThread <threadname>");
		return ;
	}

	setStopThread( ev->GetString( 1 ) );
}


//===============================================================
// Name:		debug
// Class:		Cinematic
//
// Description: Calls debug on all actors, cameras, and cuts.
//				Opportunity for them to output debug information
//				such as drawing lines on the screen.
// 
// Parameters:	None
//
// Returns:		None
// 
//===============================================================
void Cinematic::debug( void )
{
	int numActors = _actorList.NumObjects();
	for ( int actorIdx = 1; actorIdx <= numActors; ++actorIdx )
	{
		CinematicActor *cinematicActor = _actorList.ObjectAt( actorIdx );
		cinematicActor->debug();
	}

	int numCameras = _cameraList.NumObjects();
	for ( int cameraIdx = 1; cameraIdx <= numCameras; ++numCameras )
	{
		CinematicCamera *cinematicCamera = _cameraList.ObjectAt( cameraIdx );
		cinematicCamera->debug();
	}

	int numCuts = _cutList.NumObjects();
	for ( int cutIdx = 1; cutIdx <= numCuts; ++numCuts )
	{
		CinematicCut *cinematicCut = _cutList.ObjectAt( cutIdx );
		cinematicCut->debug();
	}

	int numOrigins = _originList.NumObjects();
	for ( int originIdx = 1; originIdx <= numOrigins; ++numOrigins )
	{
		CinematicOrigin *cinematicOrigin = _originList.ObjectAt( originIdx );
		cinematicOrigin->debug();
	}
}


//===============================================================
// Name:		load
// Class:		Cinematic
//
// Description: Loads the specified cinematic from file.
// 
// Parameters:	None
//
// Returns:		bool -- true if successfully loaded.  False otherwise.
// 
//===============================================================
bool Cinematic::load( void )
{
	Script		 cinematicFile ;
	const char	*token ;	

	if ( !gi.FS_Exists( _filename.c_str() ) )
	{
		gi.Printf( "File %s not found.\n", _filename.c_str() );
		return false ;
	}

	cinematicFile.LoadFile( _filename.c_str());
	while ( cinematicFile.TokenAvailable( true ) )
	{
		token = cinematicFile.GetToken( true );
		if (stricmp( token, "Actors")==0)
		{
			if ( !parseActors( cinematicFile ) ) return false ;
		}
		else if (stricmp( token, "Cameras")==0)
		{
			if ( !parseCameras( cinematicFile ) ) return false ;
		}
		else if (stricmp( token, "Objects")==0)
		{
			if ( !parseObjects( cinematicFile ) ) return false ;
		}
		else if (stricmp( token, "Origins")==0)
		{
			if ( !parseOrigins( cinematicFile ) ) return false ;
		}
		else 
		{
			gi.Printf("Unexpected token %s in cinematic file %s.\n", token, _filename.c_str());
			return false ;
		}
	}

	_stage = CINEMATIC_STAGE_READY ;
	return true ;
}


//===============================================================
// Name:		parseActors
// Class:		Cinematic
//
// Description: Parse the Actors block from a cinematic file.
// 
// Parameters:	Script&	-- the cinematic file being parsed.
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseActors( Script &cinematicFile )
{
	if (!parseOpenBlock(cinematicFile, "Actors")) return false ;
	const char *token = cinematicFile.GetToken( true );
	while ( token )
	{
		if ( stricmp( token, "}" ) == 0 )		break ;
		if ( stricmp( token, "Actor" ) == 0)
		{
			if (!parseActor( cinematicFile )) 
				return false ;
		}

		token = cinematicFile.GetToken( true );
	}

	return true ;
}


//===============================================================
// Name:		parseActor
// Class:		Cinematic
//
// Description: Parse an actor block from a cinematic file.
// 
// Parameters:	Script&	-- the cinematic file being parsed.
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseActor( Script &cinematicFile )
{
	if (!parseOpenBlock( cinematicFile, "Actor" ) ) return false ;

	CinematicActor *actor = new CinematicActor ;
	if (!actor->parse( cinematicFile ))	return false ; 

	_actorList.AddObject( actor );
	return true ;
}


//===============================================================
// Name:		parseCameras
// Class:		Cinematic
//
// Description: Parses the cameras block from a cinematic file.
// 
// Parameters:	Script& -- the cinematic file being parsed
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseCameras( Script &cinematicFile )
{
	if (!parseOpenBlock(cinematicFile, "Cameras")) return false ;
	const char *token = cinematicFile.GetToken( true );
	while ( token )
	{
		if ( strcmp( token, "}" ) == 0 ) break ;

		if ( stricmp( token, "Camera" ) == 0)	
		{
			if ( !parseCamera( cinematicFile )) return false ;
		}
		else if ( stricmp( token, "Cut" ) == 0 )
		{
			if ( !parseCut( cinematicFile ) )return false ;
		}
		else if ( stricmp( token, "ResetCamera" ) == 0 )
		{
			setResetCameraFlag( cinematicFile.GetBoolean( false ) ? true : false );
		}

		token = cinematicFile.GetToken( true );
	}

	return true ;
}


//===============================================================
// Name:		parseCamera
// Class:		Cinematic
//
// Description: Parses a camera block.
// 
// Parameters:	Script& -- the cinematic file being parsed.
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseCamera( Script &cinematicFile )
{
	if ( !parseOpenBlock( cinematicFile, "Camera" ) ) return false ;

	CinematicCamera *cinematicCamera = new CinematicCamera();
	if (!cinematicCamera->parse( cinematicFile ))	return false ; 

	_cameraList.AddObject( cinematicCamera ); 
	return true ;	
}

//===============================================================
// Name:		parseCut
// Class:		Cinematic
//
// Description: Parses a cut block.
// 
// Parameters:	Script& -- the cinematic file being parsed.
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseCut( Script &cinematicFile )
{
	if ( !parseOpenBlock( cinematicFile, "Cut" ) ) return false ;

	CinematicCut *cinematicCut = new CinematicCut();
	if (!cinematicCut->parse( cinematicFile ))	return false ; 

	_cutList.AddObject( cinematicCut ); 
	return true ;	
}


//===============================================================
// Name:		parseObjects
// Class:		Cinematic
//
// Description: Parse the objects block from a cinematic file.
// 
// Parameters:	Script& -- the cinematic file being parsed
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseObjects( Script &cinematicFile )
{
	if (!parseOpenBlock(cinematicFile, "Objects")) return false ;
	const char *token = cinematicFile.GetToken( true );
	while ( token )
	{
		if (strcmp( token, "}") == 0)			break ;
		if (stricmp( token, "Object" ) == 0)	
		{
			if (!parseObject( cinematicFile ))
				return false ;
		}

		token = cinematicFile.GetToken( true );
	}

	return true ;
}


//===============================================================
// Name:		parseObject
// Class:		Cinematic
//
// Description: Parses an object block.
// 
// Parameters:	Script& -- the cinematic file being parsed.
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseObject( Script &cinematicFile )
{
	if (!parseOpenBlock( cinematicFile, "Object" ) ) return false ;
	// 
	return true ;	
}

//===============================================================
// Name:		parseOrigins
// Class:		Cinematic
//
// Description: Parse the Origins block from a cinematic file.
// 
// Parameters:	Script&	-- the cinematic file being parsed.
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseOrigins( Script &cinematicFile )
{
	if (!parseOpenBlock(cinematicFile, "Origins")) return false ;
	const char *token = cinematicFile.GetToken( true );
	while ( token )
	{
		if ( stricmp( token, "}" ) == 0 )		break ;
		if ( stricmp( token, "Origin" ) == 0)
		{
			if ( !parseOrigin( cinematicFile )) 
				return false ;
		}

		token = cinematicFile.GetToken( true );
	}

	return true ;
}


//===============================================================
// Name:		parseOrigin
// Class:		Cinematic
//
// Description: Parse an origin block from a cinematic file.
// 
// Parameters:	Script&	-- the cinematic file being parsed.
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseOrigin( Script &cinematicFile )
{
	if ( !parseOpenBlock( cinematicFile, "Origin" ) ) return false ;

	CinematicOrigin *cinematicOrigin = new CinematicOrigin();
	if ( !cinematicOrigin->parse( cinematicFile ))	return false ; 

	_originList.AddObject( cinematicOrigin );
	return true ;
}


//===============================================================
// Name:		parseOpenBlock
// Class:		Cinematic
//
// Description: Parses the next token and determines if it is the
//				expected open block token (default is "{").  Returns
//				true on success, false otherwise.
// 
// Parameters:	Script&		-- the script to pull tokens from
//				const str&	-- the name of the block we're opening
//				const str&	-- the expected open token (default "{")
//
// Returns:		bool -- true upon success.
// 
//===============================================================
bool Cinematic::parseOpenBlock( Script &cinematicFile, const str &blockName, const str &openToken )
{
	const char *token = cinematicFile.GetToken( true );

	if (strcmp( token, openToken.c_str()) != 0)
	{
		gi.Error(ERR_DROP, "Expected %s to open %s block, found %s.  Aborting parsing.", openToken.c_str(), blockName.c_str(), token);
		return false ;
	}

	return true ;
}


//===============================================================
// Name:		parseCloseBlock
// Class:		Cinematic
//
// Description: Parses the next token and determines if it is the
//				expected close block token (default is "}").  Returns
//				true on success, false otherwise.
// 
// Parameters:	Script&		-- the script to pull tokens from
//				const str&	-- the name of the block we're closing
//				const str&	-- the expected open token (default "}")
//
// Returns:		bool -- true upon success
// 
//===============================================================
bool Cinematic::parseCloseBlock( Script &cinematicFile, const str &blockName, const str &closeToken )
{
	const char *token = cinematicFile.GetToken( true );

	if (strcmp( token, closeToken.c_str()) != 0)
	{
		gi.Error(ERR_DROP, "Expected %s to close %s block, found %s.  Aborting parsing.", closeToken.c_str(), blockName.c_str(), token);
		return false ;
	}

	return false ;
}

