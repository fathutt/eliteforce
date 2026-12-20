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

//NPC_stats.cpp
#include "sim/dfscript_tables.h"
#include "sim/npc_parm_parser.h"
#include "sim/b_local.h"
#include "sim/b_public.h"
#include "sim/anims.h"
#include "sim/g_anims.h"
#include "sim/g_game_hooks.h"
#include "sim/wp_saber.h"
#include "sim/g_vehicles.h"
#include "cgame/cg_local.h"

#include "core/anim_model_dir.h"

#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

extern void WP_RemoveSaber( gentity_t *ent, int saberNum );
extern qboolean NPCsPrecached;
extern vec3_t playerMins;
extern vec3_t playerMaxs;
extern stringID_table_t WPTable[];

#define		MAX_MODELS_PER_LEVEL	60

std::string	modelsAlreadyDone[MAX_MODELS_PER_LEVEL];
static char	s_npcPrecacheLastSaid[MAX_QPATH] = { 0 };

void NPC_ResetStatsState( void )
{
	for ( int i = 0; i < MAX_MODELS_PER_LEVEL; i++ )
	{
		modelsAlreadyDone[i].clear();
	}
	s_npcPrecacheLastSaid[0] = '\0';
}


stringID_table_t animEventTypeTable[] =
{
	ENUM2STRING(AEV_SOUND),			//# animID AEV_SOUND framenum soundpath randomlow randomhi chancetoplay
	ENUM2STRING(AEV_FOOTSTEP),		//# animID AEV_FOOTSTEP framenum footstepType
	ENUM2STRING(AEV_EFFECT),		//# animID AEV_EFFECT framenum effectpath boltName
	ENUM2STRING(AEV_FIRE),			//# animID AEV_FIRE framenum altfire chancetofire
	ENUM2STRING(AEV_MOVE),			//# animID AEV_MOVE framenum forwardpush rightpush uppush
	ENUM2STRING(AEV_SOUNDCHAN),		//# animID AEV_SOUNDCHAN framenum CHANNEL soundpath randomlow randomhi chancetoplay
	ENUM2STRING(AEV_SABER_SWING),	//# animID AEV_SABER_SWING framenum CHANNEL randomlow randomhi chancetoplay
	ENUM2STRING(AEV_SABER_SPIN),	//# animID AEV_SABER_SPIN framenum CHANNEL chancetoplay
	//must be terminated
	{ nullptr,-1 }
};

stringID_table_t footstepTypeTable[] =
{
	ENUM2STRING(FOOTSTEP_R),
	ENUM2STRING(FOOTSTEP_L),
	ENUM2STRING(FOOTSTEP_HEAVY_R),
	ENUM2STRING(FOOTSTEP_HEAVY_L),
	//must be terminated
	{ nullptr,-1 }
};

// FPTable moved to src/game/common/game/nametables.cpp at ARC-86; TeamTable and
// ClassTable followed it at ARC-87, and both are declared in shared teams.h.
extern stringID_table_t FPTable[];

/*
NPC_ReactionTime
*/
//FIXME use grandom in here
int64_t NPC_ReactionTime ( void )
{
	return DF3_MsToUs( 200 * ( 6 - NPCInfo->stats.reactions ) );
}

// FMT-16: Direct .dfscript NPC template catalog (replaces NPCParms[512KB] and dfscript_parms).
static df3::tables::TemplateCatalog s_npcCatalog;

static bool NPC_ParseIntValue( const char *s, int &out )
{
	if ( !s || !s[0] ) {
		return false;
	}
	char *end = nullptr;
	const long v = std::strtol( s, &end, 10 );
	if ( end == s ) {
		return false;
	}
	out = static_cast<int>( v );
	return true;
}

static bool NPC_ParseFloatValue( const char *s, float &out )
{
	if ( !s || !s[0] ) {
		return false;
	}
	char *end = nullptr;
	const float v = std::strtof( s, &end );
	if ( end == s ) {
		return false;
	}
	out = v;
	return true;
}

static team_t NPC_SanitizeTeam( const char *npcName, const char *fieldName, const char *value )
{
	const int id = GetIDForString( TeamTable, value );
	if ( !df3::tables::IsValidTeamId( id, TEAM_NUM_TEAMS ) ) {
		Com_Printf( S_COLOR_YELLOW "WARNING: NPC %s: unknown %s \"%s\", using TEAM_FREE\n",
			npcName ? npcName : "", fieldName, value ? value : "" );
		return TEAM_FREE;
	}
	return static_cast<team_t>( id );
}

/*
static rank_t TranslateRankName( const char *name )

  Should be used to determine pip bolt-ons
*/
static rank_t TranslateRankName( const char *name )
{
	if ( !Q_stricmp( name, "civilian" ) )
	{
		return RANK_CIVILIAN;
	}

	if ( !Q_stricmp( name, "crewman" ) )
	{
		return RANK_CREWMAN;
	}

	if ( !Q_stricmp( name, "ensign" ) )
	{
		return RANK_ENSIGN;
	}

	if ( !Q_stricmp( name, "ltjg" ) )
	{
		return RANK_LT_JG;
	}

	if ( !Q_stricmp( name, "lt" ) )
	{
		return RANK_LT;
	}

	if ( !Q_stricmp( name, "ltcomm" ) )
	{
		return RANK_LT_COMM;
	}

	if ( !Q_stricmp( name, "commander" ) )
	{
		return RANK_COMMANDER;
	}

	if ( !Q_stricmp( name, "captain" ) )
	{
		return RANK_CAPTAIN;
	}

	return RANK_CIVILIAN;
}

saber_colors_t TranslateSaberColor( const char *name )
{
	if ( !Q_stricmp( name, "red" ) )
	{
		return SABER_RED;
	}
	if ( !Q_stricmp( name, "orange" ) )
	{
		return SABER_ORANGE;
	}
	if ( !Q_stricmp( name, "yellow" ) )
	{
		return SABER_YELLOW;
	}
	if ( !Q_stricmp( name, "green" ) )
	{
		return SABER_GREEN;
	}
	if ( !Q_stricmp( name, "blue" ) )
	{
		return SABER_BLUE;
	}
	if ( !Q_stricmp( name, "purple" ) )
	{
		return SABER_PURPLE;
	}
	if ( !Q_stricmp( name, "random" ) )
	{
		return ((saber_colors_t)(Q_irand( SABER_ORANGE, SABER_PURPLE )));
	}
	return SABER_BLUE;
}

/* static int MethodNameToNumber( const char *name ) {
	if ( !Q_stricmp( name, "EXPONENTIAL" ) ) {
		return METHOD_EXPONENTIAL;
	}
	if ( !Q_stricmp( name, "LINEAR" ) ) {
		return METHOD_LINEAR;
	}
	if ( !Q_stricmp( name, "LOGRITHMIC" ) ) {
		return METHOD_LOGRITHMIC;
	}
	if ( !Q_stricmp( name, "ALWAYS" ) ) {
		return METHOD_ALWAYS;
	}
	if ( !Q_stricmp( name, "NEVER" ) ) {
		return METHOD_NEVER;
	}
	return -1;
}

static int ItemNameToNumber( const char *name, int itemType ) {
//	int		n;

	for ( n = 0; n < bg_numItems; n++ ) {
		if ( bg_itemlist[n].type != itemType ) {
			continue;
		}
		if ( Q_stricmp( bg_itemlist[n].classname, name ) == 0 ) {
			return bg_itemlist[n].tag;
		}
	}
	return -1;
}
*/

static int MoveTypeNameToEnum( const char *name )
{
	if(!Q_stricmp("runjump", name))
	{
		return MT_RUNJUMP;
	}
	else if(!Q_stricmp("walk", name))
	{
		return MT_WALK;
	}
	else if(!Q_stricmp("flyswim", name))
	{
		return MT_FLYSWIM;
	}
	else if(!Q_stricmp("static", name))
	{
		return MT_STATIC;
	}

	return MT_STATIC;
}

extern void CG_RegisterClientRenderInfo(clientInfo_t *ci, renderInfo_t *ri);
extern void CG_RegisterClientModels (int entityNum);
extern void CG_RegisterNPCCustomSounds( clientInfo_t *ci );

//#define CONVENIENT_ANIMATION_FILE_DEBUG_THING

#ifdef CONVENIENT_ANIMATION_FILE_DEBUG_THING
void SpewDebugStuffToFile(animation_t *bgGlobalAnimations)
{
	char BGPAFtext[40000];
	fileHandle_t f;
	int i = 0;

	gi.FS_FOpenFile("file_of_debug_stuff_SP.txt", &f, FS_WRITE);

	if (!f)
	{
		return;
	}

	BGPAFtext[0] = 0;

	while (i < MAX_ANIMATIONS)
	{
		Q_strcat(BGPAFtext, va("%i %i\n", i, bgGlobalAnimations[i].frameLerp));
		i++;
	}

	gi.FS_Write(BGPAFtext, strlen(BGPAFtext), f);
	gi.FS_FCloseFile(f);
}
#endif

int CG_CheckAnimFrameForEventType( animevent_t *animEvents, int keyFrame, animEventType_t eventType, unsigned short modelIndex )
{
	for ( int i = 0; i < MAX_ANIM_EVENTS; i++ )
	{
		if ( animEvents[i].keyFrame == keyFrame )
		{//there is an animevent on this frame already
			if ( animEvents[i].eventType == eventType )
			{//and it is of the same type
				if ( animEvents[i].modelOnly == modelIndex )
				{//and it is for the same model
					return i;
				}
			}
		}
	}
	//nope
	return -1;
}

