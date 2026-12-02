/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Jedi Outcast per-game client commands (ARC-03b).

#include "game/g_local.h"

extern gentity_t *G_GetSelfForPlayerCmd( void );
extern void G_Taunt( gentity_t *ent );
extern void G_Victory( gentity_t *ent );

qboolean G_ClientCommandGame( gentity_t *ent, const char *cmd )
{
	if ( Q_stricmp( cmd, "taunt" ) == 0 )
	{
		ent = G_GetSelfForPlayerCmd();
		G_Taunt( ent );
		return qtrue;
	}
	if ( Q_stricmp( cmd, "victory" ) == 0 )
	{
		G_Victory( ent );
		return qtrue;
	}
	return qfalse;
}
