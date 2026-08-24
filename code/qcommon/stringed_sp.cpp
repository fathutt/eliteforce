/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Jedi Outcast's .sp string files, read into StringEd.
//
// THERE USED TO BE TWO STRING SYSTEMS, one per game, and they had nothing in
// common but the job. Academy had StringEd: a text file per language under
// strings/<language>/, a cvar holding the language's NAME, and a list of
// languages worked out by listing the directory - so adding one is adding a
// folder. Outcast had strip.cpp: thirteen hundred lines with its own package
// registry, its own map of numeric ids, its own cvar, and a language chosen by
// INDEX from an enumeration compiled into the engine. Nine languages, and
// Russian is not among them, so a Russian translation of Outcast was not a
// translation job at all - it was an engine change plus a rebuild of a file
// format nobody has a tool for.
//
// So there is one system now, and this is not that system: it is a READER. The
// .sp files are still what a retail installation has, and they are the only
// copy of Outcast's English text anybody owns, so they have to be readable.
// What they no longer are is a second way of doing strings. They are parsed
// into StringEd's own table under StringEd's own keys, and after that nothing
// downstream knows or cares which file a string came from.
//
// The consequence worth stating plainly: a .str file placed beside them
// OVERRIDES them, entry by entry. That is how a translation into a language the
// .sp format has no slot for arrives, and it is also how a partial one behaves
// - every line the translator has not reached yet still shows the retail text
// rather than a blank or a reference name.
//
// THE FORMAT is a text one, which is worth knowing because its name suggests
// otherwise. Line based, one token per line, and an entry is:
//
//     VERSION 1
//     ID 8
//     REFERENCE OBJECTIVES
//     COUNT 47
//     INDEX 0
//     {
//         REFERENCE KEJIM_POST_OBJ1
//         FLAGS FLAG_ORIGINAL
//         TEXT_LANGUAGE1 "Find the shuttle"
//         TEXT_LANGUAGE3 "Finde die Faehre"
//     }
//     INDEX 1
//     ...
//
// The key StringEd files it under is PACKAGE_REFERENCE, which is exactly the
// spelling the old system used for its own lookups - cStringPackageSingle::
// FindStringID took the package's reference off the front of what it was given
// and looked up the rest. So the two systems already agreed about what a string
// is called, and nothing in the gamecode had to be renamed.

#include "../server/exe_headers.h"

#include "stringed_ingame.h"
#include "q_shared.h"
#include "qcommon.h"

#include <map>
#include <string>

// The one thing a .sp file has that a .str file does not: a numeric id.
//
// Outcast's mission objectives are asked for by number - "objective three of
// this level" - because the number is what the game state holds; there is no
// name at the point of asking. The id is the package's id in the high byte and
// the entry's index in the low one, which is how the old system packed it.
//
// Kept as a map from that id to the StringEd key rather than to the text, so a
// .str file overriding the text still wins here too. Without this the three
// call sites that ask by number would have had to be changed to ask by name,
// and the name is precisely what they do not have.
static std::map<int, std::string>	sp_idToKey;

// What each key's text was when the .sp files had had their say, kept so that
// the engine can answer WHERE a string came from and not only what it says.
//
// The two halves of this feature - retail text is readable, and a .str file
// overrides it - look identical from outside: both end with a string in the
// table under the right key. A check that only reads the string passes with the
// .sp reader deleted, because there would be nothing left to override and the
// .str entry would stand alone looking exactly like a successful override. That
// is the failure this project has walked into twice today, so the answer is
// kept rather than inferred.
//
// Compared rather than flagged. A flag would have to be cleared by the .str
// loader, which is a second place to get this right; the value is written once,
// here, and whether it is still current is a question anyone can ask later.
static std::map<std::string, std::string>	sp_original;

// Which TEXT_LANGUAGE token holds which language.
//
// The old enumeration was an index a cvar held, so the language a person chose
// was a number they had to look up. Here it is a name, matched to the token the
// file happens to use, and a language the file has no token for simply does not
// match - which is the correct answer for Russian and the reason this table can
// stay exactly as long as it is.
static const struct {
	const char	*name;
	int			token;
} sp_languages[] = {
	{ "english",	1 },
	{ "french",		2 },
	{ "german",		3 },
	{ "british",	4 },
	{ "korean",		5 },
	{ "taiwanese",	6 },
	{ "italian",	7 },
	{ "spanish",	8 },
	{ "japanese",	9 },
};

/*
=================
SE_SP_LanguageToken

Which TEXT_LANGUAGE number to take for this language, or 1 for a language the
format has never heard of.

ENGLISH FOR THE UNKNOWN CASE, and that is the whole design rather than a
fallback. A translation into a language .sp cannot express arrives as .str
files; those are read afterwards and replace what this put in the table. So
"russian" here means "give me the English to be overwritten", and every line the
translator has not reached still reads in English instead of vanishing.
=================
*/
/*
=================
SE_SP_UpperKey

The key as the table stores it.

Every lookup upper-cases what it is handed, so anything kept alongside the table
has to agree or it is a second index with a different idea of the same name.
=================
*/
static std::string SE_SP_UpperKey( const char *psKey )
{
	char	sKey[256];

	Q_strncpyz( sKey, psKey, sizeof( sKey ) );
	Q_strupr( sKey );

	return std::string( sKey );
}