/*
======================
ParseAnimationEvtBlock
======================
*/
static void ParseAnimationEvtBlock(int glaIndex, unsigned short modelIndex, const char* aeb_filename, animevent_t *animEvents, animation_t *animations, int &lastAnimEvent, const char **text_p, bool bIsFrameSkipped)
{
	const char		*token;
	int				num, n, animNum, keyFrame, lowestVal, highestVal, curAnimEvent = 0;
	animEventType_t	eventType;
	char			stringData[MAX_QPATH];

	// get past starting bracket
	while(1)
	{
		token = COM_Parse( text_p );
		if ( !Q_stricmp( token, "{" ) )
		{
			break;
		}
	}

	//NOTE: instead of a blind increment, increase the index
	//			this way if we have an event on an anim that already
	//			has an event of that type, it stomps it

	// read information for each frame
	while ( 1 )
	{
		// Get base frame of sequence
		token = COM_Parse( text_p );
		if ( !token || !token[0])
		{
			break;
		}

		if ( !Q_stricmp( token, "}" ) )		// At end of block
		{
			break;
		}

		//Compare to same table as animations used
		//	so we don't have to use actual numbers for animation first frames,
		//	just need offsets.
		//This way when animation numbers change, this table won't have to be updated,
		//	at least not much.
		animNum = GetIDForString(DF3_ANIM_TABLE, token);
		if(animNum == -1)
		{//Unrecognized ANIM ENUM name,
			Com_Printf(S_COLOR_YELLOW"WARNING: Unknown ANIM %s in file %s\n", token, aeb_filename );
			//skip this entry
			SkipRestOfLine( text_p );
			continue;
		}

		if ( animations[animNum].numFrames == 0 )
		{//we don't use this anim
#ifndef FINAL_BUILD
			Com_Printf(S_COLOR_YELLOW"WARNING: %s: anim %s not used by this model\n", aeb_filename, token);
#endif
			//skip this entry
			SkipRestOfLine( text_p );
			continue;
		}

		token = COM_Parse( text_p );
		eventType = (animEventType_t)GetIDForString(animEventTypeTable, token);
		if ( eventType == AEV_NONE || eventType == (animEventType_t)-1 )
		{//Unrecognized ANIM EVENT TYPE
			Com_Printf(S_COLOR_RED"ERROR: Unknown EVENT %s in animEvent file %s\n", token, aeb_filename );
			continue;
		}

		// Get offset to frame within sequence
		token = COM_Parse( text_p );
		if ( !token )
		{
			break;
		}

		keyFrame = atoi( token );
		if ( bIsFrameSkipped &&
			(animations[animNum].numFrames>2) // important, else frame 1 gets divided down and becomes frame 0. Carcass & Assimilate also work this way
			)
		{
			keyFrame /= 2;	// if we ever use any other value in frame-skipping we'll have to figure out some way of reading it, since it's not stored anywhere
		}
		if(keyFrame >= animations[animNum].numFrames)
		{
			Com_Printf(S_COLOR_YELLOW"WARNING: Event out of range on %s in %s\n", GetStringForID(DF3_ANIM_TABLE,animNum), aeb_filename );
			assert(keyFrame < animations[animNum].numFrames);
			keyFrame = animations[animNum].numFrames-1;	//clamp it
		}

		//set our start frame
		keyFrame += animations[animNum].firstFrame;

		//see if this frame already has an event of this type on it, if so, overwrite it
		curAnimEvent = CG_CheckAnimFrameForEventType( animEvents, keyFrame, eventType, modelIndex );
		if ( curAnimEvent == -1 )
		{//this anim frame doesn't already have an event of this type on it
			if ( lastAnimEvent >= MAX_ANIM_EVENTS )
			{
				G_Error( "ParseAnimationEvtBlock: more than %d anim events in %s", MAX_ANIM_EVENTS, aeb_filename );
			}
			curAnimEvent = lastAnimEvent;
		}

		//now that we know which event index we're going to plug the data into, start doing it
		animEvents[curAnimEvent].eventType = eventType;
		assert(keyFrame >= 0 && keyFrame < 65535);	//
		animEvents[curAnimEvent].keyFrame = keyFrame;
		animEvents[curAnimEvent].glaIndex = glaIndex;
		animEvents[curAnimEvent].modelOnly = modelIndex;
		int tempVal;

		//now read out the proper data based on the type
		switch ( animEvents[curAnimEvent].eventType )
		{
		case AEV_SOUNDCHAN:		//# animID AEV_SOUNDCHAN framenum CHANNEL soundpath randomlow randomhi chancetoplay
			token = COM_Parse( text_p );
			if ( !token )
			{
				break;
			}
			if ( Q_stricmp( token, "CHAN_VOICE_ATTEN" ) == 0 )
			{
				animEvents[curAnimEvent].eventData[AED_SOUNDCHANNEL] = CHAN_VOICE_ATTEN;
			}
			else if ( Q_stricmp( token, "CHAN_VOICE_GLOBAL" ) == 0 )
			{
				animEvents[curAnimEvent].eventData[AED_SOUNDCHANNEL] = CHAN_VOICE_GLOBAL;
			}
			else if ( Q_stricmp( token, "CHAN_ANNOUNCER" ) == 0 )
			{
				animEvents[curAnimEvent].eventData[AED_SOUNDCHANNEL] = CHAN_ANNOUNCER;
			}
			else if ( Q_stricmp( token, "CHAN_BODY" ) == 0 )
			{
				animEvents[curAnimEvent].eventData[AED_SOUNDCHANNEL] = CHAN_BODY;
			}
			else if ( Q_stricmp( token, "CHAN_WEAPON" ) == 0 )
			{
				animEvents[curAnimEvent].eventData[AED_SOUNDCHANNEL] = CHAN_WEAPON;
			}
			else if ( Q_stricmp( token, "CHAN_VOICE" ) == 0 )
			{
				animEvents[curAnimEvent].eventData[AED_SOUNDCHANNEL] = CHAN_VOICE;
			}
			else
			{
				animEvents[curAnimEvent].eventData[AED_SOUNDCHANNEL] = CHAN_AUTO;
			}
			[[fallthrough]];
		case AEV_SOUND:			//# animID AEV_SOUND framenum soundpath randomlow randomhi chancetoplay
			//get soundstring
			token = COM_Parse( text_p );
			if ( !token )
			{
				break;
			}
			Q_strncpyz(stringData, token);
			//get lowest value
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			lowestVal = atoi( token );
			//get highest value
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			highestVal = atoi( token );
			//Now precache all the sounds
			//NOTE: If we can be assured sequential handles, we can store the first sound index and count
			//		unfortunately, if these sounds were previously registered, we cannot be guaranteed sequential indices.  Thus an array
			if(lowestVal && highestVal)
			{
				assert(highestVal - lowestVal < MAX_RANDOM_ANIM_SOUNDS);
				for ( n = lowestVal, num = AED_SOUNDINDEX_START; n <= highestVal && num <= AED_SOUNDINDEX_END; n++, num++ )
				{
					animEvents[curAnimEvent].eventData[num] = G_SoundIndex( va( stringData, n ) );//cgi_S_RegisterSound
				}
				animEvents[curAnimEvent].eventData[AED_SOUND_NUMRANDOMSNDS] = num - 1;
			}
			else
			{
				animEvents[curAnimEvent].eventData[AED_SOUNDINDEX_START] = G_SoundIndex( stringData );//cgi_S_RegisterSound
				animEvents[curAnimEvent].eventData[AED_SOUND_NUMRANDOMSNDS] = 0;
			}
			//get probability
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			animEvents[curAnimEvent].eventData[AED_SOUND_PROBABILITY] = atoi( token );

			//last part - cheat and check and see if it's a special overridable saber sound we know of...
			if ( !Q_stricmpn( "sound/weapons/saber/saberhup", stringData, 28 ) )
			{//a saber swing
				animEvents[curAnimEvent].eventType = AEV_SABER_SWING;
				animEvents[curAnimEvent].eventData[AED_SABER_SWING_SABERNUM] = 0;//since we don't know which one they meant if we're hacking this, always use first saber
				animEvents[curAnimEvent].eventData[AED_SABER_SWING_PROBABILITY] = animEvents[curAnimEvent].eventData[AED_SOUND_PROBABILITY];
				if ( lowestVal < 4 )
				{//fast swing
					animEvents[curAnimEvent].eventData[AED_SABER_SWING_TYPE] = SWING_FAST;
				}
				else if ( lowestVal < 7 )
				{//medium swing
					animEvents[curAnimEvent].eventData[AED_SABER_SWING_TYPE] = SWING_MEDIUM;
				}
				else
				{//strong swing
					animEvents[curAnimEvent].eventData[AED_SABER_SWING_TYPE] = SWING_STRONG;
				}
			}
			else if ( !Q_stricmpn( "sound/weapons/saber/saberspin", stringData, 29 ) )
			{//a saber spin
				animEvents[curAnimEvent].eventType = AEV_SABER_SPIN;
				animEvents[curAnimEvent].eventData[AED_SABER_SPIN_SABERNUM] = 0;//since we don't know which one they meant if we're hacking this, always use first saber
				animEvents[curAnimEvent].eventData[AED_SABER_SPIN_PROBABILITY] = animEvents[curAnimEvent].eventData[AED_SOUND_PROBABILITY];
				if ( stringData[29] == 'o' )
				{//saberspinoff
					animEvents[curAnimEvent].eventData[AED_SABER_SPIN_TYPE] = 0;
				}
				else if ( stringData[29] == '1' )
				{//saberspin1
					animEvents[curAnimEvent].eventData[AED_SABER_SPIN_TYPE] = 2;
				}
				else if ( stringData[29] == '2' )
				{//saberspin2
					animEvents[curAnimEvent].eventData[AED_SABER_SPIN_TYPE] = 3;
				}
				else if ( stringData[29] == '3' )
				{//saberspin3
					animEvents[curAnimEvent].eventData[AED_SABER_SPIN_TYPE] = 4;
				}
				else if ( stringData[29] == '%' )
				{//saberspin%d
					animEvents[curAnimEvent].eventData[AED_SABER_SPIN_TYPE] = 5;
				}
				else
				{//just plain saberspin
					animEvents[curAnimEvent].eventData[AED_SABER_SPIN_TYPE] = 1;
				}
			}
			break;
		case AEV_FOOTSTEP:		//# animID AEV_FOOTSTEP framenum footstepType
			//get footstep type
			token = COM_Parse( text_p );
			if ( !token )
			{
				break;
			}
			animEvents[curAnimEvent].eventData[AED_FOOTSTEP_TYPE] = GetIDForString(footstepTypeTable, token);
			//get probability
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			animEvents[curAnimEvent].eventData[AED_FOOTSTEP_PROBABILITY] = atoi( token );
			break;
		case AEV_EFFECT:		//# animID AEV_EFFECT framenum effectpath boltName
			//get effect index
			token = COM_Parse( text_p );
			if ( !token )
			{
				break;
			}
			if ( token[0] && Q_stricmp( "special", token ) == 0 )
			{//special hard-coded effects
				//let cgame know it's not a real effect
				animEvents[curAnimEvent].eventData[AED_EFFECTINDEX] = -1;
				//get the name of it
				token = COM_Parse( text_p );
				animEvents[curAnimEvent].stringData = G_NewString( token );
			}
			else
			{//regular effect
				tempVal = G_EffectIndex(token);
				assert(tempVal > -32767 && tempVal < 32767);
				animEvents[curAnimEvent].eventData[AED_EFFECTINDEX] = tempVal;
				//get bolt index
				token = COM_Parse( text_p );
				if ( !token )
				{
					break;
				}
				if ( Q_stricmp( "none", token ) != 0 && Q_stricmp( "NULL", token ) != 0 )
				{//actually are specifying a bolt to use
					animEvents[curAnimEvent].stringData = G_NewString( token );
				}
			}
			//NOTE: this string will later be used to add a bolt and store the index, as below:
			//animEvent->eventData[AED_BOLTINDEX] = gi.G2API_AddBolt( &cent->gent->ghoul2[cent->gent->playerModel], animEvent->stringData );
			//get probability
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			animEvents[curAnimEvent].eventData[AED_EFFECT_PROBABILITY] = atoi( token );
			break;
		case AEV_FIRE:			//# animID AEV_FIRE framenum altfire chancetofire
			//get altfire
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			animEvents[curAnimEvent].eventData[AED_FIRE_ALT] = atoi( token );
			//get probability
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			animEvents[curAnimEvent].eventData[AED_FIRE_PROBABILITY] = atoi( token );
			break;
		case AEV_MOVE:			//# animID AEV_MOVE framenum forwardpush rightpush uppush
			//get forward push
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			tempVal = atoi(token);
			assert(tempVal > -32767 && tempVal < 32767);
			animEvents[curAnimEvent].eventData[AED_MOVE_FWD] = tempVal;
			//get right push
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			tempVal = atoi(token);
			assert(tempVal > -32767 && tempVal < 32767);
			animEvents[curAnimEvent].eventData[AED_MOVE_RT] = tempVal;
			//get upwards push
			token = COM_Parse( text_p );
			if ( !token )
			{//WARNING!  BAD TABLE!
				break;
			}
			tempVal = atoi(token);
			assert(tempVal > -32767 && tempVal < 32767);
			animEvents[curAnimEvent].eventData[AED_MOVE_UP] = tempVal;
			break;
		default:				//unknown?
			SkipRestOfLine( text_p );
			continue;
			break;
		}

		if ( curAnimEvent == lastAnimEvent )
		{
			lastAnimEvent++;
		}
	}
}



