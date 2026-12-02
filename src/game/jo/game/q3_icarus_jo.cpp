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

// Jedi Outcast ICARUS runtime bridge for CDf3GameInterface.
// Separated from src/game/common/game/Q3_Interface.cpp (ARC-03e) until ICA-08
// unifies the JO and JA ICARUS runtimes (g_ICARUS.cpp / Q3_Registers.cpp).

#include "game/g_local.h"
#include "game/g_icarus.h"
#include "game/Q3_Interface.h"
#include "game/Q3_Registers.h"

extern int ICARUS_GetScript( const char *name, char **buf );
extern int ICARUS_RunScript( gentity_t *ent, const char *name );
extern int ICARUS_LinkEntity( int entID, int icarusID );
extern int Q3_VariableSave( void );
extern int Q3_VariableLoad( void );

void *ICARUS_Malloc( int iSize )
{
	return gi.Malloc( iSize, TAG_ICARUS, qtrue );
}

void ICARUS_Free( void *pMem )
{
	gi.Free( pMem );
}

static void Q3_InterfaceNotReached( const char *what )
{
	gi.Error( ERR_FATAL,
			  "CDf3GameInterface::%s was reached, and the merge has not "
			  "implemented it yet. This is not a stub that quietly does nothing "
			  "- see q3_icarus_jo.cpp (ICA-08).", what );
}

static int Q3_ReadScript( const char *name, void **buf )
{
	return ICARUS_GetScript( va( "%s/%s", Q3_SCRIPT_DIR, name ), (char **)buf );
}

static gentity_t *Q3_GetEntityByName( const char *name )
{
	gentity_t			*ent;
	entlist_t::iterator	ei;
	char				temp[1024];

	if ( name == NULL || name[0] == '\0' )
		return NULL;

	Q_strncpyz( temp, name, sizeof(temp) );

	ei = ICARUS_EntList.find( Q_strupr( temp ) );

	if ( ei == ICARUS_EntList.end() )
		return NULL;

	ent = &g_entities[(*ei).second];
	return ent;
}

//---------------------------------------------------------------------------
// Variable registers (forward to jo/game/Q3_Registers.cpp until ICA-08)
//---------------------------------------------------------------------------

int CDf3GameInterface::VariableDeclared( const char *name )
{
	return Q3_VariableDeclared( name );
}

int CDf3GameInterface::GetFloatVariable( const char *name, float *value )
{
	return Q3_GetFloatVariable( name, value );
}

int CDf3GameInterface::GetStringVariable( const char *name, const char **value )
{
	return Q3_GetStringVariable( name, value );
}

int CDf3GameInterface::GetVectorVariable( const char *name, vec3_t value )
{
	return Q3_GetVectorVariable( name, value );
}

void CDf3GameInterface::InitVariables( void )
{
	Q3_InitVariables();
}

int CDf3GameInterface::SetFloatVariable( const char *name, float value )
{
	return Q3_SetFloatVariable( name, value );
}

int CDf3GameInterface::SetStringVariable( const char *name, const char *value )
{
	return Q3_SetStringVariable( name, value );
}

int CDf3GameInterface::SetVectorVariable( const char *name, const char *value )
{
	return Q3_SetVectorVariable( name, value );
}

void CDf3GameInterface::VariableSaveFloats( varFloat_m &fmap )
{
	(void)fmap;
}

void CDf3GameInterface::VariableSaveStrings( varString_m &smap )
{
	(void)smap;
}

int CDf3GameInterface::VariableSave( void )
{
	return Q3_VariableSave();
}

void CDf3GameInterface::VariableLoadFloats( varFloat_m &fmap )
{
	(void)fmap;
}

void CDf3GameInterface::VariableLoadStrings( int type, varString_m &fmap )
{
	(void)type;
	(void)fmap;
}

int CDf3GameInterface::VariableLoad( void )
{
	return Q3_VariableLoad();
}

void CDf3GameInterface::DeclareVariable( int type, const char *name )
{
	Q3_DeclareVariable( type, name );
}

void CDf3GameInterface::FreeVariable( const char *name )
{
	Q3_FreeVariable( name );
}

//---------------------------------------------------------------------------
// Lifecycle, entity/script registries, and precaching (JO runtime until ICA-08)
//---------------------------------------------------------------------------

CDf3GameInterface::CDf3GameInterface() : IGameInterface()
{
	m_numVariables = 0;
	m_entFilter = -1;
}

CDf3GameInterface::~CDf3GameInterface()
{
}

int CDf3GameInterface::GetEntFilter( void ) const
{
	return ICARUS_entFilter;
}

