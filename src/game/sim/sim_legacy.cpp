//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/q_shared.c                                $
// $Revision:: 36                                                             $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 2:36p                                                  $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// A mix of functions used by every part of the code

#include "sim_legacy_types.h"

#ifdef _WIN32
#pragma optimize( "", off )
#endif

static const char musicmoods[ mood_totalnumber ][ 16 ] =
{
	"none",
	"normal",
	"action",
	"suspense",
	"mystery",
	"success",
	"failure",
	"surprise",
	"special",
	"aux1",
	"aux2",
	"aux3",
	"aux4",
	"aux5",
	"aux6",
	"aux7"
};

static const char eaxmodes[ eax_totalnumber ][ 16 ] =
{
	"generic",
	"paddedcell",
	"room",
	"bathroom",
	"livingroom",
	"stoneroom",
	"auditorium",
	"concerthall",
	"cave",
	"arena",
	"hangar",
	"carpetedhallway",
	"hallway",
	"stonecorridor",
	"alley",
	"forest",
	"city",
	"mountains",
	"quarry",
	"plain",
	"parkinglot",
	"sewerpipe",
	"underwater",
	"drugged",
	"dizzy",
	"psychotic"
};

/*
=================
MusicMood_NameToNum
=================
*/
int MusicMood_NameToNum( const char * name )
{
	int i;
	
	if ( !name )
		return -1;
	
	for ( i = 0; i < mood_totalnumber; i++ )
	{
		if ( !strcmpi( name, musicmoods[ i ] ) )
		{
			return i;
		}
	}
	return -1;
}

/*
=================
MusicMood_NumToName
=================
*/
const char * MusicMood_NumToName( int num )
{
	if ( ( num < 0 ) || ( num >= mood_totalnumber ) )
		return "";
	else
		return musicmoods[ num ];
}

/*
=================
EAXMode_NameToNum
=================
*/
int EAXMode_NameToNum( const char * name )
{
	int i;
	
	if ( !name )
		return -1;
	
	for ( i = 0; i < eax_totalnumber; i++ )
	{
		if ( !strcmpi( name, eaxmodes[ i ] ) )
		{
			return i;
		}
	}
	return -1;
}

/*
=================
EAXMode_NumToName
=================
*/
const char * EAXMode_NumToName( int num )
{
	if ( ( num < 0 ) || ( num >= eax_totalnumber ) )
		return "";
	else
		return eaxmodes[ num ];
}

static const char playerStatNames[ STAT_LAST_STAT ][ 32 ] =
{
	"health",
	"dead_yaw",
	"ammo_left",
	"clipammo_left",
	"num_shots_left",
	"max_num_shots_left",
	"ammo_right",
	"clipammo_right",
	"num_shots_right",
	"armor_level",
	"maxammo_left",
	"maxammo_right",
	"maxclipammo_left",
	"maxclipammo_right",
	"ammo_type1",
	"ammo_type2",
	"ammo_type3",
	"ammo_type4",
	"last_pain",
	"accumulated_pain",
	"bosshealth",
	"bossnameIndex",
	"cinematic",
	"addfade",
	"letterbox",
	"poweruptime",

	"weapon_generic1",
	"weapon_generic2",

	"itemicon",
	"itemtext",

	"enemies_killed",
	"teammates_killed",
	"shots_fired",
	"shots_hit",
	"accuracy",
	"mission_duration",

	"generic",

	"num_objectives",
	"complete_objectives",
	"failed_objectives",
	"incomplete_objectives",

	"specialmovetimer",
	"points",

	"secretstotal",
	"secretsfound",
	"itemstotal",
	"itemsfound"
};