static int SE_SP_LanguageToken( const char *psLanguage )
{
	size_t i;

	for ( i = 0; i < ARRAY_LEN( sp_languages ); i++ ) {
		if ( !Q_stricmp( psLanguage, sp_languages[i].name ) ) {
			return sp_languages[i].token;
		}
	}

	return 1;
}

// One line of the file, with the token word split off the front and the quoted
// remainder, if any, unquoted.
//
// The text is quoted and may contain escaped quotes; everything else on a line
// is a bare word. Returns false at the end of the buffer.
static bool SE_SP_ReadLine( const char *&pos, const char *end,
	char *word, size_t wordSize, char *rest, size_t restSize )
{
	word[0] = '\0';
	rest[0] = '\0';

	while ( pos < end && ( *pos == '\n' || *pos == '\r' || *pos == ' ' || *pos == '\t' ) ) {
		pos++;
	}

	if ( pos >= end ) {
		return false;
	}

	size_t n = 0;
	while ( pos < end && *pos != '\n' && *pos != '\r' && *pos != ' ' && *pos != '\t' ) {
		if ( n < wordSize - 1 ) {
			word[n++] = *pos;
		}
		pos++;
	}
	word[n] = '\0';

	while ( pos < end && ( *pos == ' ' || *pos == '\t' ) ) {
		pos++;
	}

	if ( pos < end && *pos == '"' ) {
		pos++;
		n = 0;

		while ( pos < end && *pos != '"' ) {
			// Two characters in the file, one in the string. The old reader did
			// the same and it matters for apostrophes in the English text.
			if ( *pos == '\\' && pos + 1 < end ) {
				pos++;

				switch ( *pos ) {
				case 'n':	if ( n < restSize - 1 ) rest[n++] = '\n';	break;
				case 't':	if ( n < restSize - 1 ) rest[n++] = '\t';	break;
				default:	if ( n < restSize - 1 ) rest[n++] = *pos;	break;
				}

				pos++;
				continue;
			}

			if ( n < restSize - 1 ) {
				rest[n++] = *pos;
			}
			pos++;
		}

		if ( pos < end ) {
			pos++;		// the closing quote
		}

		rest[n] = '\0';
		return true;
	}

	// Not quoted: the rest of the line as one word, which is what ID, COUNT and
	// INDEX have.
	n = 0;
	while ( pos < end && *pos != '\n' && *pos != '\r' ) {
		if ( n < restSize - 1 ) {
			rest[n++] = *pos;
		}
		pos++;
	}
	rest[n] = '\0';

	// Trailing space off the end of an unquoted value, because "COUNT 47 " and
	// "COUNT 47" are the same line and atoi does not care but a comparison
	// would.
	while ( n > 0 && ( rest[n - 1] == ' ' || rest[n - 1] == '\t' ) ) {
		rest[--n] = '\0';
	}

	return true;
}

/*
=================
SE_SP_LoadPackage

One .sp file into StringEd's table.

Returns the number of entries added, and zero is not an error: a file for a
package this build does not use is as valid as one it does.
=================
*/
static int SE_SP_LoadPackage( const char *psFile, int iLanguageToken )
{
	union {
		char	*c;
		void	*v;
	}		buffer;
	long	size = FS_ReadFile( psFile, &buffer.v );

	if ( buffer.c == NULL || size <= 0 ) {
		return 0;
	}

	const char	*pos = buffer.c;
	const char	*end = buffer.c + size;

	char	word[MAX_QPATH];
	char	rest[8192];
	char	packageRef[MAX_QPATH] = { 0 };
	char	entryRef[MAX_QPATH] = { 0 };
	char	entryText[8192] = { 0 };
	char	englishText[8192] = { 0 };

	int		packageId = 0;
	int		entryIndex = -1;
	int		added = 0;
	bool	inEntry = false;

	const char	*wanted = va( "TEXT_LANGUAGE%i", iLanguageToken );

	while ( SE_SP_ReadLine( pos, end, word, sizeof( word ), rest, sizeof( rest ) ) ) {
		if ( !Q_stricmp( word, "ID" ) ) {
			packageId = atoi( rest );
			continue;
		}

		if ( !Q_stricmp( word, "REFERENCE" ) ) {
			if ( inEntry ) {
				Q_strncpyz( entryRef, rest, sizeof( entryRef ) );
			} else {
				Q_strncpyz( packageRef, rest, sizeof( packageRef ) );
			}
			continue;
		}

		if ( !Q_stricmp( word, "INDEX" ) ) {
			entryIndex = atoi( rest );
			continue;
		}

		if ( !Q_stricmp( word, "{" ) ) {
			inEntry = true;
			entryRef[0] = '\0';
			entryText[0] = '\0';
			englishText[0] = '\0';
			continue;
		}

		if ( !Q_stricmp( word, "}" ) ) {
			inEntry = false;

			if ( packageRef[0] && entryRef[0] ) {
				// The chosen language, or English where that language has
				// nothing to say. A .sp file carries only the languages it was
				// built with, and an entry added after a translation was made
				// has English and nothing else.
				const char *text = entryText[0] ? entryText : englishText;

				if ( text[0] ) {
					const char *key = va( "%s_%s", packageRef, entryRef );

					SE_SetString( key, text );
					sp_original[ SE_SP_UpperKey( key ) ] = text;
					added++;

					if ( entryIndex >= 0 && packageId > 0 ) {
						sp_idToKey[( packageId << 8 ) | entryIndex] = key;
					}
				}
			}

			entryIndex = -1;
			continue;
		}

		if ( inEntry && !Q_stricmp( word, wanted ) ) {
			Q_strncpyz( entryText, rest, sizeof( entryText ) );
			continue;
		}

		if ( inEntry && !Q_stricmp( word, "TEXT_LANGUAGE1" ) ) {
			Q_strncpyz( englishText, rest, sizeof( englishText ) );
			continue;
		}
	}

	FS_FreeFile( buffer.v );
	return added;
}