// Parse Outcast animsounds.cfg UPPERSOUNDS/LOWERSOUNDS block directly into
// the unified animevent_t table (ARC-54).
static void ParseAnimationSndBlock(int glaIndex, unsigned short modelIndex, const char* asb_filename, animevent_t *animEvents, animation_t *animations, int &lastAnimEvent, const char **text_p)
{
	const char	*token;
	char		soundString[MAX_QPATH];
	int			lowestVal, highestVal, animNum, keyFrame, num, n, curAnimEvent;

	while ( 1 )
	{
		token = COM_Parse( text_p );
		if ( !token || !token[0] )
			return;
		if ( !Q_stricmp( token, "{" ) )
			break;
	}

	while ( 1 )
	{
		token = COM_Parse( text_p );
		if ( !token || !token[0] || !Q_stricmp( token, "}" ) )
			break;

		animNum = GetIDForString( DF3_ANIM_TABLE, token );
		if ( animNum == -1 )
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: Unknown ANIM %s in file %s\n", token, asb_filename );
			SkipRestOfLine( text_p );
			continue;
		}

		if ( animations[animNum].numFrames == 0 )
		{
			SkipRestOfLine( text_p );
			continue;
		}

		token = COM_Parse( text_p );
		if ( !token || !token[0] )
			break;
		keyFrame = atoi( token );
		if ( keyFrame >= animations[animNum].numFrames )
			keyFrame = animations[animNum].numFrames - 1;
		keyFrame += animations[animNum].firstFrame;

		token = COM_Parse( text_p );
		if ( !token || !token[0] )
			break;
		Q_strncpyz( soundString, token, sizeof( soundString ) );

		token = COM_Parse( text_p );
		if ( !token || !token[0] )
			break;
		lowestVal = atoi( token );

		token = COM_Parse( text_p );
		if ( !token || !token[0] )
			break;
		highestVal = atoi( token );

		token = COM_Parse( text_p );
		if ( !token || !token[0] )
			break;
		const int probability = atoi( token );

		curAnimEvent = CG_CheckAnimFrameForEventType( animEvents, keyFrame, AEV_SOUND, modelIndex );
		if ( curAnimEvent == -1 )
		{
			if ( lastAnimEvent >= MAX_ANIM_EVENTS )
			{
				G_Error( "ParseAnimationSndBlock: more than %d anim events in %s", MAX_ANIM_EVENTS, asb_filename );
			}
			curAnimEvent = lastAnimEvent;
		}

		animevent_t &ev = animEvents[curAnimEvent];
		ev.eventType = AEV_SOUND;
		ev.keyFrame = (unsigned short)keyFrame;
		ev.glaIndex = (unsigned short)glaIndex;
		ev.modelOnly = modelIndex;
		ev.stringData = nullptr;
		for ( int j = 0; j < AED_ARRAY_SIZE; j++ )
			ev.eventData[j] = -1;

		if ( lowestVal && highestVal )
		{
			for ( n = lowestVal, num = AED_SOUNDINDEX_START; n <= highestVal && num <= AED_SOUNDINDEX_END; n++, num++ )
			{
				ev.eventData[num] = G_SoundIndex( va( soundString, n ) );
			}
			ev.eventData[AED_SOUND_NUMRANDOMSNDS] = num - 1;
		}
		else
		{
			ev.eventData[AED_SOUNDINDEX_START] = G_SoundIndex( soundString );
			ev.eventData[AED_SOUND_NUMRANDOMSNDS] = 0;
		}
		ev.eventData[AED_SOUND_PROBABILITY] = probability;

		if ( curAnimEvent == lastAnimEvent )
			lastAnimEvent++;
	}
}

/*
======================
G_ParseAnimationEvtFile

Read a configuration file containing animation events
models/players/kyle/animevents.cfg (or Outcast animsounds.cfg), etc

This file's presence is not required

======================
*/
static
void G_ParseAnimationEvtFile(int glaIndex, const char* eventsDirectory, int fileIndex, int iRealGLAIndex = -1, bool modelSpecific = false)
{
	int				len;
	const char*		token;
	char			text[80000];
	const char*		text_p = text;
	fileHandle_t	f;
	char			eventsPath[MAX_QPATH];
	int				modelIndex = 0;
	bool			isAnimSounds = false;

	if ( fileIndex < 0 || fileIndex >= MAX_ANIM_FILES )
	{
		// Was an assert, which is nothing at all in a release build.
		G_Error( "G_ParseAnimationEvtFile: %s asks for animation set %d, and MAX_ANIM_FILES is %d",
			eventsDirectory, fileIndex, MAX_ANIM_FILES );
	}

	const char *psAnimFileInternalName = (iRealGLAIndex == -1 ? nullptr : gi.G2API_GetAnimFileInternalNameIndex( iRealGLAIndex ));
	const size_t animNameLen = psAnimFileInternalName ? strlen( psAnimFileInternalName ) : 0;
	bool bIsFrameSkipped = ( animNameLen > 5 && !Q_stricmp( psAnimFileInternalName + ( animNameLen - 5 ), "_skip" ) );

	// Open The File: DF3 singular model/ first, then legacy models/ (animevents.cfg -> Outcast animsounds.cfg).
	//------------------------------------------------------------------------
	Com_sprintf(eventsPath, MAX_QPATH, "model/players/%s/animevents.cfg", eventsDirectory);
	len = cgi_FS_FOpenFile(eventsPath, &f, FS_READ);
	if ( len <= 0 )
	{
		Com_sprintf(eventsPath, MAX_QPATH, "models/players/%s/animevents.cfg", eventsDirectory);
		len = cgi_FS_FOpenFile(eventsPath, &f, FS_READ);
	}
	if ( len <= 0 )
	{
		Com_sprintf(eventsPath, MAX_QPATH, "model/players/%s/animsounds.cfg", eventsDirectory);
		len = cgi_FS_FOpenFile(eventsPath, &f, FS_READ);
		if ( len <= 0 )
		{
			Com_sprintf(eventsPath, MAX_QPATH, "models/players/%s/animsounds.cfg", eventsDirectory);
			len = cgi_FS_FOpenFile(eventsPath, &f, FS_READ);
		}
		if ( len <= 0 )
		{//no file
			return;
		}
		isAnimSounds = true;
	}
	if ( len >= (int)(sizeof( text ) - 1) )
	{
		cgi_FS_FCloseFile( f );
		CG_Printf( "File %s too long\n", eventsPath );
		return;
	}

	// Read It To The Buffer, Close The File
	//---------------------------------------
	cgi_FS_Read( text, len, f );
	text[len] = 0;
	cgi_FS_FCloseFile( f );


	// Get The Pointers To The Anim Event Arrays
	//-------------------------------------------
	animFileSet_t&	afileset		= level.knownAnimFileSets[fileIndex];
	animevent_t	*legsAnimEvents		= afileset.legsAnimEvents;
	animevent_t	*torsoAnimEvents	= afileset.torsoAnimEvents;
	animation_t	*animations			= afileset.animations;


	if (modelSpecific)
	{
		modelIndex = DF3_AnimEventModelId(eventsDirectory);
	}


	// read information for batches of events (UPPER or LOWER)
	COM_BeginParseSession();
	while ( 1 )
	{
		// Get base frame of sequence
		token = COM_Parse( &text_p );
		if ( !token || !token[0] )
		{
			break;
		}

		//these stomp anything set in the include file (if it's an event of the same type on the same frame)!
		if ( !Q_stricmp(token,"UPPEREVENTS") )	// A batch of upper events
		{
			ParseAnimationEvtBlock(glaIndex, modelIndex, eventsPath, torsoAnimEvents, animations, afileset.torsoAnimEventCount, &text_p, bIsFrameSkipped);
		}
		else if ( !Q_stricmp(token,"LOWEREVENTS") )	// A batch of lower events
		{
			ParseAnimationEvtBlock(glaIndex, modelIndex, eventsPath, legsAnimEvents, animations, afileset.legsAnimEventCount, &text_p, bIsFrameSkipped);
		}
		else if ( isAnimSounds && !Q_stricmp(token,"UPPERSOUNDS") )
		{
			ParseAnimationSndBlock(glaIndex, modelIndex, eventsPath, torsoAnimEvents, animations, afileset.torsoAnimEventCount, &text_p);
		}
		else if ( isAnimSounds && !Q_stricmp(token,"LOWERSOUNDS") )
		{
			ParseAnimationSndBlock(glaIndex, modelIndex, eventsPath, legsAnimEvents, animations, afileset.legsAnimEventCount, &text_p);
		}
	}
	COM_EndParseSession();
}

/*
======================
G_ParseAnimationFile

Read a configuration file containing animation coutns and rates
models/players/visor/animation.cfg, etc

======================
*/
qboolean G_ParseAnimationFile(int glaIndex, const char *skeletonName, int fileIndex)
{
	char			text[80000];
	int				len			= 0;
	const char		*token		= nullptr;
	float			fps			= 0;
	const char*		text_p		= text;
	int				animNum		= 0;
	animFileSet_t&	set			= level.knownAnimFileSets[fileIndex];
	animation_t*	animations	= set.animations;
	char			skeletonPath[MAX_QPATH];

	// One past the highest slot this file names. Everything above it keeps the
	// default the initialiser wrote and is not worth saving - see
	// numAnimations in g_local.h.
	int				highestAnim	= 0;


	// Read In The File To The Text Buffer, Make Sure Everything Is Safe To Continue
	//-------------------------------------------------------------------------------
	Com_sprintf(skeletonPath, MAX_QPATH, "models/players/%s/%s.cfg", skeletonName, skeletonName);
	len = gi.RE_GetAnimationCFG(skeletonPath, text, sizeof(text));
	if ( len <= 0 )
	{
		Com_sprintf(skeletonPath, MAX_QPATH, "models/players/%s/animation.cfg", skeletonName);
		len = gi.RE_GetAnimationCFG(skeletonPath, text, sizeof(text));
		if ( len <= 0 )
		{
			return qfalse;
		}
	}
	if ( len >= (int)(sizeof( text ) - 1) )
	{
		G_Error( "G_ParseAnimationFile: File %s too long\n (%d > %d)", skeletonName, len, sizeof( text ) - 1);
		return qfalse;
	}



	// Read In Each Token
	//--------------------
	COM_BeginParseSession();
	while(1)
	{
		token = COM_Parse( &text_p );

		// If No Token, We've Reached The End Of The File
		//------------------------------------------------
		if ( !token || !token[0])
		{
			break;
		}

		// Get The Anim Number Converted From The First Token
		//----------------------------------------------------
		animNum = GetIDForString(DF3_ANIM_TABLE, token);
		if(animNum == -1)
		{
#ifndef FINAL_BUILD
			if (strcmp(token,"ROOT"))
			{
				Com_Printf(S_COLOR_RED"WARNING: Unknown token %s in %s\n", token, skeletonPath);
			}
#endif
			//unrecognized animation so skip to end of line,
			while (token[0])
			{
				token = COM_ParseExt( &text_p, qfalse );	//returns empty string when next token is EOL
			}
			continue;
		}

		// GLAIndex
		//----------
		if ( animNum >= highestAnim )
		{
			highestAnim = animNum + 1;
		}

		animations[animNum].glaIndex = glaIndex;	// Passed Into This Func

		// First Frame
		//-------------
		token = COM_Parse( &text_p );
		if ( !token )
		{
			break;
		}
		assert(atoi(token) >= 0 && atoi(token) < 65536);
		animations[animNum].firstFrame = atoi( token );

		// Num Frames
		//------------
		token = COM_Parse( &text_p );
		if ( !token )
		{
			break;
		}
		assert(atoi(token) >= 0 && atoi(token) < 65536);
		animations[animNum].numFrames = atoi( token );

		// Loop Frames
		//-------------
		token = COM_Parse( &text_p );
		if ( !token )
		{
			break;
		}
		assert(atoi(token) >= -1 && atoi(token) < 128);
		animations[animNum].loopFrames = atoi( token );

		// FPS
		//-----
		token = COM_Parse( &text_p );
		if ( !token )
		{
			break;
		}
		fps = Q_atof( token );
		if ( fps == 0 )
		{
			fps = 1;//Don't allow divide by zero error
		}

		// Calculate Frame Lerp
		//----------------------
		int lerp;
		if ( fps < 0 )
		{//backwards
			lerp = floor(1000.0f / fps);
			assert(lerp > -32767 && lerp < 32767);
			animations[animNum].frameLerp = DF3_MsToUs( lerp );
			assert(animations[animNum].frameLerp <= DF3_MsToUs( 1 ));
		}
		else
		{
			lerp = ceil(1000.0f / fps);
			assert(lerp > -32767 && lerp < 32767);
			animations[animNum].frameLerp = DF3_MsToUs( lerp );
			assert(animations[animNum].frameLerp >= DF3_MsToUs( 1 ));
		}

/*		lerp = ceil(1000.0f / Q_fabs(fps));
		assert(lerp > -32767 && lerp < 32767);
		animations[animNum].initialLerp = lerp;
*/
	}
	COM_EndParseSession();

	set.numAnimations = highestAnim;

#ifdef CONVENIENT_ANIMATION_FILE_DEBUG_THING
	if (strstr(af_filename, "humanoid"))
	{
		SpewDebugStuffToFile(animations);
	}
#endif

	return qtrue;
}




