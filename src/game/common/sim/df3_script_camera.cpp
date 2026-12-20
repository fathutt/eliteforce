/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

This file is part of the OpenJK / DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AI-05: DF3 script camera and cinematic skip interface.

#include "sim/df3_script_internal.h"
#include "cgame/cg_camera.h"
#include "sim/g_roff.h"

char cinematicSkipScript[1024];

void DF3_SetCinematicSkipScript( const char *scriptname )
{

	if(Q_stricmp("none", scriptname) == 0 || Q_stricmp("NULL", scriptname) == 0)
	{
		cinematicSkipScript[0] = 0;
	}
	else
	{
		Q_strncpyz(cinematicSkipScript,scriptname,sizeof(cinematicSkipScript));
	}

}

void DF3_CameraGroup( int entID, char *camG)
{
	gentity_t	*ent  = &g_entities[entID];

	if ( !ent )
	{
		Df3Game()->DebugPrint( IGameInterface::WL_WARNING, "DF3_CameraGroup: invalid entID %d\n", entID);
		return;
	}

	ent->cameraGroup = G_NewString(camG);
}

void DF3_CameraGroupZOfs( float camGZOfs )
{
	client_camera.cameraGroupZOfs = camGZOfs;
}

//Camera functions
void	CDf3GameInterface::CameraPan( vec3_t angles, vec3_t dir, float duration )
{
	CGCam_Pan( angles, dir, DF3_MsFToUs( duration ) );
}

void	CDf3GameInterface::CameraMove( vec3_t origin, float duration )
{
	CGCam_Move( origin, DF3_MsFToUs( duration ) );
}

void	CDf3GameInterface::CameraZoom( float fov, float duration )
{
	CGCam_Zoom( fov, DF3_MsFToUs( duration ) );
}

void	CDf3GameInterface::CameraDof( float focusDist, float focusRange, float aperture, float maxBlur, float duration )
{
	if ( maxBlur <= 0.0f )
	{
		CGCam_ClearDoF();
	}
	else
	{
		CGCam_SetDoF( focusDist, focusRange, aperture, maxBlur, DF3_MsFToUs( duration ) );
	}
}

void	CDf3GameInterface::CameraFocusEnt( const char *targetName, const char *boneName,
										   float focusRange, float aperture, float maxBlur, float lerpMs )
{
	if ( !targetName || !targetName[0] ||
		 !Q_stricmp( targetName, "off" ) || !Q_stricmp( targetName, "none" ) ||
		 maxBlur <= 0.0f )
	{
		CGCam_ClearFocusDoF();
	}
	else
	{
		CGCam_FocusDoF( targetName, boneName, focusRange, aperture, maxBlur, lerpMs );
	}
}

void	CDf3GameInterface::DevScreenshot( const char *name )
{
	if ( !name || !name[0] )
	{
		return;
	}
	if ( gi.Cvar_VariableIntegerValue( "devMode" ) == 0 ||
	     gi.Cvar_VariableIntegerValue( "dev_capture" ) == 0 )
	{
		return;
	}

	char safeName[MAX_QPATH];
	if ( DF3_SanitizeScreenshotName( name, safeName, sizeof( safeName ) ) == 0 )
	{
		return;
	}
	gi.SendConsoleCommand( va( "screenshot_png %s\n", safeName ) );
}

void	CDf3GameInterface::CameraRoll( float angle, float duration )
{
	CGCam_Roll( angle, DF3_MsFToUs( duration ) );
}

void	CDf3GameInterface::CameraFollow( const char *name, float speed, float initLerp )
{
	CGCam_Follow( name, speed, initLerp );
}

void	CDf3GameInterface::CameraTrack( const char *name, float speed, float initLerp )
{
	CGCam_Track( name, speed, initLerp );
}

void	CDf3GameInterface::CameraDistance( float dist, float initLerp )
{
	CGCam_Distance( dist, initLerp );
}

void	CDf3GameInterface::CameraFade( float sr, float sg, float sb, float sa, float dr, float dg, float db, float da, float duration )
{
	vec4_t	src, dst;

	src[0] = sr;
	src[1] = sg;
	src[2] = sb;
	src[3] = sa;

	dst[0] = dr;
	dst[1] = dg;
	dst[2] = db;
	dst[3] = da;

	CGCam_Fade( src, dst, DF3_MsFToUs( duration ) );
}

void	CDf3GameInterface::CameraPath( const char *name )
{
	CGCam_StartRoff( G_NewString( name ) );
}

void	CDf3GameInterface::CameraEnable( void )
{
	CGCam_Enable();
}

void	CDf3GameInterface::CameraDisable( void )
{
	CGCam_Disable();
}

void	CDf3GameInterface::CameraShake( float intensity, int duration )
{
	CGCam_Shake( intensity, DF3_MsToUs( duration ) );
}