//----------------------------------------------------------------
// Name:			GenerateHashForName (Squirrel)
// Class:			
//
// Description:		Generates an unsigned 32-bit integer hash
//					value for a given char* string.  The resulting
//					hash value is guaranteed to be in the range
//					of [0,maxHash).  If no maximum hash value is
//					desired, pass 0 for <maxHash>; this allows
//					<hash> to be any 32-bit unsigned int value.
// Parameters:		
//	const char* name		The string for which a hash will be generated
//	qboolean caseSensitive	If false, hash is generated from all lower-case
//	unsigned int maxHash	The non-inclusive maximum hash value desired
// 
// Returns:		unsigned int	32-bit unsigned hash value for <name>
//----------------------------------------------------------------
unsigned int GenerateHashForName( const char* name, qboolean caseSensitive, unsigned int maxHash )
{
	const char* scan;
	unsigned int hash = 0;
	unsigned int ch;

	/// Add each individual character to the hash
	for( scan = name; *scan; scan ++ )
	{
		/// Get character (or its lowercase version, if we're case-insensitive)
		ch = *scan;
		if( !caseSensitive )
			ch = tolower( ch );

		/// Multiply the existing hash by a magic number and add the new character
		hash &= 0x07ffffff; // clear the top 5 bits to make room for multiply
		hash *= 31;
		hash += ch;
	}

	/// Mod-clamp the hash to the range [0,maxHash) IF <maxHash> was specified
	if( maxHash )
		hash %= maxHash;

	return( hash );
}

//----------------------------------------------------------------
// Name:			PlayerStat_NameToNum
// Class:			
//
// Description:		Converts a player stat name to the corresponding index
//
// Parameters:		const char *name					- player stat name
//
// Returns:			int									- index of the player stat
//----------------------------------------------------------------

int PlayerStat_NameToNum( const char *name )
{
	int i;

	if ( !name )
		return -1;

	for ( i = 0 ; i < STAT_LAST_STAT ; i++ )
	{
		if ( strcmpi( name, playerStatNames[ i ] ) == 0 )
		{
			return i;
		}
	}

	return -1;
}

//====================================================================================

/*
============
COM_StripExtension
============
*/
void COM_StripExtension (const char *in, char *out)
   {
	while ( *in && ( *in != '.' ) )
		*out++ = *in++;
	*out = 0;
   }

/*
============
va

does a varargs printf into a temp buffer, so I don't need to have
varargs versions of all text functions.
FIXME: make this buffer size safe someday
============
*/
#define FGAME_VA_BUFFERS 8
#define FGAME_VA_STRING 16384

const char *va( const char *format, ... )
{
	va_list		argptr;
	static char		string[FGAME_VA_BUFFERS][FGAME_VA_STRING];
	static unsigned int	index = 0;
	char	*buf;

	buf = string[index & (FGAME_VA_BUFFERS - 1)];
	index++;

	va_start (argptr, format);
	vsnprintf (buf, sizeof( string[0] ), format, argptr);
	va_end (argptr);

	return buf;
}

char	com_token[MAX_STRING_CHARS];

/*
==============
COM_GetToken

Parse a token out of a string
==============
*/
const char *COM_GetToken(const char **data_p, qboolean crossline)
{
	unsigned int		c;
	int					len;
	const unsigned char *data;

	data = (const unsigned char*)*data_p;
	len = 0;
	com_token[0] = 0;

	if (!data)
	{
		*data_p = NULL;
		return "";
	}

// skip whitespace
skipwhite:
	while ( (c = *data) <= ' ')
	{
      if (c == '\n' && !crossline)
         {
         *data_p = (const char*) data;
         return "";
         }
		if ( !c )
		{
			*data_p = NULL;
			return "";
		}
		data++;
	}

// skip // comments
	if ( ( c == '/' ) && ( data[1] == '/' ) )
	{
		while ( *data && ( *data != '\n' ) )
			data++;
		goto skipwhite;
	}

// skip /* comments
	if ( ( c == '/' ) && ( data[1] == '*' ) )
	   {
      data++;
      while (*data)
         {
         if ( (*(data-1)=='*') && (*data == '/') )
            break;
         data++;
         }
		while ( *data && ( *data != '\n' ) )
			data++;
		goto skipwhite;
	   }

// handle quoted strings specially
	if (c == '\"')
	{
		data++;
		while (1)
		{
			c = *data++;
         if ( ( c == '\\' ) && ( *data == '\"' ) )
            {
			   if (len < MAX_STRING_CHARS)
			      {
				   com_token[len] = '\"';
				   len++;
			      }
            data++;
            }
			else if (c=='\"' || !c)
			{
				com_token[len] = 0;
				*data_p = (const char*)data;
				return com_token;
			}
         else if (len < MAX_STRING_CHARS)
			{
            if ( ( c == '\\' ) && ( *data == 'n' ) )
               {
               com_token[len] = '\n';
               data++;
               }
		      else
               {
               com_token[len] = c;
               }
				len++;
//            com_token[len] = c;
//				len++;
			}
		}
	}

// parse a regular word
	do
	{
		if (len < MAX_STRING_CHARS)
		{
			com_token[len] = c;
			len++;
		}
		data++;
		c = *data;
	} while (c>32);

	if (len == MAX_STRING_CHARS)
	{
//		Com_Printf ("Token exceeded %i chars, discarded.\n", MAX_STRING_CHARS);
		len = 0;
	}
	com_token[len] = 0;

	*data_p = (const char*)data;
	return com_token;
}