////////////////////////////////////////////////////////////////////////
// G_ParseAnimFileSet
//
// This function is responsible for building the animation file and
// the animation event file.
//
////////////////////////////////////////////////////////////////////////
int		G_ParseAnimFileSet(const char *skeletonName, const char *modelName)
{
	int			fileIndex=0;

	// Try To Find An Existing Skeleton File For This Animation Set (unified JA+JO, ARC-54)
	//-------------------------------------------------------------------------------------
	for (fileIndex=0; fileIndex<level.numKnownAnimFileSets; fileIndex++)
	{
		if (Q_stricmp(level.knownAnimFileSets[fileIndex].filename, skeletonName)==0)
		{
			break;
		}
	}

	// Ok, We Don't Already Have One, So Time To Create A New One And Initialize It
	//------------------------------------------------------------------------------
	if (fileIndex>=level.numKnownAnimFileSets)
	{
		if (level.numKnownAnimFileSets==MAX_ANIM_FILES)
		{
			// The limit, the value and the object that ran into it.
			G_Error( "G_ParseAnimFileSet: %s needs animation set %d, and MAX_ANIM_FILES is %d",
				skeletonName, level.numKnownAnimFileSets + 1, MAX_ANIM_FILES );
			return -1;
		}

		// Allocate A new File Set, And Get Some Shortcut Pointers
		//---------------------------------------------------------
		fileIndex = level.numKnownAnimFileSets;
		level.numKnownAnimFileSets++;
		Q_strncpyz(level.knownAnimFileSets[fileIndex].filename, skeletonName);

		level.knownAnimFileSets[fileIndex].torsoAnimEventCount = 0;
		level.knownAnimFileSets[fileIndex].legsAnimEventCount = 0;

		animation_t*	animations		= level.knownAnimFileSets[fileIndex].animations;
		animevent_t*	legsAnimEvents	= level.knownAnimFileSets[fileIndex].legsAnimEvents;
		animevent_t*	torsoAnimEvents	= level.knownAnimFileSets[fileIndex].torsoAnimEvents;

		int i, j;

		// Initialize The Frames Information
		//-----------------------------------
		for(i=0; i<MAX_ANIMATIONS; i++)
		{
			animations[i].firstFrame	= 0;
			animations[i].numFrames		= 0;
			animations[i].loopFrames	= -1;
			animations[i].frameLerp		= DF3_MsToUs( 100 );
//			animations[i].initialLerp	= 100;
			animations[i].glaIndex		= 0;
		}

		// Initialize Animation Event Array
		//----------------------------------
		for(i=0; i<MAX_ANIM_EVENTS; i++)
		{
			torsoAnimEvents[i].eventType	= AEV_NONE;		//Type of event
			legsAnimEvents[i].eventType		= AEV_NONE;
			torsoAnimEvents[i].keyFrame		= (unsigned short)-1;	//65535 should never be a valid frame... :)
			legsAnimEvents[i].keyFrame		= (unsigned short)-1;	//Frame to play event on
			torsoAnimEvents[i].stringData	= nullptr;			//we allow storage of one string, temporarily (in case we have to look up an index later,
			legsAnimEvents[i].stringData	= nullptr;			//then make sure to set stringData to NULL so we only do the look-up once)
			torsoAnimEvents[i].modelOnly	= 0;
			legsAnimEvents[i].modelOnly		= 0;
			torsoAnimEvents[i].glaIndex		= 0;
			legsAnimEvents[i].glaIndex		= 0;


			for (j=0; j<AED_ARRAY_SIZE; j++)				//Unique IDs, can be soundIndex of sound file to play OR effect index or footstep type, etc.
			{
				torsoAnimEvents[i].eventData[j] = -1;
				legsAnimEvents[i].eventData[j]	= -1;
			}
		}

		// Get The Cinematic GLA Name
		//----------------------------
		if (Q_stricmp(skeletonName, "_humanoid")==0)
		{
			const char* mapName = strrchr( level.mapname, '/' );
			if (mapName)
			{
				mapName++;
			}
			else
			{
				mapName = level.mapname;
			}
			char  skeletonMapName[MAX_QPATH];
			Com_sprintf(skeletonMapName, MAX_QPATH, "_humanoid_%s", mapName);
			const int normalGLAIndex = gi.G2API_PrecacheGhoul2Model("models/players/_humanoid/_humanoid.gla");//double check this always comes first!

			// Make Sure To Precache The GLAs (both regular and cinematic), And Remember Their Indicies
			//------------------------------------------------------------------------------------------
			G_ParseAnimationFile(0,    skeletonName, fileIndex);
			G_ParseAnimationEvtFile(0, skeletonName, fileIndex, normalGLAIndex, false/*flag for model specific*/);

			const int cineGLAIndex = gi.G2API_PrecacheGhoul2Model( va("models/players/%s/%s.gla", skeletonMapName, skeletonMapName));
			if (cineGLAIndex)
			{
				assert(cineGLAIndex == normalGLAIndex+1);
				if (cineGLAIndex != normalGLAIndex+1)
				{
					Com_Error(ERR_DROP,"Cinematic GLA was not loaded after the normal GLA.  Cannot continue safely.");
				}
				G_ParseAnimationFile(1,    skeletonMapName, fileIndex);
				G_ParseAnimationEvtFile(1, skeletonMapName, fileIndex, cineGLAIndex, false/*flag for model specific*/);
			}
		}
		else
		{
			// non-humanoid...
			//
			// Make Sure To Precache The GLAs (both regular and cinematic), And Remember Their Indicies
			//------------------------------------------------------------------------------------------
			G_ParseAnimationFile(0,    skeletonName, fileIndex);
			G_ParseAnimationEvtFile(0, skeletonName, fileIndex);
		}
	}

	// Tack Any Additional Per Model Events
	//--------------------------------------
	if (modelName && modelName[0])
	{
		char modelDir[MAX_QPATH];
		Q_strncpyz( modelDir, modelName, sizeof( modelDir ) );
		char *slash = strchr( modelDir, '/' );
		if ( slash )
			*slash = '\0';

		// Quick Search To See If We've Already Loaded This Model
		//--------------------------------------------------------
		int				curModel=0;
		std::string		curModelName(modelDir);
		while (curModel<MAX_MODELS_PER_LEVEL && !modelsAlreadyDone[curModel].empty())
		{
			if (modelsAlreadyDone[curModel]==curModelName)
			{
				return fileIndex;
			}
			curModel++;
		}

		if (curModel == MAX_MODELS_PER_LEVEL)
		{
			Com_Error(ERR_DROP, "About to overflow modelsAlreadyDone, increase MAX_MODELS_PER_LEVEL\n");
		}

		// Nope, Ok, Record The Model As Found And Parse Its Event File
		//---------------------------------------------------------------
		modelsAlreadyDone[curModel]=curModelName;

		// Only Do The Event File If The Model Is Not The Same As The Skeleton
		//---------------------------------------------------------------------
		if (Q_stricmp(skeletonName, modelDir)!=0)
		{
			const int iGLAIndexToCheckForSkip = (Q_stricmp(skeletonName, "_humanoid")?-1:gi.G2API_PrecacheGhoul2Model("models/players/_humanoid/_humanoid.gla")); // ;-)

			G_ParseAnimationEvtFile(0, modelDir, fileIndex, iGLAIndexToCheckForSkip, true);
		}
	}

	return fileIndex;
}

// ARC-94. One spelling of "load the set, give me the index" for both games -
// see src/game/common/game/g_anims.h. Academy's own order, so this is a forward.
int G_AnimFileSetIndex( const char *skeletonName, const char *modelName )
{
	return G_ParseAnimFileSet( skeletonName, modelName );
}

void G_LoadAnimFileSet( gentity_t *ent, const char *pModelName )
{
//load its animation config
	char	animName[MAX_QPATH];
	char	*GLAName;
	const char *modelName;
	char	*slash = nullptr;
	char	*strippedName;

	if ( ent->playerModel == -1 )
	{
		return;
	}
	if ( Q_stricmp( "player", pModelName ) == 0 )
	{//model is actually stored on console
		modelName = Game_CharModelString();
	}
	else
	{
		modelName = pModelName;
	}
	//get the location of the animation.cfg
	GLAName = gi.G2API_GetGLAName( &ent->ghoul2[ent->playerModel] );
	//now load and parse the animation.cfg, animevents.cfg and set the animFileIndex
	if ( !GLAName)
	{
		Com_Printf( S_COLOR_RED"Failed find animation file name models/players/%s\n", modelName );
		strippedName="_humanoid";	//take a guess, maybe it's right?
	}
	else
	{
		Q_strncpyz( animName, GLAName, sizeof( animName ) );
		slash = strrchr( animName, '/' );
		if ( slash )
		{
			*slash = 0;
		}
		strippedName = COM_SkipPath( animName );
	}

	//now load and parse the animation.cfg, animevents.cfg and set the animFileIndex
	if ( ent->client && modelName && modelName[0] )
	{
		char modelDir[MAX_QPATH];
		Q_strncpyz( modelDir, modelName, sizeof( modelDir ) );
		char *dirSlash = strchr( modelDir, '/' );
		if ( dirSlash )
		{
			*dirSlash = '\0';
		}
		Q_strncpyz( ent->client->renderInfo.modelName, modelDir, sizeof( ent->client->renderInfo.modelName ) );
	}
	ent->client->clientInfo.animFileIndex = G_ParseAnimFileSet(strippedName, modelName);

	if (ent->client->clientInfo.animFileIndex<0)
	{
		Com_Printf( S_COLOR_RED"Failed to load animation file set models/players/%s/animation.cfg\n", modelName );
#ifndef FINAL_BUILD
		Com_Error(ERR_FATAL, "Failed to load animation file set models/players/%s/animation.cfg\n", modelName);
#endif
	}
}


void NPC_PrecacheAnimationCFG( const char *NPC_type )
{
	char	filename[MAX_QPATH];

	if ( !Q_stricmp( "random", NPC_type ) )
	{//sorry, can't precache a random just yet
		return;
	}

	const df3::tables::TemplateEntry *entry = s_npcCatalog.Find( NPC_type );
	if ( !entry )
	{
		return;
	}

	for ( const df3::tables::TemplateProp &prop : entry->props )
	{
		const char *token = prop.key.c_str();
		const char *value = prop.value.c_str();
		if ( !value[0] )
		{
			continue;
		}

		// legsmodel
		if ( !Q_stricmp( token, "legsmodel" ) )
		{
			Q_strncpyz( filename, value, sizeof( filename ) );
			G_ParseAnimFileSet( filename );
			return;
		}

		// playerModel
		if ( !Q_stricmp( token, "playerModel" ) )
		{
			char	animName[MAX_QPATH];
			char	*GLAName;
			char	*slash = nullptr;
			char	*strippedName;

			int handle = gi.G2API_PrecacheGhoul2Model( va( "models/players/%s/model.glm", value ) );
			if ( handle > 0 )//FIXME: isn't 0 a valid handle?
			{
				GLAName = gi.G2API_GetAnimFileNameIndex( handle );
				if ( GLAName )
				{
					Q_strncpyz( animName, GLAName, sizeof( animName ) );
					slash = strrchr( animName, '/' );
					if ( slash )
					{
						*slash = 0;
					}
					strippedName = COM_SkipPath( animName );

					Q_strncpyz( filename, value, sizeof( filename ) );

					G_ParseAnimFileSet(strippedName, filename);
					return;
				}
			}
		}
	}
}

extern int NPC_WeaponsForTeam( team_t team, int spawnflags, const char *NPC_type );
void NPC_PrecacheWeapons( team_t playerTeam, int spawnflags, char *NPCtype )
{
	int weapons = NPC_WeaponsForTeam( playerTeam, spawnflags, NPCtype );
	gitem_t	*item;
	for ( int curWeap = WP_SABER; curWeap < WP_NUM_WEAPONS; curWeap++ )
	{
		if ( (weapons & ( 1 << curWeap )) )
		{
			item = FindItemForWeapon( ((weapon_t)(curWeap)) );	//precache the weapon
			CG_RegisterItemSounds( (item-bg_itemlist) );
			CG_RegisterItemVisuals( (item-bg_itemlist) );
			//precache the in-hand/in-world ghoul2 weapon model

			char weaponModel[64];

			Q_strncpyz(weaponModel, weaponData[curWeap].weaponMdl);
			if (char *spot = strstr(weaponModel, ".md3") ) {
				*spot = 0;
				spot = strstr(weaponModel, "_w");//i'm using the in view weapon array instead of scanning the item list, so put the _w back on
				if (!spot) {
					Q_strcat(weaponModel, "_w");
				}
				Q_strcat(weaponModel, ".glm");	//and change to ghoul2
			}
			gi.G2API_PrecacheGhoul2Model( weaponModel ); // correct way is item->world_model
		}
	}
}

