/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 contributors

This file is part of the OpenJK / DF3 source code (GPLv2-only).

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.
===========================================================================
*/

// Jedi Academy ICARUS runtime methods of CDf3GameInterface.
// Separated from src/game/common/game/Q3_Interface.cpp (ARC-03e) until ICA-08
// unifies the JO and JA ICARUS runtimes.

#include "game/g_local.h"
#include "game/Q3_Interface.h"
#include "game/g_roff.h"
#include "icarus/sequencer.h"	// CSequencer::SEQ_OK, for the test in RunScript
#include "core/saved_game_helper.h"

extern cvar_t *com_buildScript;
extern qboolean player_locked;
extern stringID_table_t BSTable[];
extern stringID_table_t WPTable[];
extern stringID_table_t setTable[];

//---------------------------------------------------------------------------
// Variable registers (JA member maps)
//---------------------------------------------------------------------------

int CDf3GameInterface::VariableDeclared( const char *name )
{
	//Check the strings
	varString_m::iterator	vsi = m_varStrings.find( name );

	if ( vsi != m_varStrings.end() )
		return VTYPE_STRING;

	//Check the floats
	varFloat_m::iterator	vfi = m_varFloats.find( name );

	if ( vfi != m_varFloats.end() )
		return VTYPE_FLOAT;

	//Check the vectors
	varString_m::iterator	vvi = m_varVectors.find( name );

	if ( vvi != m_varVectors.end() )
		return VTYPE_VECTOR;

	return VTYPE_NONE;
}

int CDf3GameInterface::GetFloatVariable( const char *name, float *value )
{
	//Check the floats
	varFloat_m::iterator	vfi = m_varFloats.find( name );

	if ( vfi != m_varFloats.end() )
	{
		*value = (*vfi).second;
		return true;
	}

	return false;
}

int CDf3GameInterface::GetStringVariable( const char *name, const char **value )
{
	//Check the strings
	varString_m::iterator	vsi = m_varStrings.find( name );

	if ( vsi != m_varStrings.end() )
	{
		*value = (const char *) ((*vsi).second).c_str();
		return true;
	}

	return false;
}

int CDf3GameInterface::GetVectorVariable( const char *name, vec3_t value )
{
	//Check the strings
	varString_m::iterator	vvi = m_varVectors.find( name );

	if ( vvi != m_varVectors.end() )
	{
		const char *str = ((*vvi).second).c_str();

		sscanf( str, "%f %f %f", &value[0], &value[1], &value[2] );
		return true;
	}

	return false;
}

void CDf3GameInterface::InitVariables( void )
{
	m_varStrings.clear();
	m_varFloats.clear();
	m_varVectors.clear();

	if ( m_numVariables > 0 )
		DebugPrint( WL_WARNING, "%d residual variables found!\n", m_numVariables );

	m_numVariables = 0;
}

int CDf3GameInterface::SetFloatVariable( const char *name, float value )
{
	//Check the floats
	varFloat_m::iterator	vfi = m_varFloats.find( name );

	if ( vfi == m_varFloats.end() )
		return VTYPE_FLOAT;

	(*vfi).second = value;

	return true;
}

int CDf3GameInterface::SetStringVariable( const char *name, const char *value )
{
	//Check the strings
	varString_m::iterator	vsi = m_varStrings.find( name );

	if ( vsi == m_varStrings.end() )
		return false;

	(*vsi).second = value;

	return true;
}

int CDf3GameInterface::SetVectorVariable( const char *name, const char *value )
{
	//Check the strings
	varString_m::iterator	vvi = m_varVectors.find( name );

	if ( vvi == m_varVectors.end() )
		return false;

	(*vvi).second = value;

	return true;
}

void CDf3GameInterface::VariableSaveFloats( varFloat_m &fmap )
{
	int numFloats = fmap.size();

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.write_chunk<int32_t>(
		INT_ID('F', 'V', 'A', 'R'),
		numFloats);

	varFloat_m::iterator	vfi;
	STL_ITERATE( vfi, fmap )
	{
		//Save out the map id
		int	idSize = strlen( ((*vfi).first).c_str() );

		//Save out the real data
		saved_game.write_chunk<int32_t>(
			INT_ID('F', 'I', 'D', 'L'),
			idSize);

		saved_game.write_chunk(
			INT_ID('F', 'I', 'D', 'S'),
			((*vfi).first).c_str(),
			idSize);

		//Save out the float value
		saved_game.write_chunk<float>(
			INT_ID('F', 'V', 'A', 'L'),
			(*vfi).second);
	}
}

