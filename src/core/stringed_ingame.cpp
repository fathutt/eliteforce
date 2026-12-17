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

// Filename:-	stringed_ingame.cpp
// Native .def localization table loaded from text/<lang>/<pack>.def
// across VFS layers (assets -> data/shared -> data/<id> -> user/<id> -> mods).

#include "../server/server.h"
#include "q_shared.h"
#include "qcommon.h"

#include "stringed_ingame.h"
#include "text_def.h"

#include <cctype>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

cvar_t *se_language = nullptr;

namespace {

struct SE_Entry_t {
	std::string text;
	std::string source;
	std::string over;
};

std::map<std::string, SE_Entry_t> s_entries;
std::set<std::string>             s_loggedMissing;
std::vector<std::string>          s_languagesAvailable;
int                               s_languageGeneration = 0;

struct DefLoadCtx {
	int files;
	int entries;
};

static std::string UpperKey( const char *psKey )
{
	char sRef[256];
	Q_strncpyz( sRef, psKey, sizeof( sRef ) );
	Q_strupr( sRef );
	return std::string( sRef );
}

static void SE_OnDefLayerFile( const char *sourceLabel, const char *fileStem,
							   const char *data, int len, void *ctx )
{
	DefLoadCtx *st = static_cast<DefLoadCtx *>( ctx );
	std::vector<df3text::DefEntry> parsed;
	std::vector<std::string> warnings;
	const int n = df3text::ParseDef( fileStem, data,
		static_cast<size_t>( len > 0 ? len : 0 ), sourceLabel, parsed, warnings );

	for ( const std::string &w : warnings ) {
		Com_Printf( S_COLOR_YELLOW "DF3 TEXT: %s\n", w.c_str() );
	}

	for ( const df3text::DefEntry &e : parsed ) {
		SE_SetStringFrom( e.key.c_str(), e.text.c_str(), sourceLabel );
	}

	st->files++;
	st->entries += n;
}

static void SE_LoadDefPackages( const char *psLanguage )
{
	DefLoadCtx ctx = { 0, 0 };

	// Base English layer first across all VFS layers so partial translations
	// keep English for keys not yet translated (DF-Shared-Formats section 6).
	FS_ForEachLayerFile( "text/en", ".def", SE_OnDefLayerFile, &ctx );

	const std::string langCode = df3text::LangCodeFor( psLanguage ? psLanguage : "" );
	if ( !langCode.empty() && langCode != "en" ) {
		const std::string dir = "text/" + langCode;
		FS_ForEachLayerFile( dir.c_str(), ".def", SE_OnDefLayerFile, &ctx );

		std::string lowLang;
		if ( psLanguage ) {
			for ( const char *p = psLanguage; *p; ++p ) {
				lowLang += static_cast<char>( tolower( static_cast<unsigned char>( *p ) ) );
			}
		}
		if ( !lowLang.empty() && lowLang != langCode && lowLang != "english" ) {
			const std::string fullDir = "text/" + lowLang;
			FS_ForEachLayerFile( fullDir.c_str(), ".def", SE_OnDefLayerFile, &ctx );
		}
	}

	if ( ctx.files > 0 ) {
		Com_Printf( "strings: %i .def file(s) read, %i entry(s)\n", ctx.files, ctx.entries );
	}
}

static void SE_String_f( void )
{
	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "usage: string <PACKAGE_REFERENCE>\n" );
		return;
	}

	const char *psKey = Cmd_Argv( 1 );
	if ( !SE_HasString( psKey ) ) {
		Com_Printf( "string %s: not in the table\n", psKey );
		return;
	}

	Com_Printf( "string %s: \"%s\" from %s\n", psKey, SE_GetString( psKey ),
		SE_WhereFrom( psKey ) );
}

static void SE_ReloadStrings_f( void )
{
	if ( Cvar_VariableIntegerValue( "devMode" ) == 0 ) {
		Com_Printf( "reload_strings requires devMode 1\n" );
		return;
	}
	const char *lang = ( se_language && se_language->string[0] ) ? se_language->string : "english";
	const char *err = SE_LoadLanguage( lang, SE_TRUE );
	if ( err ) {
		Com_Printf( S_COLOR_RED "reload_strings: failed for \"%s\": %s\n", lang, err );
	}
}

} // namespace