/*
void NPC_PrecacheByClassName ( char *NPCName )

This runs all the class specific precache functions

*/

extern void NPC_ShadowTrooper_Precache( void );
extern void NPC_Gonk_Precache( void );
extern void NPC_Mouse_Precache( void );
extern void NPC_Seeker_Precache( void );
extern void NPC_Remote_Precache( void );
extern void	NPC_R2D2_Precache(void);
extern void	NPC_R5D2_Precache(void);
extern void NPC_Probe_Precache(void);
extern void NPC_Interrogator_Precache(gentity_t *self);
extern void NPC_MineMonster_Precache( void );
extern void NPC_Howler_Precache( void );
extern void NPC_ATST_Precache(void);
extern void NPC_Sentry_Precache(void);
extern void NPC_Mark1_Precache(void);
extern void NPC_Mark2_Precache(void);
extern void NPC_Protocol_Precache( void );
void NPC_Jawa_Precache( void )
{
	for ( int i = 1; i < 7; i++ )
	{
		G_SoundIndex( va( "sound/chars/jawa/misc/chatter%d.wav", i ) );
	}
	G_SoundIndex( "sound/chars/jawa/misc/ooh-tee-nee.wav" );
}

void NPC_PrecacheByClassName( const char* type )
{
	if (!type || !type[0])
	{
		return;
	}

	if ( !Q_stricmp( "gonk", type))
	{
		NPC_Gonk_Precache();
	}
	else if ( !Q_stricmp( "mouse", type))
	{
		NPC_Mouse_Precache();
	}
	else if ( !Q_stricmpn( "r2d2", type, 4))
	{
		NPC_R2D2_Precache();
	}
	else if ( !Q_stricmp( "atst", type))
	{
		NPC_ATST_Precache();
	}
	else if ( !Q_stricmpn( "r5d2", type, 4))
	{
		NPC_R5D2_Precache();
	}
	else if ( !Q_stricmp( "mark1", type))
	{
		NPC_Mark1_Precache();
	}
	else if ( !Q_stricmp( "mark2", type))
	{
		NPC_Mark2_Precache();
	}
	else if ( !Q_stricmp( "interrogator", type))
	{
		NPC_Interrogator_Precache(nullptr);
	}
	else if ( !Q_stricmp( "probe", type))
	{
		NPC_Probe_Precache();
	}
	else if ( !Q_stricmp( "seeker", type))
	{
		NPC_Seeker_Precache();
	}
	else if ( !Q_stricmpn( "remote", type, 6))
	{
		NPC_Remote_Precache();
	}
	else if ( !Q_stricmpn( "shadowtrooper", type, 13 ) )
	{
		NPC_ShadowTrooper_Precache();
	}
	else if ( !Q_stricmp( "minemonster", type ))
	{
		NPC_MineMonster_Precache();
	}
	else if ( !Q_stricmp( "howler", type ))
	{
		NPC_Howler_Precache();
	}
	else if ( !Q_stricmp( "sentry", type ))
	{
		NPC_Sentry_Precache();
	}
	else if ( !Q_stricmp( "protocol", type ))
	{
		NPC_Protocol_Precache();
	}
	else if ( !Q_stricmpn( "jawa", type, 4 ) )
	{
		NPC_Jawa_Precache();
	}
	else if ( !Q_stricmp( "rancor", type ) )
	{
		NPC_Rancor_Precache();
	}
	else if ( !Q_stricmp( "mutant_rancor", type ) )
	{
		NPC_Rancor_Precache();
		NPC_MutantRancor_Precache();
	}
	else if ( !Q_stricmp( "wampa", type ) )
	{
		NPC_Wampa_Precache();
	}
	else if ( !Q_stricmp( "sand_creature", type ) )
	{
		SandCreature_Precache();
	}
	else if ( !Q_stricmp( "boba_fett", type ) )
	{
		Boba_Precache();
	}
	else if ( !Q_stricmp( "rockettrooper2", type ) || !Q_stricmp( "rockettrooper2Officer", type ) )
	{
		RT_Precache();
	}
	else if ( !Q_stricmp( "tavion_scepter", type ) )
	{
		NPC_TavionScepter_Precache();
	}
	else if ( !Q_stricmp( "tavion_sith_sword", type ) )
	{
		NPC_TavionSithSword_Precache();
	}
	else if ( !Q_stricmp( "rosh_dark", type ) )
	{
		NPC_Rosh_Dark_Precache();
	}
	else if ( !Q_stricmpn( "tusken", type, 6 ) )
	{
		NPC_Tusken_Precache();
	}
	else if ( !Q_stricmpn( "saboteur", type, 8 ) )
	{
		NPC_Saboteur_Precache();
	}
	else if ( !Q_stricmp( "cultist_destroyer", type ) )
	{
		NPC_CultistDestroyer_Precache();
	}
	else if ( !Q_stricmp( "galak_mech", type ) )
	{
		NPC_GalakMech_Precache();
	}
}



/*
void NPC_Precache ( char *NPCName )

Precaches NPC skins, tgas and md3s.

*/
void CG_NPC_Precache ( gentity_t *spawner )
{
	clientInfo_t	ci={};
	renderInfo_t	ri={};
	team_t			playerTeam = TEAM_FREE;
	char	*patch;
	char	sound[MAX_QPATH];
	qboolean	md3Model = qfalse;
	char	playerModel[MAX_QPATH] = { 0 };
	char	customSkin[MAX_QPATH];

	if ( !Q_stricmp( "random", spawner->NPC_type ) )
	{//sorry, can't precache a random just yet
		return;
	}

	Q_strncpyz(customSkin,"default");

	const df3::tables::TemplateEntry *entry = s_npcCatalog.Find( spawner->NPC_type );
	if ( !entry )
	{
		return;
	}

	for ( const df3::tables::TemplateProp &prop : entry->props )
	{
		const char *token = prop.key.c_str();
		const char *value = prop.value.c_str();
		if ( !value[0] )
		{
			continue;
		}

		// headmodel
		if ( !Q_stricmp( token, "headmodel" ) )
		{
			if ( Q_stricmp("none", value) )
			{
				Q_strncpyz( ri.headModelName, value, sizeof(ri.headModelName));
			}
			md3Model = qtrue;
			continue;
		}

		// torsomodel
		if ( !Q_stricmp( token, "torsomodel" ) )
		{
			if ( Q_stricmp("none", value) )
			{
				Q_strncpyz( ri.torsoModelName, value, sizeof(ri.torsoModelName));
			}
			md3Model = qtrue;
			continue;
		}

		// legsmodel
		if ( !Q_stricmp( token, "legsmodel" ) )
		{
			Q_strncpyz( ri.legsModelName, value, sizeof(ri.legsModelName));
			md3Model = qtrue;
			continue;
		}

		// playerModel
		if ( !Q_stricmp( token, "playerModel" ) )
		{
			Q_strncpyz( playerModel, value, sizeof(playerModel));
			md3Model = qfalse;
			continue;
		}

		// customSkin
		if ( !Q_stricmp( token, "customSkin" ) )
		{
			Q_strncpyz( customSkin, value, sizeof(customSkin));
			continue;
		}

		// playerTeam
		if ( !Q_stricmp( token, "playerTeam" ) )
		{
			playerTeam = NPC_SanitizeTeam( spawner->NPC_type, "playerTeam", value );
			continue;
		}

		// snd
		if ( !Q_stricmp( token, "snd" ) ) {
			if ( !(spawner->svFlags&SVF_NO_BASIC_SOUNDS) )
			{
				Q_strncpyz( sound, value, sizeof( sound ) );
				patch = strstr( sound, "/" );
				if ( patch )
				{
					*patch = 0;
				}
				ci.customBasicSoundDir = G_NewString( sound );
			}
			continue;
		}

		// sndcombat
		if ( !Q_stricmp( token, "sndcombat" ) ) {
			if ( !(spawner->svFlags&SVF_NO_COMBAT_SOUNDS) )
			{
				Q_strncpyz( sound, value, sizeof( sound ) );
				patch = strstr( sound, "/" );
				if ( patch )
				{
					*patch = 0;
				}
				ci.customCombatSoundDir = G_NewString( sound );
			}
			continue;
		}

		// sndextra
		if ( !Q_stricmp( token, "sndextra" ) ) {
			if ( !(spawner->svFlags&SVF_NO_EXTRA_SOUNDS) )
			{
				Q_strncpyz( sound, value, sizeof( sound ) );
				patch = strstr( sound, "/" );
				if ( patch )
				{
					*patch = 0;
				}
				ci.customExtraSoundDir = G_NewString( sound );
			}
			continue;
		}

		// sndjedi
		if ( !Q_stricmp( token, "sndjedi" ) ) {
			if ( !(spawner->svFlags&SVF_NO_EXTRA_SOUNDS) )
			{
				Q_strncpyz( sound, value, sizeof( sound ) );
				patch = strstr( sound, "/" );
				if ( patch )
				{
					*patch = 0;
				}
				ci.customJediSoundDir = G_NewString( sound );
			}
			continue;
		}

		//cache weapons
		if ( !Q_stricmp( token, "weapon" ) )
		{
			int weap = GetIDForString( WPTable, value );
			if ( weap > WP_NONE && weap < WP_NUM_WEAPONS )
			{
				RegisterItem( FindItemForWeapon( (weapon_t)(weap) ) );	//precache the weapon
			}
			continue;
		}

		//cache sabers
		if ( !Q_stricmp( token, "saber" ) )
		{
			char *saberName = G_NewString( value );
			saberInfo_t saber;
			WP_SaberParseParms( saberName, &saber );
			if ( saber.model && saber.model[0] )
			{
				G_ModelIndex( saber.model );
			}
			if ( saber.skin && saber.skin[0] )
			{
				gi.RE_RegisterSkin( saber.skin );
				G_SkinIndex( saber.skin );
			}
			if ( saber.g2MarksShader[0] )
			{
				cgi_R_RegisterShader( saber.g2MarksShader );
			}
			if ( saber.g2MarksShader2[0] )
			{
				cgi_R_RegisterShader( saber.g2MarksShader2 );
			}
			if ( saber.g2WeaponMarkShader[0] )
			{
				cgi_R_RegisterShader( saber.g2WeaponMarkShader );
			}
			if ( saber.g2WeaponMarkShader2[0] )
			{
				cgi_R_RegisterShader( saber.g2WeaponMarkShader2 );
			}
			continue;
		}

		//second saber name
		if ( !Q_stricmp( token, "saber2" ) )
		{
			char *saberName = G_NewString( value );
			saberInfo_t saber;
			WP_SaberParseParms( saberName, &saber );
			if ( saber.model && saber.model[0] )
			{
				G_ModelIndex( saber.model );
			}
			if ( saber.skin && saber.skin[0] )
			{
				gi.RE_RegisterSkin( saber.skin );
				G_SkinIndex( saber.skin );
			}
			continue;
		}
	}

	if ( md3Model )
	{
		CG_RegisterClientRenderInfo( &ci, &ri );
	}
	else
	{
		char	skinName[MAX_QPATH];

		// "player" IS NOT A DIRECTORY, and everywhere else in this file knows
		// that.
		const char *precacheModel = playerModel;

		if ( !Q_stricmp( "player", precacheModel ) ) {
			precacheModel = Game_CharModelString();
		}

		// AND NO NAME AT ALL IS NOT A NAME EITHER.
		if ( !precacheModel[0] )
		{
			// Said once per type, not once per attempt: the useful question is
			// which entry has no model, not how many times the path was built.
			// The weapons and the rest below still happen - an NPC without a
			// model of its own is not an NPC without anything.
			char (&lastSaid)[MAX_QPATH] = s_npcPrecacheLastSaid;
			const char *type = spawner->NPC_type ? spawner->NPC_type : "";

			if ( Q_stricmp( lastSaid, type ) ) {
				Q_strncpyz( lastSaid, type, sizeof( lastSaid ) );
				gi.Printf( S_COLOR_YELLOW "NPC \"%s\" names no player model, "
					"so no model or skin was precached for it\n", type );
			}
		}
		else
		{
			//precache ghoul2 model
			gi.G2API_PrecacheGhoul2Model( va( "models/players/%s/model.glm", precacheModel ) );
			//precache skin
			if (strchr(customSkin, '|'))
			{//three part skin
				Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/|%s", precacheModel, customSkin );
			}
			else
			{//standard skin
				Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/model_%s.skin", precacheModel, customSkin );
			}
			// lets see if it's out there
			gi.RE_RegisterSkin( skinName );
		}
	}

	//precache this NPC's possible weapons
	NPC_PrecacheWeapons( playerTeam, spawner->spawnflags, spawner->NPC_type );

	// Anything else special about them
	NPC_PrecacheByClassName( spawner->NPC_type );

	CG_RegisterNPCCustomSounds( &ci );

	//CG_RegisterNPCEffects( playerTeam );
	//FIXME: Look for a "sounds" directory and precache death, pain, alert sounds
}