void CDf3GameInterface::VariableSaveStrings( varString_m &smap )
{
	int numStrings = smap.size();

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.write_chunk<int32_t>(
		INT_ID('S', 'V', 'A', 'R'),
		numStrings);

	varString_m::iterator	vsi;
	STL_ITERATE( vsi, smap )
	{
		//Save out the map id
		int	idSize = strlen( ((*vsi).first).c_str() );

		//Save out the real data
		saved_game.write_chunk<int32_t>(
			INT_ID('S', 'I', 'D', 'L'),
			idSize);

		saved_game.write_chunk(
			INT_ID('S', 'I', 'D', 'S'),
			((*vsi).first).c_str(),
			idSize);

		//Save out the string value
		idSize = strlen( ((*vsi).second).c_str() );

		saved_game.write_chunk<int32_t>(
			INT_ID('S', 'V', 'S', 'Z'),
			idSize);

		saved_game.write_chunk(
			INT_ID('S', 'V', 'A', 'L'),
			((*vsi).second).c_str(),
			idSize);
	}
}

int CDf3GameInterface::VariableSave( void )
{
	VariableSaveFloats( m_varFloats );
	VariableSaveStrings( m_varStrings );
	VariableSaveStrings( m_varVectors);

	return qtrue;
}

void CDf3GameInterface::VariableLoadFloats( varFloat_m &fmap )
{
	(void)fmap;
	int		numFloats = 0;
	char	tempBuffer[1024];

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.read_chunk<int32_t>(
		INT_ID('F', 'V', 'A', 'R'),
		numFloats);

	for ( int i = 0; i < numFloats; i++ )
	{
		int idSize = 0;

		saved_game.read_chunk<int32_t>(
			INT_ID('F', 'I', 'D', 'L'),
			idSize);

		if (idSize < 0 || static_cast<size_t>(idSize) >= sizeof(tempBuffer))
		{
			::G_Error("invalid length for FIDS string in save game: %d bytes\n", idSize);
		}

		saved_game.read_chunk(
			INT_ID('F', 'I', 'D', 'S'),
			tempBuffer,
			idSize);

		tempBuffer[ idSize ] = 0;

		float	val = 0.0F;

		saved_game.read_chunk<float>(
			INT_ID('F', 'V', 'A', 'L'),
			val);

		DeclareVariable( TK_FLOAT, (const char *) &tempBuffer );
		SetFloatVariable( (const char *) &tempBuffer, val );
	}
}

void CDf3GameInterface::VariableLoadStrings( int type, varString_m &fmap )
{
	(void)fmap;
	int		numFloats = 0;
	char	tempBuffer[1024];
	char	tempBuffer2[1024];

	df3::SavedGameHelper saved_game(
		::gi.saved_game);

	saved_game.read_chunk<int32_t>(
		INT_ID('S', 'V', 'A', 'R'),
		numFloats);

	for ( int i = 0; i < numFloats; i++ )
	{
		int idSize = 0;

		saved_game.read_chunk<int32_t>(
			INT_ID('S', 'I', 'D', 'L'),
			idSize);

		if (idSize < 0 || static_cast<size_t>(idSize) >= sizeof(tempBuffer))
		{
			::G_Error("invalid length for SIDS string in save game: %d bytes\n", idSize);
		}

		saved_game.read_chunk(
			INT_ID('S', 'I', 'D', 'S'),
			tempBuffer,
			idSize);

		tempBuffer[ idSize ] = 0;

		saved_game.read_chunk<int32_t>(
			INT_ID('S', 'V', 'S', 'Z'),
			idSize);

		if (idSize < 0 || static_cast<size_t>(idSize) >= sizeof(tempBuffer2))
		{
			::G_Error("invalid length for SVAL string in save game: %d bytes\n", idSize);
		}

		saved_game.read_chunk(
			INT_ID('S', 'V', 'A', 'L'),
			tempBuffer2,
			idSize);

		tempBuffer2[ idSize ] = 0;

		switch ( type )
		{
		case TK_STRING:
			DeclareVariable( TK_STRING, (const char *) &tempBuffer );
			SetStringVariable( (const char *) &tempBuffer, (const char *) &tempBuffer2 );
			break;

		case TK_VECTOR:
			DeclareVariable( TK_VECTOR, (const char *) &tempBuffer );
			SetVectorVariable( (const char *) &tempBuffer, (const char *) &tempBuffer2 );
			break;
		}
	}
}