static char *SkipWhitespace( char *data, qboolean *hasNewLines )
{
	int c;

	while ( (c = *data) <= ' ')
	{
		if ( !c )
		{
			return NULL;
		}
		if ( c == '\n' )
		{
			*hasNewLines = qtrue;
		}
		data++;
	}

	return data;
}

char *COM_ParseExt( char **data_p, qboolean allowLineBreaks )
{
	int c = 0, len;
	qboolean hasNewLines = qfalse;
	char *data;

	data = *data_p;
	len = 0;
	com_token[0] = 0;

	// make sure incoming data is valid
	if ( !data )
	{
		*data_p = NULL;
		return com_token;
	}

	while ( 1 )
	{
		// skip whitespace
		data = SkipWhitespace( data, &hasNewLines );
		if ( !data )
		{
			*data_p = NULL;
			return com_token;
		}
		if ( hasNewLines && !allowLineBreaks )
		{
			*data_p = data;
			return com_token;
		}

		c = *data;

		// skip double slash comments
		if ( ( c == '/' ) && ( data[1] == '/' ) )
		{
			while ( *data && ( *data != '\n' ) )
				data++;
		}
		// skip /* */ comments
		else if ( ( c == '/' ) && ( data[1] == '*' ) )
		{
			while ( *data && ( ( *data != '*' ) || ( data[1] != '/' ) ) )
			{
				data++;
			}
			if ( *data )
			{
				data += 2;
			}
		}
		else
		{
			break;
		}
	}

	// handle quoted strings
	if (c == '\"')
	{
		data++;
		while (1)
		{
			c = *data++;
			if (c=='\"' || !c)
			{
				com_token[len] = 0;
				*data_p = ( char * ) data;
				return com_token;
			}
			if (len < MAX_TOKEN_CHARS)
			{
				com_token[len] = c;
				len++;
			}
		}
	}

	// parse a regular word
	do
	{
      if ( ( len > 0 ) && ( ( c == '{' ) || ( c == '}' ) ) )
      {
         break;
      }

		data++;
		if (len < MAX_TOKEN_CHARS)
		{
         // handle '\n' correctly
         if ( ( c == '\\' ) && ( *data == 'n' ) )
            {
            com_token[len] = '\n';
            data++;
            }
         else
            {
            com_token[len] = c;
            }
			len++;

         if ( ( len == 1 ) && ( ( c == '{' ) || ( c == '}' ) ) )
         {
            break;
         }

		}
		c = *data;
	} while (c>32);

	if (len == MAX_TOKEN_CHARS)
	{
//		Com_Printf ("Token exceeded %i chars, discarded.\n", MAX_TOKEN_CHARS);
		len = 0;
	}
	com_token[len] = 0;

	*data_p = ( char * ) data;
	return com_token;
}

/*
==============
COM_Parse

Parse a token out of a string
==============
*/
const char *COM_Parse (const char **data_p)
{
   return COM_GetToken( data_p, 1 );
}