void NPC_BuildRandom( gentity_t *npcEnt )
{
}

extern void G_MatchPlayerWeapon( gentity_t *ent );
extern void G_SetG2PlayerModel( gentity_t * const ent, const char *modelName, const char *customSkin, const char *surfOff, const char *surfOn );
qboolean NPC_ParseParms( const char *NPCName, gentity_t *npcEnt )
{
	int		n;
	float	f;
	char	*patch;
	char	sound[MAX_QPATH];
	char	playerModel[MAX_QPATH] = { 0 };
	char	customSkin[MAX_QPATH];
	clientInfo_t	*ci = &npcEnt->client->clientInfo;
	renderInfo_t	*ri = &npcEnt->client->renderInfo;
	gNPCstats_t		*stats = nullptr;
	qboolean	md3Model = qtrue;
	char	surfOff[1024]={0};
	char	surfOn[1024]={0};
	qboolean parsingPlayer = qfalse;

	Q_strncpyz(customSkin,"default");
	if ( !NPCName || !NPCName[0])
	{
		NPCName = "Player";
	}

	if ( !npcEnt->s.number && npcEnt->client != nullptr )
	{//player, only want certain data
		parsingPlayer = qtrue;
	}

	if ( npcEnt->NPC )
	{
		stats = &npcEnt->NPC->stats;
/*
	NPC->NPC->allWeaponOrder[0]	= WP_BRYAR_PISTOL;
	NPC->NPC->allWeaponOrder[1]	= WP_SABER;
	NPC->NPC->allWeaponOrder[2]	= WP_IMOD;
	NPC->NPC->allWeaponOrder[3]	= WP_SCAVENGER_RIFLE;
	NPC->NPC->allWeaponOrder[4]	= WP_TRICORDER;
	NPC->NPC->allWeaponOrder[6]	= WP_NONE;
	NPC->NPC->allWeaponOrder[6]	= WP_NONE;
	NPC->NPC->allWeaponOrder[7]	= WP_NONE;
*/
		// fill in defaults
		stats->sex			= SEX_MALE;
		stats->aggression	= 3;
		stats->aim			= 3;
		stats->earshot		= 1024;
		stats->evasion		= 3;
		stats->hfov			= 90;
		stats->intelligence	= 3;
		stats->move			= 3;
		stats->reactions	= 3;
		stats->vfov			= 60;
		stats->vigilance	= 0.1f;
		stats->visrange		= 1024;
		if (g_entities[ENTITYNUM_WORLD].max_health && stats->visrange>g_entities[ENTITYNUM_WORLD].max_health)
		{
			stats->visrange	= g_entities[ENTITYNUM_WORLD].max_health;
		}
		stats->health		= 0;

		stats->yawSpeed		= 90;
		stats->walkSpeed	= 90;
		stats->runSpeed		= 300;
		stats->acceleration	= 15;//Increase/descrease speed this much per frame (20fps)
	}
	else
	{
		stats = nullptr;
	}

	Q_strncpyz( ci->name, NPCName, sizeof( ci->name ) );

	npcEnt->playerModel = -1;

	//Set defaults
	//FIXME: should probably put default torso and head models, but what about enemies
	//that don't have any- like Stasis?
	//Q_strncpyz( ri->headModelName,	DEFAULT_HEADMODEL,  sizeof(ri->headModelName),	qtrue);
	//Q_strncpyz( ri->torsoModelName, DEFAULT_TORSOMODEL, sizeof(ri->torsoModelName),	qtrue);
	//Q_strncpyz( ri->legsModelName,	DEFAULT_LEGSMODEL,  sizeof(ri->legsModelName),	qtrue);
	ri->headModelName[0] = 0;
	ri->torsoModelName[0]= 0;
	ri->legsModelName[0] =0;

	ri->headYawRangeLeft = 80;
	ri->headYawRangeRight = 80;
	ri->headPitchRangeUp = 45;
	ri->headPitchRangeDown = 45;
	ri->torsoYawRangeLeft = 60;
	ri->torsoYawRangeRight = 60;
	ri->torsoPitchRangeUp = 30;
	ri->torsoPitchRangeDown = 50;

	VectorCopy(playerMins, npcEnt->mins);
	VectorCopy(playerMaxs, npcEnt->maxs);
	npcEnt->client->crouchheight = CROUCH_MAXS_2;
	npcEnt->client->standheight = DEFAULT_MAXS_2;

	npcEnt->client->moveType		= MT_RUNJUMP;

	npcEnt->client->dismemberProbHead = 100;
	npcEnt->client->dismemberProbArms = 100;
	npcEnt->client->dismemberProbHands = 100;
	npcEnt->client->dismemberProbWaist = 100;
	npcEnt->client->dismemberProbLegs = 100;

	npcEnt->s.modelScale[0] = npcEnt->s.modelScale[1] = npcEnt->s.modelScale[2] = 1.0f;

	ri->customRGBA[0] = ri->customRGBA[1] = ri->customRGBA[2] = ri->customRGBA[3] = 0xFFu;

	if ( !Q_stricmp( "random", NPCName ) )
	{//Randomly assemble an NPC
		NPC_BuildRandom( npcEnt );
	}
	else
	{
		const df3::tables::TemplateEntry *entry = s_npcCatalog.Find( NPCName );
		if ( !entry )
		{
			return qfalse;
		}
#ifdef _WIN32
#pragma region(npcEnt Stats)
#endif
		for ( const df3::tables::TemplateProp &prop : entry->props )
		{
			const char *token = prop.key.c_str();
			const char *value = prop.value.c_str();
			if ( !value[0] )
			{
				continue;
			}
	//===MODEL PROPERTIES===========================================================
			// custom color (AI-06: palette table in npc_parm_parser.h)
			if ( !Q_stricmp( token, "customRGBA" ) )
			{
				df3_npc_parm::ParseCustomRgba( value, ri->customRGBA, []( int lo, int hi ) -> int { return Q_irand( lo, hi ); } );
				continue;
			}

			// headmodel
			if ( !Q_stricmp( token, "headmodel" ) )
			{
				if(!Q_stricmp("none", value))
				{
					ri->headModelName[0] = '\0';
					//Zero the head clamp range so the torso & legs don't lag behind
					ri->headYawRangeLeft =
					ri->headYawRangeRight =
					ri->headPitchRangeUp =
					ri->headPitchRangeDown = 0;
				}
				else
				{
					Q_strncpyz( ri->headModelName, value, sizeof(ri->headModelName));
				}
				continue;
			}

			// torsomodel
			if ( !Q_stricmp( token, "torsomodel" ) )
			{
				if(!Q_stricmp("none", value))
				{
					ri->torsoModelName[0] = '\0';
					//Zero the torso clamp range so the legs don't lag behind
					ri->torsoYawRangeLeft =
					ri->torsoYawRangeRight =
					ri->torsoPitchRangeUp =
					ri->torsoPitchRangeDown = 0;
				}
				else
				{
					Q_strncpyz( ri->torsoModelName, value, sizeof(ri->torsoModelName));
				}
				continue;
			}

			// legsmodel
			if ( !Q_stricmp( token, "legsmodel" ) )
			{
				Q_strncpyz( ri->legsModelName, value, sizeof(ri->legsModelName));
				//Need to do this here to get the right index
				ci->animFileIndex = G_ParseAnimFileSet(ri->legsModelName);
				continue;
			}

			// playerModel
			if ( !Q_stricmp( token, "playerModel" ) )
			{
				Q_strncpyz( playerModel, value, sizeof(playerModel));
				md3Model = qfalse;
				continue;
			}

			// customSkin
			if ( !Q_stricmp( token, "customSkin" ) )
			{
				Q_strncpyz( customSkin, value, sizeof(customSkin));
				continue;
			}

			// surfOff
			if ( !Q_stricmp( token, "surfOff" ) )
			{
				if ( surfOff[0] )
				{
					Q_strcat( surfOff, sizeof(surfOff), "," );
					Q_strcat( surfOff, sizeof(surfOff), value );
				}
				else
				{
					Q_strncpyz( surfOff, value, sizeof(surfOff));
				}
				continue;
			}

			// surfOn
			if ( !Q_stricmp( token, "surfOn" ) )
			{
				if ( surfOn[0] )
				{
					Q_strcat( surfOn, sizeof(surfOn), "," );
					Q_strcat( surfOn, sizeof(surfOn), value );
				}
				else
				{
					Q_strncpyz( surfOn, value, sizeof(surfOn));
				}
				continue;
			}

			// Head/torso angle clamp ranges (AI-06: declarative field table)
			{
				struct RenderIntField { const char *key; int *dst; };
				const RenderIntField kRenderFields[] = {
					{ "headYawRangeLeft",    &ri->headYawRangeLeft },
					{ "headYawRangeRight",   &ri->headYawRangeRight },
					{ "headPitchRangeUp",    &ri->headPitchRangeUp },
					{ "headPitchRangeDown",  &ri->headPitchRangeDown },
					{ "torsoYawRangeLeft",   &ri->torsoYawRangeLeft },
					{ "torsoYawRangeRight",  &ri->torsoYawRangeRight },
					{ "torsoPitchRangeUp",   &ri->torsoPitchRangeUp },
					{ "torsoPitchRangeDown", &ri->torsoPitchRangeDown },
				};
				bool matched = false;
				for ( const RenderIntField &rf : kRenderFields )
				{
					if ( !Q_stricmp( token, rf.key ) )
					{
						matched = true;
						if ( NPC_ParseIntValue( value, n ) )
						{
							if ( n < 0 )
								gi.Printf( S_COLOR_YELLOW"WARNING: bad %s in NPC '%s'\n", token, NPCName );
							else
								*rf.dst = n;
						}
						break;
					}
				}
				if ( matched ) continue;
			}

			// Model scale (uniform or per-axis, AI-06)
			{
				struct ScaleField { const char *key; int axis; };
				static constexpr ScaleField kScaleFields[] = {
					{ "scale", -1 }, { "scaleX", 0 }, { "scaleY", 1 }, { "scaleZ", 2 },
				};
				bool matched = false;
				for ( const ScaleField &sf : kScaleFields )
				{
					if ( !Q_stricmp( token, sf.key ) )
					{
						matched = true;
						if ( NPC_ParseIntValue( value, n ) )
						{
							if ( n < 0 )
								gi.Printf( "bad %s in NPC '%s'\n", token, NPCName );
							else if ( n != 100 )
							{
								const float s = n / 100.0f;
								if ( sf.axis < 0 ) npcEnt->s.modelScale[0] = npcEnt->s.modelScale[1] = npcEnt->s.modelScale[2] = s;
								else npcEnt->s.modelScale[sf.axis] = s;
							}
						}
						break;
					}
				}
				if ( matched ) continue;
			}

	//===AI STATS=====================================================================
			if ( !parsingPlayer )
			{
				// Bounded AI integer stats (AI-06: declarative table)
				{
					struct StatIntField { const char *key; int *dst; int lo; int hi; int div; };
					const StatIntField kStatInts[] = {
						{ "aggression",   &stats->aggression,   1,   5, 1 },
						{ "aim",          &stats->aim,          1,   5, 1 },
						{ "evasion",      &stats->evasion,      1,   5, 1 },
						{ "hfov",         &stats->hfov,         1, 180, 1 },
						{ "intelligence", &stats->intelligence, 1,   5, 1 },
						{ "move",         &stats->move,         1,   5, 1 },
						{ "reactions",    &stats->reactions,    1,   5, 1 },
						{ "vfov",         &stats->vfov,         2, 360, 2 },
					};
					bool matched = false;
					for ( const StatIntField &sf : kStatInts )
					{
						if ( !Q_stricmp( token, sf.key ) )
						{
							matched = true;
							if ( NPC_ParseIntValue( value, n ) )
							{
								if ( n < sf.lo || n > sf.hi )
									gi.Printf( "bad %s in NPC '%s'\n", token, NPCName );
								else if ( npcEnt->NPC )
									*sf.dst = n / sf.div;
							}
							break;
						}
					}
					if ( matched ) continue;
				}

				// Non-negative AI float stats (AI-06: declarative table)
				{
					struct StatFloatField { const char *key; float *dst; bool clampVis; };
					const StatFloatField kStatFloats[] = {
						{ "earshot",       &stats->earshot,       false },
						{ "shootDistance", &stats->shootDistance, false },
						{ "vigilance",     &stats->vigilance,     false },
						{ "visrange",      &stats->visrange,      true  },
					};
					bool matched = false;
					for ( const StatFloatField &sf : kStatFloats )
					{
						if ( !Q_stricmp( token, sf.key ) )
						{
							matched = true;
							if ( NPC_ParseFloatValue( value, f ) )
							{
								if ( f < 0.0f )
									gi.Printf( "bad %s in NPC '%s'\n", token, NPCName );
								else if ( npcEnt->NPC )
								{
									*sf.dst = f;
									if ( sf.clampVis && g_entities[ENTITYNUM_WORLD].max_health && *sf.dst > g_entities[ENTITYNUM_WORLD].max_health )
										*sf.dst = g_entities[ENTITYNUM_WORLD].max_health;
								}
							}
							break;
						}
					}
					if ( matched ) continue;
				}

				// rank
				if ( !Q_stricmp( token, "rank" ) )
				{
					if ( npcEnt->NPC )
					{
						npcEnt->NPC->rank = TranslateRankName(value);
					}
					continue;
				}
			}

			// fullName / boss_name (NPC templates, UI-94)
			if ( !Q_stricmp( token, "fullName" )
				|| !Q_stricmp( token, "full_name" )
				|| !Q_stricmp( token, "boss_name" ) )
			{
				npcEnt->fullName = G_NewString( value );
				continue;
			}

			// health
			if ( !Q_stricmp( token, "health" ) )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;
				if ( n < 0 )
				{
					gi.Printf( S_COLOR_YELLOW"WARNING: bad %s in NPC '%s'\n", token, NPCName );
					continue;
				}
				if ( npcEnt->NPC )
				{
					stats->health = n;
				}
				else if ( parsingPlayer )
				{
					npcEnt->client->ps.stats[STAT_MAX_HEALTH] = npcEnt->client->pers.maxHealth = npcEnt->max_health = n;
				}
				continue;
			}

			// playerTeam (FND-100: clamp unknown names to TEAM_FREE with warning)
			if ( !Q_stricmp( token, "playerTeam" ) )
			{
				npcEnt->client->playerTeam = NPC_SanitizeTeam( NPCName, "playerTeam", value );
				continue;
			}

			// enemyTeam (FND-100: clamp unknown names to TEAM_FREE with warning)
			if ( !Q_stricmp( token, "enemyTeam" ) )
			{
				npcEnt->client->enemyTeam = NPC_SanitizeTeam( NPCName, "enemyTeam", value );
				continue;
			}

			// class
			if ( !Q_stricmp( token, "class" ) )
			{
				{
					const int classID = GetIDForString( ClassTable, value );
					if ( classID < 0 )
					{
						Com_Printf( S_COLOR_YELLOW "WARNING: NPC %s: unknown class \"%s\", taken as no class\n", NPCName, value );
						npcEnt->client->NPC_class = CLASS_NONE;
					}
					else
					{
						npcEnt->client->NPC_class = (class_t)classID;
					}
				}

				// No md3's for vehicles.
				if ( npcEnt->client->NPC_class == CLASS_VEHICLE )
				{
					if ( !npcEnt->m_pVehicle )
					{//you didn't spawn this guy right!
						Com_Printf ( S_COLOR_RED "ERROR: Tried to spawn a vehicle NPC (%s) without using NPC_Vehicle or 'NPC spawn vehicle <vehiclename>'!!!  Bad, bad, bad!  Shame on you!\n", NPCName );
						return qfalse;
					}
					md3Model = qfalse;
				}

				continue;
			}

			// Dismemberment probabilities (AI-06: declarative table)
			{
				struct DismemberField { const char *key; char *dst; };
				const DismemberField kDismemberFields[] = {
					{ "dismemberProbHead",  &npcEnt->client->dismemberProbHead },
					{ "dismemberProbArms",  &npcEnt->client->dismemberProbArms },
					{ "dismemberProbHands", &npcEnt->client->dismemberProbHands },
					{ "dismemberProbWaist", &npcEnt->client->dismemberProbWaist },
					{ "dismemberProbLegs",  &npcEnt->client->dismemberProbLegs },
				};
				bool matched = false;
				for ( const DismemberField &df : kDismemberFields )
				{
					if ( !Q_stricmp( token, df.key ) )
					{
						matched = true;
						if ( NPC_ParseIntValue( value, n ) )
						{
							if ( n < 0 )
								gi.Printf( "bad %s in NPC '%s'\n", token, NPCName );
							else if ( npcEnt->NPC )
								*df.dst = n;
						}
						break;
					}
				}
				if ( matched ) continue;
			}

	//===MOVEMENT STATS============================================================

			if ( !Q_stricmp( token, "width" ) )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;

				npcEnt->mins[0] = npcEnt->mins[1] = -n;
				npcEnt->maxs[0] = npcEnt->maxs[1] = n;
				continue;
			}

			if ( !Q_stricmp( token, "height" ) )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;

				if ( npcEnt->client->NPC_class == CLASS_VEHICLE
					&& npcEnt->m_pVehicle
					&& npcEnt->m_pVehicle->m_pVehicleInfo
					&& npcEnt->m_pVehicle->m_pVehicleInfo->type == VH_FIGHTER )
				{//a flying vehicle's origin must be centered in bbox
					npcEnt->maxs[2] = npcEnt->client->standheight = (n/2.0f);
					npcEnt->mins[2] = -npcEnt->maxs[2];
					npcEnt->s.origin[2] += (DEFAULT_MINS_2-npcEnt->mins[2])+0.125f;
					VectorCopy(npcEnt->s.origin, npcEnt->client->ps.origin);
					VectorCopy(npcEnt->s.origin, npcEnt->currentOrigin);
					G_SetOrigin( npcEnt, npcEnt->s.origin );
					gi.linkentity(npcEnt);
				}
				else
				{
					npcEnt->mins[2] = DEFAULT_MINS_2;//Cannot change
					npcEnt->maxs[2] = npcEnt->client->standheight = n + DEFAULT_MINS_2;
				}
				npcEnt->s.radius = n;
				continue;
			}

			if ( !Q_stricmp( token, "crouchheight" ) )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;

				npcEnt->client->crouchheight = n + DEFAULT_MINS_2;
				continue;
			}

			if ( !parsingPlayer )
			{
				if ( !Q_stricmp( token, "movetype" ) )
				{
					npcEnt->client->moveType = (movetype_t)MoveTypeNameToEnum(value);
					continue;
				}

				// yawSpeed
				if ( !Q_stricmp( token, "yawSpeed" ) ) {
					if ( !NPC_ParseIntValue( value, n ) ) continue;
					if ( n <= 0) {
						gi.Printf(  "bad %s in NPC '%s'\n", token, NPCName );
						continue;
					}
					if ( npcEnt->NPC )
					{
						stats->yawSpeed = ((float)(n));
					}
					continue;
				}

				// walkSpeed
				if ( !Q_stricmp( token, "walkSpeed" ) )
				{
					if ( !NPC_ParseIntValue( value, n ) ) continue;
					if ( n < 0 )
					{
						gi.Printf( S_COLOR_YELLOW"WARNING: bad %s in NPC '%s'\n", token, NPCName );
						continue;
					}
					if ( npcEnt->NPC )
					{
						stats->walkSpeed = n;
					}
					continue;
				}

				//runSpeed
				if ( !Q_stricmp( token, "runSpeed" ) )
				{
					if ( !NPC_ParseIntValue( value, n ) ) continue;
					if ( n < 0 )
					{
						gi.Printf( S_COLOR_YELLOW"WARNING: bad %s in NPC '%s'\n", token, NPCName );
						continue;
					}
					if ( npcEnt->NPC )
					{
						stats->runSpeed = n;
					}
					continue;
				}

				//acceleration
				if ( !Q_stricmp( token, "acceleration" ) )
				{
					if ( !NPC_ParseIntValue( value, n ) ) continue;
					if ( n < 0 )
					{
						gi.Printf( S_COLOR_YELLOW"WARNING: bad %s in NPC '%s'\n", token, NPCName );
						continue;
					}
					if ( npcEnt->NPC )
					{
						stats->acceleration = n;
					}
					continue;
				}

				//sex
				if ( !Q_stricmp( token, "sex" ) )
				{
					if ( npcEnt->NPC )
					{
						if ( value[0] == 'm' ) stats->sex = SEX_MALE;
						else if ( value[0] == 'n' || value[0] == 'a' ) stats->sex = SEX_NEUTRAL;
						else if ( value[0] == 'f' ) stats->sex = SEX_FEMALE;
						else if ( value[0] == 's' || value[0] == 'h' || value[0] == 't' ) stats->sex = SEX_SHEMALE;
					}
					continue;
				}
//===MISC===============================================================================
				// default behavior
				if ( !Q_stricmp( token, "behavior" ) )
				{
					if ( !NPC_ParseIntValue( value, n ) ) continue;
					if ( n < BS_DEFAULT || n >= NUM_BSTATES )
					{
						gi.Printf( S_COLOR_YELLOW"WARNING: bad %s in NPC '%s'\n", token, NPCName );
						continue;
					}
					if ( npcEnt->NPC )
					{
						npcEnt->NPC->defaultBehavior = (bState_t)(n);
					}
					continue;
				}
			}

			// Custom sound directories (AI-06: declarative table)
			{
				struct SoundDirField { const char *key; int skipMask; char **dst; };
				const SoundDirField kSoundDirs[] = {
					{ "snd",       SVF_NO_BASIC_SOUNDS,  &ci->customBasicSoundDir },
					{ "sndcombat", SVF_NO_COMBAT_SOUNDS, &ci->customCombatSoundDir },
					{ "sndextra",  SVF_NO_EXTRA_SOUNDS,  &ci->customExtraSoundDir },
					{ "sndjedi",   SVF_NO_EXTRA_SOUNDS,  &ci->customJediSoundDir },
				};
				bool matched = false;
				for ( const SoundDirField &sd : kSoundDirs )
				{
					if ( !Q_stricmp( token, sd.key ) )
					{
						matched = true;
						if ( !( npcEnt->svFlags & sd.skipMask ) )
						{
							Q_strncpyz( sound, value, sizeof( sound ) );
							patch = strstr( sound, "/" );
							if ( patch ) *patch = 0;
							*sd.dst = G_NewString( sound );
						}
						break;
					}
				}
				if ( matched ) continue;
			}

			//starting weapon
			if ( !Q_stricmp( token, "weapon" ) )
			{
				int weap = GetIDForString( WPTable, value );
				if ( weap >= WP_NONE && weap < WP_NUM_WEAPONS )
				{
					npcEnt->client->ps.weapon = weap;
					npcEnt->client->ps.stats[STAT_WEAPONS] |= ( 1 << weap );
					if ( weap > WP_NONE )
					{
						RegisterItem( FindItemForWeapon( (weapon_t)(weap) ) );	//precache the weapon
						npcEnt->client->ps.ammo[weaponData[weap].ammoIndex] = ammoData[weaponData[weap].ammoIndex].max;
					}
				}
				continue;
			}

			if ( !parsingPlayer )
			{
				//altFire
				if ( !Q_stricmp( token, "altFire" ) )
				{
					if ( !NPC_ParseIntValue( value, n ) ) continue;
					if ( npcEnt->NPC && n != 0 )
					{
						npcEnt->NPC->scriptFlags |= SCF_ALT_FIRE;
					}
					continue;
				}
			}

			//force powers
			int fp = GetIDForString( FPTable, token );
			if ( fp >= FP_FIRST && fp < NUM_FORCE_POWERS )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;
				if ( n > 5 ) n = 5;
				else if ( n < 0 ) n = 0;
				if ( n )
				{
					npcEnt->client->ps.forcePowersKnown |= ( 1 << fp );
				}
				else
				{
					npcEnt->client->ps.forcePowersKnown &= ~( 1 << fp );
				}
				npcEnt->client->ps.forcePowerLevel[fp] = n;
				continue;
			}

			//max force power
			if ( !Q_stricmp( token, "forcePowerMax" ) )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;
				npcEnt->client->ps.forcePowerMax = n;
				continue;
			}

			//force regen rate - default is 100ms
			if ( !Q_stricmp( token, "forceRegenRate" ) )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;
				npcEnt->client->ps.forcePowerRegenRate = DF3_MsToUs( n );
				continue;
			}

			//force regen amount - default is 1 (points per second)
			if ( !Q_stricmp( token, "forceRegenAmount" ) )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;
				npcEnt->client->ps.forcePowerRegenAmount = n;
				continue;
			}

			//saber name
			if ( !Q_stricmp( token, "saber" ) )
			{
				char *saberName = G_NewString( value );
				WP_SaberParseParms( saberName, &npcEnt->client->ps.saber[0] );
				if ( npcEnt->client->ps.saber[0].stylesLearned )
				{
					npcEnt->client->ps.saberStylesKnown |= npcEnt->client->ps.saber[0].stylesLearned;
				}
				if ( npcEnt->client->ps.saber[0].singleBladeStyle )
				{
					npcEnt->client->ps.saberStylesKnown |= npcEnt->client->ps.saber[0].singleBladeStyle;
				}
				continue;
			}

			//second saber name
			if ( !Q_stricmp( token, "saber2" ) )
			{
				if ( !(npcEnt->client->ps.saber[0].saberFlags&SFL_TWO_HANDED) )
				{
					char *saberName = G_NewString( value );
					WP_SaberParseParms( saberName, &npcEnt->client->ps.saber[1] );
					if ( npcEnt->client->ps.saber[1].stylesLearned )
					{
						npcEnt->client->ps.saberStylesKnown |= npcEnt->client->ps.saber[1].stylesLearned;
					}
					if ( npcEnt->client->ps.saber[1].singleBladeStyle )
					{
						npcEnt->client->ps.saberStylesKnown |= npcEnt->client->ps.saber[1].singleBladeStyle;
					}
					if ( (npcEnt->client->ps.saber[1].saberFlags&SFL_TWO_HANDED) )
					{
						WP_RemoveSaber( npcEnt, 1 );
					}
					else
					{
						npcEnt->client->ps.dualSabers = qtrue;
					}
				}
				continue;
			}

			// Saber blade properties (AI-06: unified blade-index table)
			{
				enum class BladePropKind { Color, Length, Radius };
				struct BladePropDesc { const char *prefix; int saberIdx; BladePropKind kind; };
				static constexpr BladePropDesc kBladeProps[] = {
					{ "saberColor",   0, BladePropKind::Color },
					{ "saber2Color",  1, BladePropKind::Color },
					{ "saberLength",  0, BladePropKind::Length },
					{ "saber2Length", 1, BladePropKind::Length },
					{ "saberRadius",  0, BladePropKind::Radius },
					{ "saber2Radius", 1, BladePropKind::Radius },
				};
				bool matched = false;
				for ( const BladePropDesc &bp : kBladeProps )
				{
					int bladeIdx = -1;
					const int parsed = df3_npc_parm::ParseSaberBladeKey( token, bp.prefix, bladeIdx );
					if ( parsed == 0 ) continue;
					matched = true;
					if ( parsed < 0 )
					{
						gi.Printf( S_COLOR_YELLOW"WARNING: bad %s '%s' in %s\n", bp.prefix, token, NPCName );
						break;
					}
					if ( !npcEnt->client ) break;
					saberInfo_t &saber = npcEnt->client->ps.saber[bp.saberIdx];
					const int lo = ( bladeIdx < 0 ) ? 0 : bladeIdx;
					const int hi = ( bladeIdx < 0 ) ? MAX_BLADES : ( bladeIdx + 1 );
					if ( bp.kind == BladePropKind::Color )
					{
						const saber_colors_t color = TranslateSaberColor( value );
						for ( int bi = lo; bi < hi; ++bi ) saber.blade[bi].color = color;
					}
					else if ( NPC_ParseFloatValue( value, f ) )
					{
						if ( bp.kind == BladePropKind::Length )
						{
							if ( f < 4.0f ) f = 4.0f;
							for ( int bi = lo; bi < hi; ++bi ) saber.blade[bi].lengthMax = f;
						}
						else
						{
							if ( f < 0.25f ) f = 0.25f;
							for ( int bi = lo; bi < hi; ++bi ) saber.blade[bi].radius = f;
						}
					}
					break;
				}
				if ( matched ) continue;
			}

			//starting saber style
			if ( !Q_stricmp( token, "saberStyle" ) )
			{
				if ( !NPC_ParseIntValue( value, n ) ) continue;
				if ( n > SS_STAFF ) n = SS_STAFF;
				else if ( n < SS_FAST ) n = SS_FAST;
				if ( n )
				{
					npcEnt->client->ps.saberStylesKnown |= ( 1 << n );
				}
				else
				{
					npcEnt->client->ps.saberStylesKnown &= ~( 1 << n );
				}
				npcEnt->client->ps.saberAnimLevel = n;
				if ( parsingPlayer )
				{
					cg.saberAnimLevelPending = n;
				}
				continue;
			}

			if ( !Q_stricmp( token, "flags" ) )
			{
				static constexpr int kFlagBits[] = {
					NPCAI_HEAL_ROSH, NPCAI_ROSH, NPCAI_BOSS_CHARACTER, NPCAI_SUBBOSS_CHARACTER,
					SCF_DONT_FIRE, SCF_NO_GROUPS, SCF_NO_FORCE, SCF_DONT_FLEE, SCF_IGNORE_ALERTS,
					FL_SHIELDED, FL_NO_KNOCKBACK,
				};
				df3_npc_parm::ParseNpcFlagList( value, [&]( const df3_npc_parm::NpcFlagEntry &e ) {
					const int bit = kFlagBits[e.flagId];
					if ( e.target == df3_npc_parm::FlagTarget::AiFlags )
					{
						if ( npcEnt->NPC ) npcEnt->NPC->aiFlags |= bit;
					}
					else if ( e.target == df3_npc_parm::FlagTarget::ScriptFlags )
					{
						if ( npcEnt->NPC ) npcEnt->NPC->scriptFlags |= bit;
					}
					else
					{
						npcEnt->flags |= bit;
					}
				} );
				continue;
			}

			if ( !parsingPlayer )
			{
				gi.Printf( "WARNING: unknown keyword '%s' while parsing '%s'\n", token, NPCName );
			}
		}