int CDf3GameInterface::VariableLoad( void )
{
	InitVariables();

	VariableLoadFloats( m_varFloats );

	VariableLoadStrings( TK_STRING, m_varStrings );

	VariableLoadStrings( TK_VECTOR, m_varVectors);

	return qfalse;
}

void CDf3GameInterface::DeclareVariable( int type, const char *name )
{
	//Cannot declare the same variable twice
	if ( VariableDeclared( name ) != VTYPE_NONE )
		return;

	if ( m_numVariables > MAX_VARIABLES )
	{
		DebugPrint( WL_ERROR, "too many variables already declared, maximum is %d\n", MAX_VARIABLES );
		return;
	}

	switch( type )
	{
	case TK_FLOAT:
		m_varFloats[ name ] = 0.0f;
		break;

	case TK_STRING:
		m_varStrings[ name ] = "NULL";
		break;

	case TK_VECTOR:
		m_varVectors[ name ] = "0.0 0.0 0.0";
		break;

	default:
		DebugPrint( WL_ERROR, "unknown INT_ID('t','y','p','e') for declare() function!\n" );
		return;
	}

	m_numVariables++;
}

void CDf3GameInterface::FreeVariable( const char *name )
{
	//Check the strings
	varString_m::iterator	vsi = m_varStrings.find( name );

	if ( vsi != m_varStrings.end() )
	{
		m_varStrings.erase( vsi );
		m_numVariables--;
		return;
	}

	//Check the floats
	varFloat_m::iterator	vfi = m_varFloats.find( name );

	if ( vfi != m_varFloats.end() )
	{
		m_varFloats.erase( vfi );
		m_numVariables--;
		return;
	}

	//Check the vectors
	varString_m::iterator	vvi = m_varVectors.find( name );

	if ( vvi != m_varVectors.end() )
	{
		m_varVectors.erase( vvi );
		m_numVariables--;
		return;
	}
}

//---------------------------------------------------------------------------
// Lifecycle, entity/script registries, and precaching
//---------------------------------------------------------------------------

CDf3GameInterface::CDf3GameInterface() : IGameInterface()
{
	m_ScriptList.clear();
	m_EntityList.clear();
	m_cvars.clear();

	m_numVariables = 0;

	m_entFilter = -1;

	player_locked = qfalse;

	if ( level.clients )
	{
		gclient_t* client = &level.clients[0];
		memset(&client->sess, 0, sizeof(client->sess));
	}
}

CDf3GameInterface::~CDf3GameInterface()
{
	scriptlist_t::iterator	iterScript;
	gentity_t				*ent = &g_entities[0];

	// Release all entities Icarus resources.
	for ( int i = 0; i < globals.num_entities; i++, ent++ )
	{
		if ( !ent->inuse )
			continue;

		FreeEntity( ent );
	}

	// Clear out all precached script's.
	for ( iterScript = m_ScriptList.begin(); iterScript != m_ScriptList.end(); ++iterScript )
	{
		Free( (*iterScript).second->buffer );
		delete (*iterScript).second;
	}

	m_ScriptList.clear();
	m_EntityList.clear();
	m_cvars.clear();
}

int CDf3GameInterface::GetEntFilter( void ) const
{
	return m_entFilter;
}

char *CDf3GameInterface::CopyCvarValue( const char *cvar_name )
{
	// by allocating and then re-using the same sufficiently large buffer,
	// we ensure that pointers to it never become invalid,
	// so we can support expressions using the same cvar twice,
	// e.g. if(get(cvar_x) == get(cvar_x))
	std::array<char, MAX_STRING_CHARS>& buf = m_cvars[cvar_name];
	gi.Cvar_VariableStringBuffer( cvar_name, buf.data(), buf.size() );
	return buf.data();
}

void CDf3GameInterface::ClearEntityList( void )
{
	m_EntityList.clear();
}

bool CDf3GameInterface::InitEntity( gentity_t *pEntity )
{
	//Make sure this is a fresh entity.
	assert( pEntity->m_iIcarusID == IIcarusInterface::ICARUS_INVALID );

	if ( pEntity->m_iIcarusID != IIcarusInterface::ICARUS_INVALID )
		return false;

	// Get an Icarus ID.
	pEntity->m_iIcarusID = IIcarusInterface::GetIcarus()->GetIcarusID( pEntity->s.number );

	// Initialize all taskIDs to -1
	memset( &pEntity->taskID, -1, sizeof( pEntity->taskID ) );

	// Add this entity to a map of valid associated entity's for quick retrieval later.
	AssociateEntity( pEntity );

	//Precache all the entity's scripts.
	PrecacheEntity( pEntity );

	return false;
}

