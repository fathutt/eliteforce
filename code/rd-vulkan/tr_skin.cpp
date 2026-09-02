/*
===========================================================================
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


#include "tr_local.h"

#include <map>
#include <string>
#include "tr_skin_parse.h"

/*
============================================================================

SKINS

============================================================================
*/

static char *CommaParse( char **data_p );
//can't be dec'd here since we need it for non-dedicated builds now as well.

/*
===============
RE_RegisterSkin

===============
*/

bool gServerSkinHack = false;


shader_t *R_FindServerShader( const char *name, const int *lightmapIndex, const byte *styles, qboolean mipRawImage );

static char *CommaParse( char **data_p );
/*
===============
RE_SplitSkins
input = skinname, possibly being a macro for three skins
return= true if three part skins found
output= qualified names to three skins if return is true, undefined if false
===============
*/
bool RE_SplitSkins(const char *INname, char *skinhead, char *skintorso, char *skinlower)
{	//INname= "models/players/jedi_tf/|head01_skin1|torso01|lower01";
	//
	// THREE OUTPUT BUFFERS AND NOT ONE SIZE, and the output is LONGER than the
	// input it was measured against: base + part + ".skin". The shipped form
	// copied the input into a MAX_QPATH local with strcpy and then built each
	// destination with strcpy and strcat. Measured under asan:
	// stack-buffer-overflow, WRITE of size 6.
	//
	// Every caller passes char[MAX_QPATH], which is why the size is written
	// here rather than taken - changing the signature would touch the game
	// modules as well, and the three arrays are the whole of the evidence.
	return JKX_SplitSkins( INname, skinhead, skintorso, skinlower, MAX_QPATH ) != 0;
}

// given a name, go get the skin we want and return
qhandle_t RE_RegisterIndividualSkin( const char *name , qhandle_t hSkin)
{
	skin_t			*skin;
	skinSurface_t	*surf;
	char			*text, *text_p;
	char			*token;
	char			surfName[MAX_QPATH];

	// load and parse the skin file
	FS_ReadFile( name, (void **)&text );
	if ( !text ) {
#ifndef FINAL_BUILD
		CL_RefPrintf( PRINT_WARNING, "WARNING: RE_RegisterSkin( '%s' ) failed to load!\n", name );
#endif
		return 0;
	}

	assert (tr.skins[hSkin]);	//should already be setup, but might be an 3part append

	skin = tr.skins[hSkin];

	text_p = text;
	while ( text_p && *text_p ) {
		// get surface name
		token = CommaParse( &text_p );
		Q_strncpyz( surfName, token, sizeof( surfName ) );

		if ( !token[0] ) {
			break;
		}
		// lowercase the surface name so skin compares are faster
		Q_strlwr( surfName );

		if ( *text_p == ',' ) {
			text_p++;
		}

		if ( !strncmp( token, "tag_", 4 ) ) {	//these aren't in there, but just in case you load an id style one...
			continue;
		}

		// parse the shader name
		token = CommaParse( &text_p );

		// A NAME SHORTER THAN THE SUFFIX USED TO INDEX FOUR THOUSAND MILLION
		// MILLION BYTES IN. strlen is size_t; measured under ubsan on a
		// one-character surface name, "index 18446744073709551613 out of
		// bounds for type 'char [64]'". The token comes out of a .skin file in
		// a pk3. See tr_skin_parse.h.
		if ( JKX_SkinHasSuffix( surfName, "_off" ) )
		{
			if ( !strcmp( token ,"*off" ) )
			{
				continue;	//don't need these double offs
			}
			JKX_SkinStripSuffix( surfName, "_off" );	//remove the "_off"
		}
		if ( (unsigned)skin->numSurfaces >= ARRAY_LEN( skin->surfaces ) )
		{
			assert( ARRAY_LEN( skin->surfaces ) > (unsigned)skin->numSurfaces );
			CL_RefPrintf(PRINT_WARNING, "WARNING: RE_RegisterSkin( '%s' ) more than %u surfaces!\n", name, (unsigned int )ARRAY_LEN( skin->surfaces ) );
			break;
		}
		surf = (skinSurface_t *) R_Hunk_Alloc( sizeof( *skin->surfaces[0] ), h_low );
		skin->surfaces[skin->numSurfaces] = (skinSurface_t *)surf;

		Q_strncpyz( surf->name, surfName, sizeof( surf->name ) );

		if (gServerSkinHack)	surf->shader = R_FindServerShader( token, lightmapsNone, stylesDefault, qtrue );
		else					surf->shader = R_FindShader( token, lightmapsNone, stylesDefault, qtrue );
		skin->numSurfaces++;
	}

	FS_FreeFile( text );


	// never let a skin have 0 shaders
	if ( skin->numSurfaces == 0 ) {
		return 0;		// use default skin
	}

	return hSkin;
}