void SE_SetStringFrom( const char *psPackageAndStringReference, const char *psText, const char *psSource )
{
	if ( !psPackageAndStringReference || !psText ) {
		return;
	}

	SE_Entry_t &entry = s_entries[UpperKey( psPackageAndStringReference )];

	if ( psSource && psSource[0] ) {
		if ( !entry.source.empty() && entry.source != psSource ) {
			entry.over = entry.source;
		}
		entry.source = psSource;
	}
	entry.text = psText;
}

void SE_SetString( const char *psPackageAndStringReference, const char *psText )
{
	SE_SetStringFrom( psPackageAndStringReference, psText, "unknown" );
}

const char *SE_WhereFrom( const char *psKey )
{
	static std::string s_where;
	if ( !psKey || !psKey[0] ) {
		return "unknown";
	}

	auto it = s_entries.find( UpperKey( psKey ) );
	if ( it == s_entries.end() ) {
		return "unknown";
	}
	const SE_Entry_t &e = it->second;
	if ( e.source.empty() ) {
		return "unknown";
	}
	if ( !e.over.empty() ) {
		s_where = e.source + " (over " + e.over + ")";
		return s_where.c_str();
	}
	return e.source.c_str();
}

qboolean SE_HasString( const char *psPackageAndStringReference )
{
	if ( !psPackageAndStringReference || !psPackageAndStringReference[0] ) {
		return qfalse;
	}
	return ( s_entries.find( UpperKey( psPackageAndStringReference ) ) != s_entries.end() )
		? qtrue : qfalse;
}

const char *SE_GetString( const char *psPackageAndStringReference )
{
	if ( !psPackageAndStringReference || !psPackageAndStringReference[0] ) {
		return "";
	}
	auto it = s_entries.find( UpperKey( psPackageAndStringReference ) );
	if ( it != s_entries.end() ) {
		return it->second.text.c_str();
	}
	return "";
}

const char *SE_GetString( const char *psPackageReference, const char *psStringReference )
{
	char sReference[256];
	Com_sprintf( sReference, sizeof( sReference ), "%s_%s", psPackageReference, psStringReference );
	return SE_GetString( sReference );
}

const char *SE_GetStringOrKey( const char *psPackageAndStringReference )
{
	if ( !psPackageAndStringReference || !psPackageAndStringReference[0] ) {
		return "";
	}
	if ( SE_HasString( psPackageAndStringReference ) ) {
		return SE_GetString( psPackageAndStringReference );
	}
	if ( s_loggedMissing.insert( psPackageAndStringReference ).second ) {
		Com_Printf( S_COLOR_YELLOW "DF3 TEXT: missing key '%s'\n", psPackageAndStringReference );
	}
	return psPackageAndStringReference;
}

int SE_LanguageGeneration( void )
{
	return s_languageGeneration;
}

int SE_LanguageNumber( const char *psLanguage )
{
	if ( !psLanguage || !psLanguage[0] ) {
		return 0;
	}
	static const char *kLangs[] = {
		"english", "french", "german", "british", "korean",
		"taiwanese", "italian", "spanish", "japanese",
	};
	for ( int i = 0; i < static_cast<int>( ARRAY_LEN( kLangs ) ); i++ ) {
		if ( !Q_stricmp( psLanguage, kLangs[i] ) ) {
			return i;
		}
	}
	return 0;
}