void CDf3GameInterface::FreeEntity( gentity_t *pEntity )
{
	//Make sure the entity is valid
	if ( pEntity->m_iIcarusID == IIcarusInterface::ICARUS_INVALID )
		return;

	// Remove the Entity from the Entity map so that when their g_entity index is reused,
	// ICARUS doesn't try to affect the new (incorrect) pEntity.
	if VALIDSTRING( pEntity->script_targetname )
	{
		char	temp[1024];

		Q_strncpyz( temp, pEntity->script_targetname, sizeof(temp) );

		entitylist_t::iterator it = m_EntityList.find( Q_strupr(temp) );

		if (it != m_EntityList.end())
		{
			m_EntityList.erase(it);
		}
	}

	// Delete the Icarus ID, but lets not construct icarus to do it
	if (IIcarusInterface::GetIcarus(0,false))
	{
		IIcarusInterface::GetIcarus()->DeleteIcarusID( pEntity->m_iIcarusID );
	}
}

void CDf3GameInterface::AssociateEntity( gentity_t *pEntity )
{
	char	temp[1024];

	if ( VALIDSTRING( pEntity->script_targetname ) == false )
		return;

	Q_strncpyz( temp, pEntity->script_targetname, sizeof(temp) );

	m_EntityList[ Q_strupr( (char *) temp ) ] = pEntity->s.number;
}

int CDf3GameInterface::MakeValidScriptName( char **strScriptName )
{
	if ( !Q_stricmp( *strScriptName, "NULL" ) || !Q_stricmp( *strScriptName, "default" ) )
		return 0;

	char sFilename[MAX_FILENAME_LENGTH];

	if ( !Q_stricmpn( *strScriptName, Q3_SCRIPT_DIR, strlen( Q3_SCRIPT_DIR ) ) )
	{
		Q_strncpyz( sFilename, *strScriptName, sizeof( sFilename ) );
	}
	else
	{
		Q_strncpyz( sFilename, va( "%s/%s", Q3_SCRIPT_DIR, *strScriptName ), sizeof( sFilename ) );
	}

	return 1;
}

int CDf3GameInterface::RegisterScript( const char *strFileName, void **ppBuf, int &iLength )
{
	// If the file name is invalid, leave.
	if ( !strFileName || strFileName[0] == '\0' || !Q_stricmp( strFileName, "NULL" ) || !Q_stricmp( strFileName, "default" ) )
		return SCRIPT_COULDNOTREGISTER;

	char sFilename[MAX_FILENAME_LENGTH];

	if ( !Q_stricmpn( strFileName, Q3_SCRIPT_DIR, strlen( Q3_SCRIPT_DIR ) ) )
	{
		Q_strncpyz( sFilename, strFileName, sizeof( sFilename ) );
	}
	else
	{
		Q_strncpyz( sFilename, va( "%s/%s", Q3_SCRIPT_DIR, strFileName ), sizeof( sFilename ) );
	}

	scriptlist_t::iterator	ei;
	pscript_t	*pscript;

	// Make sure this isn't already cached
	ei = m_ScriptList.find( strFileName );

	// If we found the script (didn't get to the end of the list), return true.
	if ( ei != m_ScriptList.end() )
	{
		// Send back the script buffer info.
		(*ppBuf)	= (*ei).second->buffer;
		iLength		= (*ei).second->length;

		return SCRIPT_ALREADYREGISTERED;
	}

	// Prepare the name with the extension.
	char		newname[MAX_FILENAME_LENGTH];
	Com_sprintf( newname, "%s%s", sFilename, IBI_EXT );

	qboolean qbIgnoreFileRead = qfalse;

	// Read the Script File into the Buffer.
	char *pBuf = NULL;
	iLength = qbIgnoreFileRead ? -1 : gi.FS_ReadFile( newname, (void **) &pBuf );

	if ( iLength <= 0 )
	{
		return SCRIPT_COULDNOTREGISTER;
	}

	// Allocate a new pscript (Script Buffer).
	pscript = new pscript_t;

	// Allocate a buffer of the size we need then mem copy over the buffer.
	pscript->buffer = (char *)Malloc( iLength );
	memcpy( pscript->buffer, pBuf, iLength );
	pscript->length = iLength;

	// We (mem)copied the data over so release the original buffer.
	gi.FS_FreeFile( pBuf );

	// Keep track of the buffer still.
	(*ppBuf) =  pscript->buffer;

	// Add the Script Buffer to the STL map.
	m_ScriptList[strFileName] = pscript;

	return SCRIPT_REGISTERED;
}