// A skin is registered through a wrapper for the same reason a model is: the
// function below has eight ways out of it, and the measurement wants the count
// of pictures decoded between the first line and whichever one it leaves by.
static qhandle_t RE_RegisterSkin_Actual( const char *name );

qhandle_t RE_RegisterSkin( const char *name ) {
	qhandle_t	h;

	R_RegisterBatchEnter( JKX_REG_SKIN );
	h = RE_RegisterSkin_Actual( name );
	R_RegisterBatchLeave();

	return h;
}

static qhandle_t RE_RegisterSkin_Actual( const char *name ) {
	qhandle_t	hSkin;
	skin_t		*skin;

	if ( !name || !name[0] ) {
		CL_RefPrintf(PRINT_WARNING, "Empty name passed to RE_RegisterSkin\n" );
		return 0;
	}

	if ( strlen( name ) >= MAX_QPATH ) {
		CL_RefPrintf(PRINT_WARNING, "Skin name exceeds MAX_QPATH\n" );
		return 0;
	}

	// see if the skin is already loaded
	for ( hSkin = 1; hSkin < tr.numSkins ; hSkin++ ) {
		skin = tr.skins[hSkin];
		if ( !Q_stricmp( skin->name, name ) ) {
			if( skin->numSurfaces == 0 ) {
				return 0;		// default skin
			}
			return hSkin;
		}
	}

	// allocate a new skin
	if ( tr.numSkins == MAX_SKINS ) {
		CL_RefPrintf(PRINT_WARNING, "WARNING: RE_RegisterSkin( '%s' ) MAX_SKINS hit\n", name );
		return 0;
	}
	const qhandle_t allocated = hSkin;

	tr.numSkins++;
	skin = (struct skin_s *)R_Hunk_Alloc( sizeof( skin_t ), h_low );
	tr.skins[hSkin] = skin;
	Q_strncpyz( skin->name, name, sizeof( skin->name ) );
	skin->numSurfaces = 0;

	// If not a .skin file, load as a single shader
	// The same writing again, on the name the caller asked for.
	if ( !JKX_SkinHasSuffix( name, ".skin" ) ) {
/*		skin->numSurfaces = 1;
		skin->surfaces[0] = (skinSurface_t *)R_Hunk_Alloc( sizeof(skin->surfaces[0]), h_low );
		skin->surfaces[0]->shader = R_FindShader( name, lightmapsNone, stylesDefault, qtrue );
		return hSkin;
*/
	}

	char skinhead[MAX_QPATH]={0};
	char skintorso[MAX_QPATH]={0};
	char skinlower[MAX_QPATH]={0};
	const qboolean threePart = RE_SplitSkins(name, (char*)&skinhead, (char*)&skintorso, (char*)&skinlower ) ? qtrue : qfalse;
	if ( threePart )
	{//three part
		hSkin = RE_RegisterIndividualSkin(skinhead, hSkin);
		if (hSkin && strcmp(skinhead, skintorso))
		{
			hSkin = RE_RegisterIndividualSkin(skintorso, hSkin);
		}

		if (hSkin && strcmp(skinhead, skinlower) && strcmp(skintorso, skinlower))
		{
			hSkin = RE_RegisterIndividualSkin(skinlower, hSkin);
		}
	}
	else
	{//single skin
		hSkin = RE_RegisterIndividualSkin(name, hSkin);
	}

	// A skin that did not register, said out loud, with the name of the file.
	//
	// This used to be silent, and the silence cost a round trip through the
	// person playing: a character came up in black and white, and the only way
	// to find out which file had not arrived was to reason about it from a
	// screenshot. A skin failing is a fact the engine already has.
	//
	// Not a warning colour and not fatal, because it happens legitimately - the
	// gamecode asks for a three-part skin first and falls back when there is
	// none, so a miss here is often the question being asked rather than an
	// answer being wrong.
	// A skin that did not register gives its number back.
	//
	// This is the root of the character-skin problem, and it took a broken
	// build on someone's machine to find. The gamecode stores the CONFIGSTRING
	// INDEX of a skin's name in mCustomSkin and the renderer resolves
	// mCustomSkin as a HANDLE. Two numbering spaces for one thing, and
	// characters have textures for exactly as long as the two agree - which
	// they do, because the server creates configstring i and the client then
	// registers the same names in the same order, so handle i is the same skin.
	//
	// They stop agreeing the moment one registration fails, because the number
	// was taken above, before the file was read. From that point every later
	// skin is off by one, and a character is drawn with the skin belonging to
	// somebody else or with none at all. That is twenty years of a coincidence
	// holding, and one missing file ending it for everything registered
	// afterwards.
	//
	// So the failed slot is released rather than kept. The two spaces walk in
	// step again, the entry cannot be matched by name because the next
	// registration overwrites the slot, and a second request for the same
	// missing file costs one more FS_ReadFile that returns nothing.
	//
	// This is not the whole fix - two numbering spaces for one thing is still
	// two - but it removes the way they come apart in practice, and it is a
	// change the bench can see: JKX_SMOKE_SKINFALL makes a registration fail on
	// purpose, which is exactly the input that used to desynchronise them.
	if ( !hSkin && tr.numSkins == allocated + 1 ) {
		tr.skins[allocated]->name[0] = '\0';
		tr.numSkins = allocated;
	}

	//
	// The first version of this printed at PRINT_DEVELOPER, which means it
	// printed for nobody. It was added precisely so that a person playing could
	// send back a log instead of a screenshot, and then it did not appear in
	// their log. A diagnostic behind a switch that the person hitting the bug
	// does not know to turn on is not a diagnostic.
	//
	// So it prints. The legitimate miss - the gamecode asking for a three-part
	// skin before falling back - is the one case suppressed, because that one is
	// the question being asked rather than an answer being wrong.
	//
	// THE CONSEQUENCE IS NOT CLAIMED HERE ANY MORE, and that is a correction.
	// This used to end "a model wearing it has no textures of its own to fall
	// back on", which is true of a ghoul2 model - every surface in a .glm
	// carries an empty shader name - and FALSE of an md3, whose surfaces carry
	// their own. The renderer is handed a filename and cannot tell which is
	// asking. Measured on the retail hoth2: three of these, all
	// models/players/mouse/lower_*.skin, and the mouse droid is an md3 with one
	// part and no skin files at all - the gamecode's own comment says a miss
	// there is expected. So the line states the fact and stops. The consequence
	// is stated where it is known: G_SetG2PlayerModel and G_SetSkin say who has
	// no skin once their own fallback has failed.
	if ( !hSkin && !threePart ) {
		CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "RE_RegisterSkin: %s did not "
			"register\n", name );
	}

	return(hSkin);
}



