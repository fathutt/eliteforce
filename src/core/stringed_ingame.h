/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 contributors

This file is part of the DF3 / OpenJK source code.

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

// Filename:-	stringed_ingame.h
// Native .def localization table (text/<lang>/<pack>.def).

#ifndef STRINGED_INGAME_H
#define STRINGED_INGAME_H

#define SE_BOOL  qboolean
#define SE_TRUE  qtrue
#define SE_FALSE qfalse

extern cvar_t *se_language;

void        SE_Init( void );
void        SE_ShutDown( void );
void        SE_CheckForLanguageUpdates( void );
int         SE_GetNumLanguages( void );
const char *SE_GetLanguageName( int iLangIndex );
const char *SE_LoadLanguage( const char *psLanguage, SE_BOOL bLoadDebug = SE_TRUE );

void        SE_SetString( const char *psPackageAndStringReference, const char *psText );
void        SE_SetStringFrom( const char *psPackageAndStringReference, const char *psText, const char *psSource );
const char *SE_WhereFrom( const char *psKey );

qboolean    SE_HasString( const char *psPackageAndStringReference );
const char *SE_GetStringOrKey( const char *psPackageAndStringReference );
int         SE_LanguageGeneration( void );
int         SE_LanguageNumber( const char *psLanguage );

const char *SE_GetString( const char *psPackageReference, const char *psStringReference );
const char *SE_GetString( const char *psPackageAndStringReference );

#endif // STRINGED_INGAME_H