int CDf3GameInterface::PrecacheEntity( gentity_t *pEntity )
{
	int		i;

	for ( i = 0; i < NUM_BSETS; i++ )
	{
		if ( pEntity->behaviorSet[i] == NULL )
			continue;

		if ( GetIDForString( BSTable, pEntity->behaviorSet[i] ) == -1 )
		{//not a behavior set
			char *pBuf = NULL;
			int iLength = 0;

			// Try to register this script.
			if ( RegisterScript( pEntity->behaviorSet[i], (void **) &pBuf, iLength ) != SCRIPT_COULDNOTREGISTER )
			{
				assert( pBuf );
				assert( iLength );

				if ( pBuf != NULL && iLength > 0 )
					// Tell Icarus to precache the script data.
					IIcarusInterface::GetIcarus()->Precache( pBuf, iLength );
			}
			else
				// otherwise try the next guy, maybe It will work.
				continue;
		}
	}

	return 0;
}

void CDf3GameInterface::RunScript( const gentity_t *pEntity, const char *strScriptName )
{
	char *pBuf = NULL;
	int iLength = 0;

	switch( RegisterScript( strScriptName, (void **) &pBuf, iLength ) )
	{
		// If could not be loaded, leave!
		case SCRIPT_COULDNOTREGISTER:
			DebugPrint( WL_ERROR, "RunScript: Script was not found and could not be loaded!!! %s\n", strScriptName);
			return;

		// We loaded the script and registered it, so run it!
		case SCRIPT_REGISTERED:
		case SCRIPT_ALREADYREGISTERED:
			assert( pBuf );
			assert( iLength );
			if ( IIcarusInterface::GetIcarus()->Run( pEntity->m_iIcarusID, pBuf, iLength ) == CSequencer::SEQ_OK )
				DebugPrint( WL_VERBOSE, "%d Script %s executed by %s %s\n", level.time, (char *) strScriptName, pEntity->classname, pEntity->targetname );
			return;
	}
}

void CDf3GameInterface::Svcmd( void )
{
	char	*cmd = gi.argv( 1 );

	if ( Q_stricmp( cmd, "log" ) == 0 )
	{
		g_ICARUSDebug->integer = WL_DEBUG;
		if ( VALIDSTRING( gi.argv( 2 ) ) )
		{
			gentity_t	*ent = G_Find( NULL, FOFS( script_targetname ), gi.argv(2) );

			if ( ent == NULL )
			{
				Com_Printf( "Entity \"%s\" not found!\n", gi.argv(2) );
				return;
			}

			//Start logging
			Com_Printf("Logging ICARUS info for entity %s\n", gi.argv(2) );

			m_entFilter		= ( ent->s.number == m_entFilter ) ? -1 : ent->s.number;
		}

		Com_Printf("Logging ICARUS info for all entities\n");
	}
}

int CDf3GameInterface::LoadFile( const char *name, void **buf )
{
	int iLength = 0;

	// Register the Script (or retrieve it).
	RegisterScript( name, buf, iLength );

	return iLength;
}

int CDf3GameInterface::LinkGame( int entID, int icarusID )
{
	gentity_t	*pEntity = &g_entities[entID];

	if ( pEntity == NULL )
		return false;

	// Set the icarus ID.
	pEntity->m_iIcarusID = icarusID;

	// Associate this Entity with the entity list.
	AssociateEntity( pEntity );

	return true;
}

int CDf3GameInterface::CreateIcarus( int entID )
{
	gentity_t	*pEntity = &g_entities[entID];

	// If the entity doesn't have an Icarus ID, obtain and assign a new one.
	if ( pEntity->m_iIcarusID == IIcarusInterface::ICARUS_INVALID )
		pEntity->m_iIcarusID = IIcarusInterface::GetIcarus()->GetIcarusID( entID );

	return pEntity->m_iIcarusID;
}

