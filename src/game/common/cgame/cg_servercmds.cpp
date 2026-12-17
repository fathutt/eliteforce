/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// cg_servercmds.c -- text commands sent by the server

// ARC-03. One copy for both games; the includes name their directory so either
// game's build answers them from its own include root (CI-27, CI-33).
#include "cgame/common_headers.h"
#include "cgame/cg_media.h"
#include "cgame/FxScheduler.h"


/*
================
CG_ParseServerinfo

This is called explicitly when the gamestate is first received,
and whenever the server updates any serverinfo flagged cvars
================
*/
void CG_ParseServerinfo( void ) {
	const char	*info;
	const char	*mapname;

	info = CG_LevelState( df3StateSlot::ServerInfo );
	mapname = Info_ValueForKey( info, "mapname" );
	Com_sprintf( cgs.mapname, sizeof( cgs.mapname ), "maps/%s.bsp", mapname );
	const char *p = strrchr(mapname,'/');
	Q_strncpyz( cgs.stripLevelName[0], p?p+1:mapname, sizeof(cgs.stripLevelName[0]) );
	Q_strupr( cgs.stripLevelName[0] );
	for (int i=1; i<STRIPED_LEVELNAME_VARIATIONS; i++)	// clear retry-array
	{
		cgs.stripLevelName[i][0]='\0';
	}
	// be careful with the []-numbers here. Currently I use 0,1,2 for replacements or substitution, and [3] for "INGAME"
	//	I know, if I'd known there was going to be this much messing about I'd have subroutinised it all and done it
	//	neater, but it kinda evolved...   Feel free to bug me if you want to add to it... ?  -Ste.
	//
	// THE MECHANISM IS SHARED, THE LISTS ARE NOT. Both games do the same two
	// things - register another level's text when this level's own file is
	// missing, and register a second file for levels that show another level's
	// text - and they do them for different levels. The lists are DF3_STRIP_
	// FALLBACKS and DF3_STRIP_EXTRAS in each game's cg_media.h; see the note
	// there. The owner chose Outcast's mechanism on 15 September, which is the
	// only one of the two that registers anything at all.
	if ( !cgi_SP_Register( cgs.stripLevelName[0], qfalse ) )
	{
		// failed to load the SP file - maybe it is one of the ones they renamed
		for ( const stripFallback_t *f = DF3_STRIP_FALLBACKS; f->level; f++ )
		{
			if ( !Q_stricmp( cgs.stripLevelName[0], f->level ) )
			{
				Q_strncpyz( cgs.stripLevelName[0], f->use, sizeof(cgs.stripLevelName[0]) );
				// if this fails too, give up for now - the level simply has no
				// text, which is what the old code did without saying so
				cgi_SP_Register( cgs.stripLevelName[0], qfalse );
				break;
			}
		}
	}
	else
	{
		// additional SP files needed for some levels. NOT stopped at the first
		// hit: NS_STARPAD wants two of them, in two slots.
		for ( const stripExtra_t *e = DF3_STRIP_EXTRAS; e->level; e++ )
		{
			if ( Q_stricmp( cgs.stripLevelName[0], e->level ) )
			{
				continue;
			}

			if ( e->slot < 1 || e->slot >= STRIPED_LEVELNAME_VARIATIONS )
			{	// a table entry that cannot be stored is a table entry that is
				// wrong, and silence here would be a level with missing text
				// CG_Error is NORETURN in both games, so there is nothing after it
				CG_Error( "DF3_STRIP_EXTRAS: slot %d for %s is outside 1..%d",
							e->slot, e->level, STRIPED_LEVELNAME_VARIATIONS - 1 );
			}

			Q_strncpyz( cgs.stripLevelName[e->slot], e->extra, sizeof(cgs.stripLevelName[e->slot]) );
			cgi_SP_Register( cgs.stripLevelName[e->slot], qfalse );
		}
	}
}