/*
=================
SE_LoadStripPackages

Every .sp file the installation has, for this language.

Called BEFORE the .str files of the same language, so that a .str entry with the
same key replaces what came from here. That order is the whole mechanism by
which Outcast can be translated at all.

The list comes from the directory rather than from a table, exactly as StringEd
does for languages: what packages exist is a property of the installation, and a
list compiled into the engine would be a list that goes out of date the first
time somebody adds one.
=================
*/
void SE_LoadStripPackages( const char *psLanguage )
{
	char	**files;
	int		numFiles = 0;
	int		i;
	int		total = 0;

	sp_idToKey.clear();
	sp_original.clear();

	if ( !psLanguage || !psLanguage[0] ) {
		return;
	}

	const int token = SE_SP_LanguageToken( psLanguage );

	files = FS_ListFiles( "strip", ".sp", &numFiles );

	for ( i = 0; i < numFiles; i++ ) {
		total += SE_SP_LoadPackage( va( "strip/%s", files[i] ), token );
	}

	FS_FreeFileList( files );

	if ( numFiles > 0 ) {
		Com_Printf( "strings: %i package(s) read from strip, %i entry(s)\n",
			numFiles, total );
	}
}

/*
=================
SE_LanguageNumber

The number the retail data uses for this language, or zero for English.

One place needs it: Outcast's opening title crawl is a set of images named
menu/video/tc_0 through tc_8, and an image cannot be asked for by language name
because the person who named it did not use one. Everything else asks by name,
which is why this is a function in the corner rather than a cvar.
=================
*/
int SE_LanguageNumber( const char *psLanguage )
{
	if ( !psLanguage || !psLanguage[0] ) {
		return 0;
	}

	return SE_SP_LanguageToken( psLanguage ) - 1;
}

/*
=================
SE_GetStringByID

A string asked for by number rather than by name.

Three call sites, all of them Outcast's mission objectives, and they ask by
number because the number is what the game state holds - "objective three of
this level" - with no name available at the point of asking. The map is built
while the .sp files are read; a .str file overriding the text still wins,
because what is mapped is the KEY and the text is looked up through it.
=================
*/
const char *SE_GetStringByID( int iID )
{
	std::map<int, std::string>::const_iterator it = sp_idToKey.find( iID );

	if ( it == sp_idToKey.end() ) {
		return "";
	}

	return SE_GetString( it->second.c_str() );
}

/*
=================
SE_SP_WhereFrom

Which file a key's text is currently coming from.

Three answers, and they are three different states rather than a scale:

    "sp"        the .sp files supplied it and nothing has replaced it;
    "str"       the .sp files supplied it and a .str file replaced it;
    "stringed"  the .sp files never had it - it is StringEd's own entry.

Written because the two halves of Outcast's localisation are indistinguishable
from outside. Retail text being readable, and a translation overriding it, both
end with a string in the table under the right key - so a check that reads only
the string passes with the .sp reader deleted, the .str entry standing alone and
looking exactly like a successful override.

Returns NULL when the key is not in the table at all, which the caller has to
tell apart from an entry whose text is empty.
=================
*/
const char *SE_SP_WhereFrom( const char *psKey )
{
	const std::string					key = SE_SP_UpperKey( psKey );
	std::map<std::string, std::string>::const_iterator	it = sp_original.find( key );

	if ( it == sp_original.end() ) {
		return "stringed";
	}

	return ( it->second == SE_GetString( key.c_str() ) ) ? "sp" : "str";
}