int CDf3GameInterface::GetByName( const char *name )
{
	gentity_t				*ent;
	entitylist_t::iterator		ei;
	char					temp[1024];

	if ( name == NULL || name[0] == '\0' )
		return -1;

	Q_strncpyz( temp, name, sizeof(temp) );

	ei = m_EntityList.find( Q_strupr( (char *) temp ) );

	if ( ei == m_EntityList.end() )
		return -1;

	ent = &g_entities[(*ei).second];

	return ent->s.number;
}

float CDf3GameInterface::MaxFloat( void )
{
	// CHANGE!
	return 34000000;
}

void CDf3GameInterface::PrecacheRoff( const char *name )
{
	G_LoadRoff( name );
}

void CDf3GameInterface::PrecacheScript( const char *name )
{
	char	newname[1024];
	// Strip the extension since we want the real name of the script.
	COM_StripExtension( name, (char *) newname, sizeof(newname) );

	char *pBuf = NULL;
	int iLength = 0;

	// Try to Register the Script.
	switch( RegisterScript( newname, (void **) &pBuf, iLength ) )
	{
		// If the script has already been registered (or could not be loaded), leave!
		case SCRIPT_COULDNOTREGISTER:
			if ( !Q_stricmp( newname, "NULL" ) || !Q_stricmp( newname, "default" ) )
			{//these are not real errors, suppress warning
				return;
			}
			Df3Game()->DebugPrint( IGameInterface::WL_ERROR, "PrecacheScript: Failed to load %s!\n", newname );
			return;
		case SCRIPT_ALREADYREGISTERED:
			return;

		// We loaded the script and registered it, so precache it through Icarus now.
		case SCRIPT_REGISTERED:
			IIcarusInterface::GetIcarus()->Precache( pBuf, iLength );
			return;
	}
}

void CDf3GameInterface::PrecacheSound( const char *name )
{
	char finalName[MAX_QPATH];

	Q_strncpyz( finalName, name, MAX_QPATH );
	Q_strlwr(finalName);
	if (com_buildScript->integer)
	{	//get the male sound first
		G_SoundIndex( finalName );
	}
	G_AddSexToPlayerString( finalName, qtrue );	//now get female

	G_SoundIndex( finalName );
}

void CDf3GameInterface::PrecacheFromSet( const char *setname, const char *filename )
{
	// Get the id for this set identifier then check against valid types.
	switch ( GetIDForString( setTable, setname ) )
	{
		case SET_SPAWNSCRIPT:
		case SET_USESCRIPT:
		case SET_AWAKESCRIPT:
		case SET_ANGERSCRIPT:
		case SET_ATTACKSCRIPT:
		case SET_VICTORYSCRIPT:
		case SET_LOSTENEMYSCRIPT:
		case SET_PAINSCRIPT:
		case SET_FLEESCRIPT:
		case SET_DEATHSCRIPT:
		case SET_DELAYEDSCRIPT:
		case SET_BLOCKEDSCRIPT:
		case SET_FFIRESCRIPT:
		case SET_FFDEATHSCRIPT:
		case SET_MINDTRICKSCRIPT:
		case SET_CINEMATIC_SKIPSCRIPT:
			PrecacheScript(filename);
			break;

		case SET_LOOPSOUND:		//like ID_SOUND, but set's looping
			G_SoundIndex( filename );
			break;

		case SET_VIDEO_PLAY:	//in game cinematic
			if (com_buildScript->integer)
			{
				fileHandle_t file;
				char	name[MAX_OSPATH];

				if (strstr( filename, "/") == NULL && strstr( filename, "\\") == NULL) {
					Com_sprintf ( name, sizeof(name), "video/%s", filename );
				} else {
					Com_sprintf ( name, sizeof(name), "%s", filename );
				}
				COM_StripExtension( name, name, sizeof(name) );
				COM_DefaultExtension( name, sizeof( name ), ".roq" );

				gi.FS_FOpenFile( name, &file, FS_READ );	// trigger the file copy
				if (file)
				{
					gi.FS_FCloseFile( file );
				}
			}
			break;

		case SET_ADDRHANDBOLT_MODEL:
		case SET_ADDLHANDBOLT_MODEL:
			{
				gi.G2API_PrecacheGhoul2Model( filename );
			}
			break;
		case SET_WEAPON:
			{
				const int wp = GetIDForString( WPTable, filename );
				if (wp > 0)
				{
					gitem_t *item = FindItemForWeapon( (weapon_t) wp);
					RegisterItem( item );	//make sure the weapon is cached in case this runs at startup
				}
			}
			break;

		default:
			break;
	}
}