/*
============================================================================

					LIBRARY REPLACEMENT FUNCTIONS

============================================================================
*/
// Q_strcat, Q_strlwr, Q_strncpyz, Q_stricmpn, Q_stricmp, and Q_CleanStr live
// in src/core/q_string.cpp (GAME-02).

void Com_sprintf (char *dest, int size, const char *fmt, ...)
{
	char	bigbuffer[0x10000];
	int		len;
	va_list		argptr;

	va_start (argptr,fmt);
	len = vsnprintf (bigbuffer, sizeof( bigbuffer ), fmt, argptr);
	va_end (argptr);
	if (len >= size)
		Com_WPrintf ("Com_sprintf: overflow of %i in %i\n", len, size);
	Q_strncpyz (dest, bigbuffer, size);
}

/*
=====================================================================

  INFO STRINGS

=====================================================================
*/

/*
===============
Info_ValueForKey

Searches the string for the given
key and returns the associated value, or an empty string.
===============
*/
const char *Info_ValueForKey (const char *s, const char *key)
{
	char	pkey[512];
	static	char value[2][512];	// use two buffers so compares
								// work without stomping on each other
	static	int	valueindex = 0;
	char	*o;

	if ( !s || !key ) {
		return "";
	}

	if ( strlen( s ) >= MAX_INFO_STRING ) {
		Com_Error( ERR_DROP, "Info_ValueForKey: oversize infostring" );
	}

	valueindex ^= 1;
	if (*s == '\\')
		s++;
	while (1)
	{
		o = pkey;
		while (*s != '\\')
		{
			if (!*s)
				return "";
			*o++ = *s++;
		}
		*o = 0;
		s++;

		o = value[valueindex];

		while (*s != '\\' && *s)
		{
			if (!*s)
				return "";
			*o++ = *s++;
		}
		*o = 0;

		if (!strcmp (key, pkey) )
			return value[valueindex];

		if (!*s)
			return "";
		s++;
	}
}

void Info_RemoveKey (char *s, const char *key)
{
	char	*start;
	char	pkey[512];
	char	value[512];
	char	*o;

	if ( strlen( s ) >= MAX_INFO_STRING ) {
		Com_Error( ERR_DROP, "Info_RemoveKey: oversize infostring" );
	}

	if (strstr (key, "\\"))
	{
		Com_WPrintf ("Can't use a key with a \\\n");
		return;
	}

	while (1)
	{
		start = s;
		if (*s == '\\')
			s++;
		o = pkey;
		while (*s != '\\')
		{
			if (!*s)
				return;
			*o++ = *s++;
		}
		*o = 0;
		s++;

		o = value;
		while (*s != '\\' && *s)
		{
			if (!*s)
				return;
			*o++ = *s++;
		}
		*o = 0;

		if (!strcmp (key, pkey) )
		{
			memmove (start, s, strlen( s ) + 1);	// remove this part (overlapping buffers)
			return;
		}

		if (!*s)
			return;
	}

}

void Info_SetValueForKey( char *s, const char *key, const char *value ) {
	char	newi[MAX_INFO_STRING];

	if ( strlen( s ) >= MAX_INFO_STRING ) {
		Com_Error( ERR_DROP, "Info_SetValueForKey: oversize infostring" );
	}

	if (strchr (key, '\\') || strchr (value, '\\'))
	{
		Com_WPrintf ("Can't use keys or values with a \\\n");
		return;
	}

	if (strchr (key, ';') || strchr (value, ';'))
	{
		Com_WPrintf ("Can't use keys or values with a semicolon\n");
		return;
	}

	if (strchr (key, '\"') || strchr (value, '\"'))
	{
		Com_WPrintf ("Can't use keys or values with a \"\n");
		return;
	}

	Info_RemoveKey (s, key);
	if (!value || !strlen(value))
		return;

	Com_sprintf (newi, sizeof(newi), "\\%s\\%s", key, value);

	if (strlen(newi) + strlen(s) > MAX_INFO_STRING)
	{
		Com_WPrintf ("Info string length exceeded\n");
		return;
	}

	Q_strcat (s, MAX_INFO_STRING, newi);
}