/*
==================
CommaParse

This is unfortunate, but the skin files aren't
compatible with our normal parsing rules.
==================
*/
static char *CommaParse( char **data_p ) {
	int c = 0, len;
	char *data;
	static	char	com_token[MAX_TOKEN_CHARS];

	data = *data_p;
	len = 0;
	com_token[0] = 0;

	// make sure incoming data is valid
	if ( !data ) {
		*data_p = NULL;
		return com_token;
	}

	while ( 1 ) {
		// skip whitespace
		while( (c = *(const unsigned char* /*eurofix*/)data) <= ' ') {
			if( !c ) {
				break;
			}
			data++;
		}


		c = *data;

		// skip double slash comments
		if ( c == '/' && data[1] == '/' )
		{
			while (*data && *data != '\n')
				data++;
		}
		// skip /* */ comments
		else if ( c=='/' && data[1] == '*' )
		{
			while ( *data && ( *data != '*' || data[1] != '/' ) )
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

	if ( c == 0 ) {
		return com_token;   // already empty; a literal is not char * under /Zc:strictStrings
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
			if (len < MAX_TOKEN_CHARS - 1)
			{
				com_token[len] = c;
				len++;
			}
		}
	}

	// parse a regular word
	do
	{
		if (len < MAX_TOKEN_CHARS - 1)
		{
			com_token[len] = c;
			len++;
		}
		data++;
		c = *data;
	} while (c>32 && c != ',' );

	com_token[len] = 0;

	*data_p = ( char * ) data;
	return com_token;
}

/*
===============
RE_RegisterServerSkin

Mangled version of the above function to load .skin files on the server.
===============
*/
qhandle_t RE_RegisterServerSkin( const char *name ) {
	qhandle_t r;

	// Whether the client has already started loading its own assets, which
	// multiplayer answers by asking whether the hunk mark has been made. Single-
	// player has no server renderer to register skins for - this function is not
	// in its export table at all - so the question does not arise.

	gServerSkinHack = true;
	r = RE_RegisterSkin(name);
	gServerSkinHack = false;

	return r;
}

/*
===============
R_InitSkins
===============
*/
void	R_InitSkins( void ) {
	skin_t		*skin;

	tr.numSkins = 1;

	// make the default skin have all default shaders
	skin = tr.skins[0] = (struct skin_s *)R_Hunk_Alloc( sizeof( skin_t ), h_low );
	Q_strncpyz( skin->name, "<default skin>", sizeof( skin->name )  );
	skin->numSurfaces = 1;
	skin->surfaces[0] = (skinSurface_t *)R_Hunk_Alloc( sizeof( skinSurface_t ), h_low );
	skin->surfaces[0]->shader = tr.defaultShader;
}

/*
===============
R_GetSkinByHandle
===============
*/
skin_t	*R_GetSkinByHandle( qhandle_t hSkin ) {
	if ( hSkin < 1 || hSkin >= tr.numSkins ) {
		return tr.skins[0];
	}
	return tr.skins[ hSkin ];
}

/*
===============
What Ghoul2 asks the skin registry

One place in Ghoul2 walks a skin to find the surfaces whose shader is the "*off"
marker, and it used to do that by reaching through skin_t and shader_t. Those are
the renderer's, and they were the last two of its types Ghoul2 could see. Three
questions instead, answered here. See ghoul2/g2_local.h.
===============
*/

int R_GetSkinSurfaceCount( qhandle_t hSkin ) {
	const skin_t *skin = R_GetSkinByHandle( hSkin );

	return skin ? skin->numSurfaces : 0;
}

const char *R_GetSkinSurfaceName( qhandle_t hSkin, int index ) {
	const skin_t *skin = R_GetSkinByHandle( hSkin );

	if ( !skin || index < 0 || index >= skin->numSurfaces ) {
		return "";
	}

	return skin->surfaces[index]->name;
}

// The marker a skin uses to say "this surface is not drawn". It is the shader's
// name and not the surface's, which the comment at the only caller has been
// asking about since 2003; the answer is that it is the skin file's spelling and
// changing it would change what existing skins mean.
qboolean R_IsSkinSurfaceOff( qhandle_t hSkin, int index ) {
	const skin_t *skin = R_GetSkinByHandle( hSkin );

	if ( !skin || index < 0 || index >= skin->numSurfaces ) {
		return qfalse;
	}

	const shader_t *shader = (const shader_t *)skin->surfaces[index]->shader;

	return ( shader && !strcmp( shader->name, "*off" ) ) ? qtrue : qfalse;
}

/*
===============
R_SkinList_f
===============
*/
void	R_SkinList_f( void ) {
	int			i, j;
	skin_t		*skin;

	CL_RefPrintf( PRINT_ALL,  "------------------\n");

	for ( i = 0 ; i < tr.numSkins ; i++ ) {
		skin = tr.skins[i];

		CL_RefPrintf( PRINT_ALL, "%3i:%s\n", i, skin->name );
		for ( j = 0 ; j < skin->numSurfaces ; j++ ) {
			CL_RefPrintf( PRINT_ALL, "       %s = %s\n",
				skin->surfaces[j]->name, ((shader_t* )skin->surfaces[j]->shader)->name );
		}
	}
	CL_RefPrintf( PRINT_ALL,  "------------------\n");
}

/*
=================
RE_GetAnimationCFG

animation.cfg says which frame ranges are which animation, and both the server
and the UI ask the renderer for it - because the renderer is what caches models,
and a cached model with a re-read cfg is a model whose frame numbers no longer
mean what its skeleton does.

Cached for the same reason, and dropped with the model cache in
CModelCacheManager::DeleteAll for the same reason.
=================
*/
typedef std::map<std::string, char *> AnimationCFGs_t;
static AnimationCFGs_t AnimationCFGs;

int RE_GetAnimationCFG( const char *psCFGFilename, char *psDest, int iDestSize )
{
	char *psText = NULL;

	AnimationCFGs_t::iterator it = AnimationCFGs.find( psCFGFilename );
	if ( it != AnimationCFGs.end() )
	{
		psText = (*it).second;
	}
	else
	{
		fileHandle_t f;
		int iLen = FS_FOpenFileRead( psCFGFilename, &f, qfalse );
		if ( iLen <= 0 )
		{
			return 0;
		}

		psText = (char *)R_Malloc( iLen + 1, TAG_ANIMATION_CFG, qfalse );

		FS_Read( psText, iLen, f );
		psText[iLen] = '\0';
		FS_FCloseFile( f );

		AnimationCFGs[psCFGFilename] = psText;
	}

	if ( psDest )
	{
		Q_strncpyz( psDest, psText, iDestSize );
	}

	return strlen( psText );
}

void RE_AnimationCFGs_DeleteAll( void )
{
	for ( AnimationCFGs_t::iterator it = AnimationCFGs.begin(); it != AnimationCFGs.end(); ++it )
	{
		R_Free( (*it).second );
	}
	AnimationCFGs.clear();
}