char *CDf3GameInterface::CopyCvarValue( const char *cvar_name )
{
	std::array<char, MAX_STRING_CHARS>& buf = ICARUS_CvarList[cvar_name];
	gi.Cvar_VariableStringBuffer( cvar_name, buf.data(), buf.size() );
	return buf.data();
}

void CDf3GameInterface::ClearEntityList( void )
{
	ICARUS_EntList.clear();
}

bool CDf3GameInterface::InitEntity( gentity_t *pEntity )
{
	// Make sure this is a fresh ent
	assert( iICARUS );
	assert( pEntity->m_iIcarusID == IIcarusInterface::ICARUS_INVALID );

	if ( pEntity->m_iIcarusID != IIcarusInterface::ICARUS_INVALID )
		return false;

	pEntity->m_iIcarusID = IIcarusInterface::GetIcarus()->GetIcarusID( pEntity->s.number );

	// Initialize all taskIDs to -1
	memset( &pEntity->taskID, -1, sizeof( pEntity->taskID ) );

	// Add this entity to a map of valid associated ents for quick retrieval later
	ICARUS_AssociateEnt( pEntity );

	// Precache all the entity's scripts
	ICARUS_PrecacheEnt( pEntity );

	return false;
}

void CDf3GameInterface::FreeEntity( gentity_t *ent )
{
	ICARUS_FreeEnt( ent );
}

void CDf3GameInterface::AssociateEntity( gentity_t *pEntity )
{
	ICARUS_AssociateEnt( pEntity );
}

int CDf3GameInterface::MakeValidScriptName( char **strScriptName )
{
	(void)strScriptName;
	Q3_InterfaceNotReached( "MakeValidScriptName" );
	return 0;
}

int CDf3GameInterface::RegisterScript( const char *strFileName, void **ppBuf, int &iLength )
{
	(void)strFileName;
	(void)ppBuf;
	(void)iLength;
	Q3_InterfaceNotReached( "RegisterScript" );
	return SCRIPT_COULDNOTREGISTER;
}

int CDf3GameInterface::PrecacheEntity( gentity_t *pEntity )
{
	ICARUS_PrecacheEnt( pEntity );
	return 0;
}

void CDf3GameInterface::RunScript( const gentity_t *pEntity, const char *strScriptName )
{
	if ( !strScriptName || !strScriptName[0] )
	{
		return;
	}

	if ( !Q_stricmpn( strScriptName, Q3_SCRIPT_DIR, strlen( Q3_SCRIPT_DIR ) ) )
	{
		ICARUS_RunScript( const_cast<gentity_t *>( pEntity ), strScriptName );
	}
	else
	{
		ICARUS_RunScript( const_cast<gentity_t *>( pEntity ), va( "%s/%s", Q3_SCRIPT_DIR, strScriptName ) );
	}
}

void CDf3GameInterface::Svcmd( void )
{
	Svcmd_ICARUS_f();
}

int CDf3GameInterface::LoadFile( const char *name, void **buf )
{
	return Q3_ReadScript( name, buf );
}

int CDf3GameInterface::LinkGame( int gameID, int icarusID )
{
	return ICARUS_LinkEntity( gameID, icarusID );
}

int CDf3GameInterface::CreateIcarus( int gameID )
{
	gentity_t *ent = &g_entities[gameID];

	if ( ent->m_iIcarusID == IIcarusInterface::ICARUS_INVALID )
	{
		ent->m_iIcarusID = IIcarusInterface::GetIcarus()->GetIcarusID( gameID );
	}

	return ent->m_iIcarusID;
}

int CDf3GameInterface::GetByName( const char *name )
{
	gentity_t *ent = Q3_GetEntityByName( name );
	return ( ent != NULL ) ? ent->s.number : -1;
}

// THE SENTINEL, AND IT IS NOT THE SAME NUMBER AS ACADEMY'S.
// Outcast's interpreter writes Q3_INFINITE into ID_RANDOM wait-forever;
// crossing with Academy's 34000000 breaks df3_wrand (kept separate until ICA-08).
float CDf3GameInterface::MaxFloat( void )
{
	return Q3_INFINITE;
}

void CDf3GameInterface::PrecacheRoff( const char *name )
{
	(void)name;
	Q3_InterfaceNotReached( "PrecacheRoff" );
}

void CDf3GameInterface::PrecacheScript( const char *name )
{
	(void)name;
	Q3_InterfaceNotReached( "PrecacheScript" );
}

void CDf3GameInterface::PrecacheSound( const char *name )
{
	(void)name;
	Q3_InterfaceNotReached( "PrecacheSound" );
}

void CDf3GameInterface::PrecacheFromSet( const char *setname, const char *filename )
{
	(void)setname;
	(void)filename;
	Q3_InterfaceNotReached( "PrecacheFromSet" );
}