/*
================
CG_ConfigStringModified

================
*/
void CG_RegisterClientModels (int entityNum);
extern void	cgi_R_WorldEffectCommand( const char *command );
static void CG_LevelStateModified( void ) {
	const int rawSlot = atoi( CG_Argv( 1 ) );
	const int index = atoi( CG_Argv( 2 ) );
	if ( !DF3_IsValidStateSlot( rawSlot ) ) {
		return;
	}
	const df3StateSlot slot = static_cast<df3StateSlot>( rawSlot );
	const char *str = CG_LevelState( slot, index );

	switch ( slot ) {
	case df3StateSlot::Items:
		for ( int i = 1 ; i < bg_numItems ; i++ ) {
			if ( str[ i ] == '1' ) {
				if ( bg_itemlist[i].classname ) {
					CG_RegisterItemSounds( i );
					CG_RegisterItemVisuals( i );
				}
			}
		}
		break;
	case df3StateSlot::Music:
		CG_StartMusic( qtrue );
		break;
	case df3StateSlot::ServerInfo:
		CG_ParseServerinfo();
		break;
	case df3StateSlot::Models:
		cgs.model_draw[ index ] = cgi_R_RegisterModel( str );
		break;
	case df3StateSlot::CharSkins:
		cgs.skins[ index ] = cgi_R_RegisterSkin( str );
		break;
	case df3StateSlot::Sounds:
		if ( str[0] != '*' ) {
			cgs.sound_precache[ index ] = cgi_S_RegisterSound( str );
		}
		break;
	case df3StateSlot::Effects:
		theFxScheduler.RegisterEffect( str );
		break;
	case df3StateSlot::Players:
		CG_NewClientinfo( index );
		CG_RegisterClientModels( index );
		break;
	case df3StateSlot::LightStyles:
		CG_SetLightstyle( index );
		break;
	case df3StateSlot::WorldFx:
		cgi_R_WorldEffectCommand( str );
		break;
	default:
		break;
	}
}

static void CG_CenterPrint_f( void ) {
	CG_CenterPrint( CG_Argv( 1 ), SCREEN_HEIGHT * 0.25 );
}

static void CG_Print_f( void ) {
	CG_Printf( "%s", CG_Argv( 1 ) );
}

static void CG_CaptionText_f( void ) {
	sfxHandle_t sound = (sfxHandle_t)atoi( CG_Argv( 2 ) );

	CG_CaptionText( CG_Argv( 1 ), sound >= 0 && sound < MAX_SOUNDS ? cgs.sound_precache[sound] : NULL_SOUND );
}

static void CG_ScrollText_f( void ) {
	CG_ScrollText( CG_Argv( 1 ), SCREEN_WIDTH - 16 );
}

static void CG_LCARSText_f( void ) {
	CG_Printf( "CG_LCARSText() being called. Tell Ste\n" "String: \"%s\"\n", CG_Argv( 1 ) );
}

static void CG_ClientLevelShot_f( void ) {
	// clientLevelShot is sent before taking a special screenshot for
	// the menu system during development
	cg.levelShot = qtrue;
}

typedef struct serverCommand_s {
	const char	*cmd;
	void( *func )(void);
} serverCommand_t;

static int svcmdcmp( const void *a, const void *b ) {
	return Q_stricmp( (const char *)a, ((serverCommand_t*)b)->cmd );
}

/* This array MUST be sorted correctly by alphabetical name field */
static serverCommand_t	commands[] = {
	{ "chat",				CG_Print_f },
	{ "clientLevelShot",	CG_ClientLevelShot_f },
	{ "cp",					CG_CenterPrint_f },
	{ "ct",					CG_CaptionText_f },
	{ "cts",				CG_CaptionTextStop },
	{ "ls",					CG_LevelStateModified },
	{ "lt",					CG_LCARSText_f },
	{ "print",				CG_Print_f },
	{ "st",					CG_ScrollText_f },
};

static const size_t numCommands = ARRAY_LEN( commands );

/*
=================
CG_ServerCommand

The string has been tokenized and can be retrieved with
Cmd_Argc() / Cmd_Argv()
=================
*/
static void CG_ServerCommand( void ) {
	const char		*cmd = CG_Argv( 0 );
	serverCommand_t	*command = nullptr;

	if ( !cmd[0] ) {
		// server claimed the command
		return;
	}

	command = (serverCommand_t *)Q_LinearSearch( cmd, commands, numCommands, sizeof( commands[0] ), svcmdcmp );

	if ( command ) {
		command->func();
		return;
	}

	CG_Printf( "Unknown client game command: %s\n", cmd );
}


/*
====================
CG_ExecuteNewServerCommands

Execute all of the server commands that were received along
with this this snapshot.
====================
*/
void CG_ExecuteNewServerCommands( int latestSequence ) {
	while ( cgs.serverCommandSequence < latestSequence ) {
		if ( cgi_GetServerCommand( ++cgs.serverCommandSequence ) ) {
			CG_ServerCommand();
		}
	}
}