int SE_GetNumLanguages( void )
{
	if ( s_languagesAvailable.empty() ) {
		std::set<std::string> seen;
		int numTextDirs = 0;
		char **textDirs = FS_ListFiles( "text", "/", &numTextDirs );
		static const struct { const char *code; const char *name; } kCodeToName[] = {
			{ "en", "english" },
			{ "ru", "russian" },
			{ "de", "german" },
			{ "fr", "french" },
			{ "it", "italian" },
			{ "es", "spanish" },
			{ "ja", "japanese" },
			{ "ko", "korean" },
			{ "zh", "taiwanese" },
			{ "pl", "polish" },
			{ "th", "thai" },
			{ "en_gb", "british" },
		};
		for ( int i = 0; i < numTextDirs; i++ ) {
			const char *dirName = textDirs[i];
			if ( !dirName || !dirName[0] || dirName[0] == '.' ) {
				continue;
			}
			const char *langName = dirName;
			for ( size_t k = 0; k < ARRAY_LEN( kCodeToName ); k++ ) {
				if ( !Q_stricmp( dirName, kCodeToName[k].code ) ) {
					langName = kCodeToName[k].name;
					break;
				}
			}
			if ( seen.insert( langName ).second ) {
				if ( !Q_stricmp( langName, "english" ) ) {
					s_languagesAvailable.insert( s_languagesAvailable.begin(), langName );
				} else {
					s_languagesAvailable.push_back( langName );
				}
			}
		}
		FS_FreeFileList( textDirs );
	}

	return static_cast<int>( s_languagesAvailable.size() );
}

const char *SE_GetLanguageName( int iLangIndex )
{
	if ( iLangIndex >= 0 && iLangIndex < static_cast<int>( s_languagesAvailable.size() ) ) {
		return s_languagesAvailable[iLangIndex].c_str();
	}
	assert( 0 );
	return "";
}

const char *SE_LoadLanguage( const char *psLanguage, SE_BOOL /*bLoadDebug*/ )
{
	if ( !psLanguage || !psLanguage[0] ) {
		assert( 0 && "SE_LoadLanguage(): Bad language name!" );
		return nullptr;
	}

	s_entries.clear();
	s_loggedMissing.clear();
	SE_LoadDefPackages( psLanguage );
	s_languageGeneration++;
	return nullptr;
}

void SE_Init( void )
{
	s_entries.clear();
	s_loggedMissing.clear();
	s_languagesAvailable.clear();

	se_language = Cvar_Get( "se_language", "english", CVAR_ARCHIVE | CVAR_NORESTART,
		"which language the text is in, by name: english, german, french, ..." );

	// One-time migration from legacy numeric sp_language cvar in old user configs.
	{
		const char *psOld = Cvar_VariableString( "sp_language" );
		if ( psOld && psOld[0] && !Q_stricmp( se_language->string, "english" ) ) {
			static const char *psNames[] = {
				"english", "french", "german", "british", "korean",
				"taiwanese", "italian", "spanish", "japanese",
			};
			const int iOld = atoi( psOld );
			if ( iOld > 0 && iOld < static_cast<int>( ARRAY_LEN( psNames ) ) ) {
				Com_Printf( "sp_language was %i, which is %s; se_language set to "
					"that. The old name is not read again.\n", iOld, psNames[iOld] );
				Cvar_Set( "se_language", psNames[iOld] );
			}
		}
	}

	Cmd_AddCommand( "string", SE_String_f );
	Cmd_AddCommand( "reload_strings", SE_ReloadStrings_f );

	const char *psErrorMessage = SE_LoadLanguage( se_language->string );
	if ( psErrorMessage ) {
		Com_Error( ERR_DROP, "SE_Init() Unable to load language: \"%s\"!\nError: \"%s\"\n",
			se_language->string, psErrorMessage );
	}
}

void SE_ShutDown( void )
{
	Cmd_RemoveCommand( "string" );
	Cmd_RemoveCommand( "reload_strings" );
	s_entries.clear();
	s_loggedMissing.clear();
	s_languagesAvailable.clear();
}

void SE_CheckForLanguageUpdates( void )
{
	if ( se_language && se_language->modified ) {
		const char *psErrorMessage = SE_LoadLanguage( se_language->string, SE_TRUE );
		if ( psErrorMessage ) {
			Com_Error( ERR_DROP, "%s", psErrorMessage );
		}
		se_language->modified = SE_FALSE;
	}
}