#ifdef _WIN32
#pragma endregion
#endif
	}

	ci->infoValid = qfalse;

/*
Ghoul2 Insert Start
*/
	if ( !md3Model )
	{
		npcEnt->weaponModel[0] = -1;
		if ( Q_stricmp( "player", playerModel ) == 0 )
		{//set the model from the console cvars
			Game_InitPlayerFromCvars( npcEnt );
			//now set the weapon, etc.
			G_MatchPlayerWeapon( npcEnt );
			//NPC->NPC->aiFlags |= NPCAI_MATCHPLAYERWEAPON;//FIXME: may not always want this
		}
		else
		{//do a normal model load

			// If this is a vehicle, set the model name from the vehicle type array.
			if ( npcEnt->client->NPC_class == CLASS_VEHICLE )
			{
				int iVehIndex = BG_VehicleGetIndex( npcEnt->NPC_type );
				Q_strncpyz(customSkin, "default");	// Ignore any custom skin that may have come from the NPC File
				Q_strncpyz( playerModel, g_vehicleInfo[iVehIndex].model, sizeof(playerModel));
				if ( g_vehicleInfo[iVehIndex].skin && g_vehicleInfo[iVehIndex].skin[0] )
				{
					bool	forceSkin = false;

					// Iterate Over All Possible Skins
					//---------------------------------
					std::vector<std::string>	skinarray;
					std::string_view			remaining(g_vehicleInfo[iVehIndex].skin);
					while (!remaining.empty())
					{
						size_t sep = remaining.find('|');
						std::string_view token = (sep == std::string_view::npos) ? remaining : remaining.substr(0, sep);
						if (!token.empty())
						{
							std::string skinName(token);
							if (npcEnt->soundSet && npcEnt->soundSet[0] && Q_stricmp(skinName.c_str(), npcEnt->soundSet)==0)
							{
								forceSkin = true;
							}
							skinarray.push_back(std::move(skinName));
						}
						if (sep == std::string_view::npos)
						{
							break;
						}
						remaining.remove_prefix(sep + 1);
					}

					// Soundset Is The Designer Set Way To Supply A Skin
					//---------------------------------------------------
					if (forceSkin)
					{
						Q_strncpyz( customSkin, npcEnt->soundSet, sizeof(customSkin));
					}

					// Otherwise Choose A Random Skin
					//--------------------------------
					else if (!skinarray.empty())
					{
						if (npcEnt->soundSet && npcEnt->soundSet[0])
						{
							gi.Printf(S_COLOR_RED"WARNING: Unable to use skin (%s)", npcEnt->soundSet);
						}
						Q_strncpyz( customSkin, skinarray[Q_irand(0, static_cast<int>(skinarray.size())-1)].c_str(), sizeof(customSkin));
					}
					if (npcEnt->soundSet && gi.bIsFromZone(npcEnt->soundSet, TAG_G_ALLOC)) {
						gi.Free(npcEnt->soundSet);
					}
					npcEnt->soundSet = nullptr; // clear the pointer
				}
			}

			G_SetG2PlayerModel( npcEnt, playerModel, customSkin, surfOff, surfOn );
		}
	}
/*
Ghoul2 Insert End
*/
	if(	NPCsPrecached )
	{//Spawning in after initial precache, our models are precached, we just need to set our clientInfo
		CG_RegisterClientModels( npcEnt->s.number );
		CG_RegisterNPCCustomSounds( ci );
		//CG_RegisterNPCEffects( NPC->client->playerTeam );
	}

	return qtrue;
}

void NPC_LoadParms( void )
{
	s_npcCatalog.Clear();

	std::vector<char> listBuf( 65536, '\0' );
	const int fileCnt = gi.FS_GetFileList( "template/npcs", ".dfscript", listBuf.data(), (int)listBuf.size() );
	const char *holdChar = listBuf.data();
	int nameLen = 0;

	for ( int i = 0; i < fileCnt; i++, holdChar += nameLen + 1 )
	{
		char *buffer = nullptr;
		nameLen = (int)strlen( holdChar );
		const char *path = va( "template/npcs/%s", holdChar );
		const int len = gi.FS_ReadFile( path, (void **)&buffer );
		if ( len < 0 || !buffer )
		{
			gi.Printf( "NPC_LoadParms: error reading file %s\n", path );
			continue;
		}
		std::string err;
		const bool ok = s_npcCatalog.LoadFromDfscript( buffer, (size_t)len, path, "templates", err );
		gi.FS_FreeFile( buffer );
		if ( !ok )
		{
			G_Error( "NPC_LoadParms: invalid .dfscript %s: %s", path, err.c_str() );
		}
	}
}
