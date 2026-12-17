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

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// ACADEMY'S TEXT, by the owner's decisions of 15 September. This pair held no
// lock at all - g_roff.h has been shared since ARC-56 and already carries the
// v2 fields - but it held FOUR questions, and only the first was visible before
// the whole diff was read. All four are answered "Academy":
//
//   THE sound NOTETRACK. Outcast always played it at a POINT; Academy plays it
//   at a point only for ET_MOVER and hands everything else to G_SoundOnEnt, so
//   the sound rides the entity.
//
//   gi.linkentity EVERY FRAME, at the end of G_Roff. Outcast never relinked a
//   ROFF-driven entity, so its collision and its PVS position stayed where the
//   entity was before the path started.
//
//   TieFighterThink AND TieBomberThink now get EvaluateTrajectory even though
//   they have a think function, where Outcast gave it only to entities without
//   one. Reachable in Outcast: g_breakable.cpp hangs thinkF_TieFighterThink on
//   any misc_model_breakable whose model is tie_fighter.md3. TieBomberThink is
//   assigned nowhere in src/game/jo, so that half is dead there.
//
//   ALL NOTES ON A FRAME, not just the first. Outcast fired the note at
//   mStartNote and stopped. THIS ONE COSTS NOTHING AND IT WAS MEASURED, not
//   assumed: of the 160 .rof files in the asset tree, not one has a frame
//   carrying more than one note (scripts/roffnotes.py), and only three carry
//   note tracks at all - all three Academy camera paths.
//
// Two more differences are inert, and each was checked rather than waved past:
//
//   G_InitRoff now returns qfalse for a version that is neither 1 nor 2, where
//   Outcast treated anything not 1 as 2. Unreachable: DF3_RoffParse already
//   rejects every other version with DF3_ROFF_BAD_VERSION, and G_LoadRoff bails
//   on a failed parse before G_InitRoff is called.
//
//   g_bCollidableRoffs, the cvar this file defines, is READ NOWHERE - not in
//   Academy either. g_main.cpp writes it to qfalse and nothing ever looks. It
//   is kept because removing a name is a separate decision, not because it does
//   anything.
//
// cg_media.h, which Academy's copy included, is gone: nothing here touches cg
// or cgs, and an unused cgame header is exactly what made lane a50 red once.
//
// Outcast's precompiled-header include, g_headers.h, is gone; Academy has no
// equivalent of it.
#include "sim/g_local.h"
#include "sim/g_roff.h"
#include "sim/Q3_Interface.h"
#include "cgame/cg_local.h"
#include "cgame/cam_spline.h"
#include "sim/g_functions.h"
#include "asset/dfo_anim.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>


// The list of precached ROFFs
roff_list_t	roffs[MAX_ROFFS];
int			num_roffs = 0;

// Defined because Academy defines it and g_main.cpp assigns it. Nothing reads
// it in either game - see the head of this file.
qboolean g_bCollidableRoffs = qfalse;

void G_ResetRoffs( void )
{
	G_FreeRoffs();
	memset( roffs, 0, sizeof( roffs ) );
	num_roffs = 0;
	g_bCollidableRoffs = qfalse;
}

extern void	G_TaskIDComplete( gentity_t *ent, taskID_t taskType );


static void G_RoffNotetrackCallback( gentity_t *ent, const char *notetrack)
{
	int i = 0, r = 0, r2 = 0, objectID = 0, anglesGathered = 0, posoffsetGathered = 0;
	char type[256];
	char argument[512];
	char addlArg[512];
	char errMsg[256];
	char t[64];
	char teststr[256];
	int addlArgs = 0;
	vec3_t parsedAngles, parsedOffset, useAngles, useOrigin, forward, right, up;

	if (!ent || !notetrack)
	{
		return;
	}

	//////////////////////////////////////////////////////////////////////////////////////////////////////////
	//Supported notetrack types:	effect, sound, USE, loop
	//
	//General notetrack format:		<type> <argument> [additionalArguments]
	//Note: <> denote required argument, [] denote optional argument, | denotes argument choices
	//
	//Examples:
	//effect notetrack format:		effect <relative_effectfilepath.efx> [originOffset] [rotationOffset]
	//					notetrack = "effect effects/explosion1.efx 0+0+64 0-0-1";
	//'effect' notes:
	//		(1) the '+' and '-' are delimiters and not positive/negative signs; e.g., negative origin offset would be: -10+-20+-10
	//		(2) angles are expected to be from 0 to 360, i.e., no negative angles.
	//		(3) optional additional argument for rotationOffset requires the originOffset preceding it.
	//
	//
	//sound notetrack format:		sound <relative_soundfilepath.ext>
	//					notetrack =	"sound sound/vehicles/tie/flyby2.mp3";
	//'sound' notes:
	//		(1) supported sound file formats are: .mp3, .wav
	//
	//
	//USE notetrack format:			USE <relative_scriptfilepath_noExt>
	//					notetrack = "USE shuttlemap/shuttletakeoff";
	//
	//
	//loop notetrack format:		loop <rof> < absolute | relative >
	//								loop <sfx> < relative_soundfilepath.ext | kill >
	//					notetrack = "loop rof absolute";
	//					notetrack = "loop rof relative";
	//					notetrack = "loop sfx sound/vehicles/tie/loop.wav";
	//					notetrack = "loop sfx kill";
	//'loop rof' notes:
	//		(1) absolute ==> reset rof to original delta position/rotation world location before looping.
	//		(2) relative ==> reset rof to original delta position/rotation at current location before looping.
	//'loop sfx' notes:
	//		(1) adds a sound to be looped which gets assigned to the entitystate's loopSound parameter.
	//		(2) addlArg 'kill' -- kills the looping sound by setting entitystate's loopSound equal to zero.
	//
	//////////////////////////////////////////////////////////////////////////////////////////////////////////

	while (notetrack[i] && notetrack[i] != ' ')
	{
		type[i] = notetrack[i];
		i++;
	}

	type[i] = '\0';

	if (notetrack[i] != ' ')
	{ //didn't pass in a valid notetrack type, or forgot the argument for it
		return;
	}

	i++;

	while (notetrack[i] && notetrack[i] != ' ')
	{
		if (notetrack[i] != '\n' && notetrack[i] != '\r')
		{ //don't read line ends for an argument
			argument[r] = notetrack[i];
			r++;
		}
		i++;
	}
	argument[r] = '\0';

	if (!r)
	{
		return;
	}

	if (notetrack[i] == ' ')
	{ //additional arguments...
		addlArgs = 1;

		i++;
		r = 0;
		while (notetrack[i])
		{
			addlArg[r] = notetrack[i];
			r++;
			i++;
		}
		addlArg[r] = '\0';
	}

	if (strcmp(type, "effect") == 0)
	{
		if (!addlArgs)
		{
			VectorClear(parsedOffset);
			goto defaultoffsetposition;
		}

		i = 0;

		while (posoffsetGathered < 3)
		{
			r = 0;
			while (addlArg[i] && addlArg[i] != '+' && addlArg[i] != ' ')
			{
				t[r] = addlArg[i];
				r++;
				i++;
			}
			t[r] = '\0';
			i++;
			if (!r)
			{ //failure...
				VectorClear(parsedOffset);
				i = 0;
				goto defaultoffsetposition;
			}
			parsedOffset[posoffsetGathered] = Q_atof(t);
			posoffsetGathered++;
		}

		if (posoffsetGathered < 3)
		{
			Com_sprintf(errMsg, "Offset position argument for 'effect' type is invalid.");
			goto functionend;
		}

		i--;

		if (addlArg[i] != ' ')
		{
			addlArgs = 0;
		}

defaultoffsetposition:

		r = 0;
		if (argument[r] == '/')
		{
			r++;
		}
		while (argument[r] && argument[r] != '/')
		{
			teststr[r2] = argument[r];
			r2++;
			r++;
		}
		teststr[r2] = '\0';

		if (r2 && strstr(teststr, "effects"))
		{ //get rid of the leading "effects" since it's auto-inserted
			r++;
			r2 = 0;

			while (argument[r])
			{
				teststr[r2] = argument[r];
				r2++;
				r++;
			}
			teststr[r2] = '\0';

			Q_strncpyz(argument, teststr);
		}

		objectID = G_EffectIndex(argument);
		r = 0;

		if (objectID)
		{
			if (addlArgs)
			{ //if there is an additional argument for an effect it is expected to be XANGLE-YANGLE-ZANGLE
				i++;
				while (anglesGathered < 3)
				{
					r = 0;
					while (addlArg[i] && addlArg[i] != '-')
					{
						t[r] = addlArg[i];
						r++;
						i++;
					}
					t[r] = '\0';
					i++;

					if (!r)
					{ //failed to get a new part of the vector
						anglesGathered = 0;
						break;
					}

					parsedAngles[anglesGathered] = Q_atof(t);
					anglesGathered++;
				}

				if (anglesGathered)
				{
					VectorCopy(parsedAngles, useAngles);
				}
				else
				{ //failed to parse angles from the extra argument provided...
					VectorCopy(ent->s.apos.trBase, useAngles);
				}
			}
			else
			{ //if no constant angles, play in direction entity is facing
				VectorCopy(ent->s.apos.trBase, useAngles);
			}

			AngleVectors(useAngles, forward, right, up);

			VectorCopy(ent->s.pos.trBase, useOrigin);

			//forward
			useOrigin[0] += forward[0]*parsedOffset[0];
			useOrigin[1] += forward[1]*parsedOffset[0];
			useOrigin[2] += forward[2]*parsedOffset[0];

			//right
			useOrigin[0] += right[0]*parsedOffset[1];
			useOrigin[1] += right[1]*parsedOffset[1];
			useOrigin[2] += right[2]*parsedOffset[1];

			//up
			useOrigin[0] += up[0]*parsedOffset[2];
			useOrigin[1] += up[1]*parsedOffset[2];
			useOrigin[2] += up[2]*parsedOffset[2];

			if (g_developer->integer)
			{
				Com_Printf(S_COLOR_GREEN "NoteTrack:  \"%s\"\n", notetrack);
			}

			G_PlayEffect(objectID, useOrigin, useAngles);
		}
	}
	else if (strcmp(type, "sound") == 0)
	{
		if (g_developer->integer)
		{
			Com_Printf(S_COLOR_GREEN "NoteTrack:  \"%s\"\n", notetrack);
		}

		//check for eType and play the sound
		if (ent->s.eType == ET_MOVER)
		{
			objectID = cgi_S_RegisterSound(argument);
			cgi_S_StartSound(ent->s.pos.trBase, ent->s.number, CHAN_BODY, objectID);
		}
		else
		{
			G_SoundOnEnt(ent, CHAN_BODY, argument);
		}
	}
	else if (strcmp(type, "USE") == 0)
	{
		//try to cache the script
		Df3Game()->PrecacheScript(argument);

		if (g_developer->integer)
		{
			Com_Printf(S_COLOR_GREEN "NoteTrack:  \"%s\"\n", notetrack);
		}

		//run the IBI script
		Df3Game()->RunScript(ent, argument);
	}
	else if (strcmp(type, "loop") == 0)
	{
		if (strcmp(argument, "rof") == 0)
		{
			if (strcmp(addlArg, "absolute") == 0)
			{
				VectorClear(ent->pos1);
				VectorClear(ent->pos2);

				VectorClear(ent->currentOrigin);
				VectorClear(ent->currentAngles);

				VectorClear(ent->s.pos.trBase);
				VectorClear(ent->s.apos.trBase);

				VectorClear(ent->s.origin2);
				VectorClear(ent->s.angles2);
			}
			else if (strcmp(addlArg, "relative") == 0)
			{
				VectorCopy(ent->s.origin2, ent->s.pos.trBase);
				VectorCopy(ent->s.origin2, ent->currentOrigin);
				VectorCopy(ent->s.angles2, ent->s.apos.trBase);
				VectorCopy(ent->s.angles2, ent->currentAngles);
			}
			else
			{
				Com_sprintf(errMsg, "Invalid additional argument <%s> for type 'loop rof'", addlArg);
				goto functionend;
			}

			// Start the ROFF from the beginning (MDL-07: refresh start pose & reset continuous clock)
			VectorCopy( ent->currentOrigin, ent->pos1 );
			VectorCopy( ent->currentAngles, ent->pos2 );
			ent->roff_ctr = 0;

			// Let the ROFF playing start
			ent->next_roff_time = level.time;

			//Re-link entity
			gi.linkentity(ent);

			if (g_developer->integer)
			{
				Com_Printf(S_COLOR_GREEN "NoteTrack:  \"%s\"\n", notetrack);
			}

			// Re-apply the ROFF on next tick (avoid recursive re-entry at t=0)
			return;
		}
		else if (strcmp(argument, "sfx") == 0)
		{
			//check additional argument for relative sound path
			r = 0;
			r2 = 0;

			if (addlArg[r] == '/')
			{
				r++;
			}
			while (addlArg[r] && addlArg[r] != '/')
			{
				teststr[r2] = addlArg[r];
				r2++;
				r++;
			}
			teststr[r2] = '\0';

			if (r2 && strstr(teststr, "kill"))
			{ // kill the looping sound
				ent->s.loopSound = 0;
				if (g_developer->integer)
				{
					Com_Printf(S_COLOR_GREEN "NoteTrack:  \"%s\"\n", notetrack);
				}
			}
			else if (r2 && strstr(teststr, "sound"))
			{ // OK... we should have a relative sound path
				//try to register the sound and add it to the entitystate loopSound parameter
				if (ent->s.eType == ET_MOVER)
				{
					objectID = cgi_S_RegisterSound(addlArg);
					if (objectID)
					{
						ent->s.loopSound = objectID;
						if (g_developer->integer)
						{
							Com_Printf(S_COLOR_GREEN "NoteTrack:  \"%s\"\n", notetrack);
						}
					}
					else
					{
						ent->s.loopSound = 0;
						Com_sprintf(errMsg, "cgi_S_RegisterSound(%s) failed to return a valid sfxHandle_t for additional argument. Setting 'loopSound' to 0.", addlArg);
						goto functionend;
					}
				}
				else
				{
					ent->s.loopSound = G_SoundIndex(addlArg);
					if (g_developer->integer)
					{
						Com_Printf(S_COLOR_GREEN "NoteTrack:  \"%s\"\n", notetrack);
					}
				}
			}
			else
			{
				Com_sprintf(errMsg, "Invalid additional argument <%s> for type 'loop sfx'", addlArg);
				goto functionend;
			}
		}
		else
		{
			Com_sprintf(errMsg, "Invalid argument <%s> for type 'loop' notetrack.", argument);
			goto functionend;
		}
	}
	//else if ...
	else
	{
		if (type[0])
		{
			Com_Printf(S_COLOR_YELLOW"Warning: \"%s\" is an invalid ROFF NoteTrack function\n", type);
		}
		else
		{
			Com_Printf(S_COLOR_YELLOW"Warning: NoteTrack is missing function and/or arguments\n");
		}
	}

	return;

functionend:
	Com_Printf(S_COLOR_RED"Type-specific NoteTrack error: %s\n", errMsg);
	return;
}




//-------------------------------------------------------
// G_FreeRoff
//
// Deletes all .ROF files from memory
//-------------------------------------------------------

// Runtime continuous playback state per entity (kept outside gentity_t so save format stays unchanged, MDL-07).
struct entRoffRuntime_t
{
	int64_t	startTimeUs;
	float	lastSampleSec;
	vec3_t	startOrigin;
	vec3_t	startAngles;
	int		roffId;
	bool	active;
};

static entRoffRuntime_t s_entRoff[MAX_GENTITIES];

static void G_FreeRoff(int index)
{
	if ( roffs[index].clip )
	{
		delete roffs[index].clip;
		roffs[index].clip = nullptr;
	}
}

static qboolean G_InitRoffFromDfoClip( const char *keyName, dfo_anim::Clip &&clip )
{
	if ( clip.tracks.empty() )
		return qfalse;
	const Df2DfoTrack &tr = clip.tracks[0];
	const size_t nKeys = tr.times.size();
	if ( nKeys < 2 )
		return qfalse;

	const int count = (int)std::min<size_t>(
		clip.frames > 0 ? (size_t)clip.frames : ( nKeys - 1 ),
		nKeys - 1 );
	if ( count <= 0 )
		return qfalse;

	const float fps = ( clip.fps > 0.0f ) ? clip.fps : 20.0f;
	const int frameTimeMs = std::max( 1, (int)std::lround( 1000.0f / fps ) );
	const float durSec = ( clip.duration > 0.0f )
		? clip.duration
		: std::max( 0.001f, tr.times.back() - tr.times.front() );

	roffs[num_roffs].fileName    = G_NewString( keyName );
	roffs[num_roffs].type        = 2;
	roffs[num_roffs].frames      = count;
	roffs[num_roffs].clip        = new dfo_anim::Clip( std::move( clip ) );
	roffs[num_roffs].mFrameTime  = DF3_MsToUs( frameTimeMs );
	roffs[num_roffs].mDurationUs = std::max<int64_t>( 1, (int64_t)std::llround( (double)durSec * 1000000.0 ) );
	roffs[num_roffs].mLerp       = fps;
	return qtrue;
}

//-------------------------------------------------------
// G_LoadRoff
//
// Loads and caches a .dfo ROFF animation clip (kClipRoff).
//-------------------------------------------------------

int G_LoadRoff( const char *fileName )
{
	char	key[MAX_QPATH];
	byte	*data = nullptr;
	int		len = -1, i, roff_id = 0;

	if ( !fileName || !fileName[0] )
		return 0;

	if ( num_roffs >= MAX_ROFFS )
	{
		Com_Printf( S_COLOR_RED"MAX_ROFFS count exceeded.  Skipping load of ROFF '%s'\n", fileName );
		return roff_id;
	}

	// Normalize cache key (strip optional .rof / .dfo extension).
	std::string stem( fileName );
	for ( char &c : stem )
		if ( c == '\\' ) c = '/';
	if ( stem.size() > 4 && Q_stricmp( stem.c_str() + stem.size() - 4, ".rof" ) == 0 )
		stem.resize( stem.size() - 4 );
	else if ( stem.size() > 4 && Q_stricmp( stem.c_str() + stem.size() - 4, ".dfo" ) == 0 )
		stem.resize( stem.size() - 4 );

	Com_sprintf( key, "script/%s.dfo", stem.c_str() );

	// See if already precached
	for ( i = 0; i < num_roffs; i++ )
	{
		if ( Q_stricmp( key, roffs[i].fileName ) == 0 )
			return i + 1;
	}

	// Try DF3 data/ layout ("script/<name>.dfo"), then fallback ("scripts/<name>.dfo").
	const char *candidates[2];
	char altPath[MAX_QPATH];
	Com_sprintf( altPath, "%s/%s.dfo", DF3_SCRIPT_DIR, stem.c_str() );
	candidates[0] = key;
	candidates[1] = altPath;

	const char *openedPath = key;
	for ( int c = 0; c < 2; c++ )
	{
		len = gi.FS_ReadFile( candidates[c], (void **)&data );
		if ( len > 0 && data )
		{
			openedPath = candidates[c];
			break;
		}
		if ( data )
		{
			gi.FS_FreeFile( data );
			data = nullptr;
		}
	}

	if ( len <= 0 || !data )
	{
		Com_Printf( S_COLOR_RED"Could not open ROFF .dfo '%s'\n", fileName );
		return roff_id;
	}

	dfo_anim::Clip clip;
	std::vector<std::string> warnings;
	std::string err;
	if ( !dfo_anim::Clip::FromBytes( data, (size_t)len, clip, warnings, err, openedPath ) )
	{
		Com_Printf( S_COLOR_RED"Invalid ROFF .dfo '%s': %s\n", openedPath, err.c_str() );
	}
	else if ( G_InitRoffFromDfoClip( key, std::move( clip ) ) )
	{
		roff_id = ++num_roffs;
	}
	else
	{
		Com_Printf( S_COLOR_RED"Invalid ROFF clip tracks in '%s'\n", openedPath );
	}

	gi.FS_FreeFile( data );
	return roff_id;
}


void G_FreeRoffs(void)
{
	while(num_roffs) {
		G_FreeRoff(num_roffs - 1);
		num_roffs--;
	}
	memset( s_entRoff, 0, sizeof( s_entRoff ) );
}


//-------------------------------------------------------
// G_Roff
//
// Continuously samples the entity's .dfo kClipRoff animation clip
// every server tick (MDL-07 / ANI-03: no 100 ms stepping).
//-------------------------------------------------------

void G_Roff( gentity_t *ent )
{
	if ( !ent->next_roff_time )
	{
		return;
	}

	if ( ent->next_roff_time > level.time )
	{
		return;
	}

	const int roff_id = G_LoadRoff( ent->roff );
	if ( !roff_id )
	{
		return;
	}

	const roff_list_t *roff = &roffs[ roff_id - 1 ];
	if ( !roff->clip )
	{
		return;
	}

	const int entNum = ent->s.number;
	if ( entNum < 0 || entNum >= MAX_GENTITIES )
	{
		return;
	}

	entRoffRuntime_t &st = s_entRoff[entNum];
	if ( ent->roff_ctr == 0 || !st.active || st.roffId != roff_id )
	{
		st.active = true;
		st.roffId = roff_id;
		st.lastSampleSec = -1.0f;
		if ( ent->roff_ctr == 0 )
		{
			st.startTimeUs = ent->next_roff_time;
			VectorCopy( ent->pos1, st.startOrigin );
			VectorCopy( ent->pos2, st.startAngles );
		}
		else
		{
			// Resumed from a saved game mid-clip: reconstruct continuous start time.
			st.startTimeUs = level.time - (int64_t)ent->roff_ctr * roff->mFrameTime;
			VectorCopy( ent->currentOrigin, st.startOrigin );
			VectorCopy( ent->currentAngles, st.startAngles );
		}
	}

	const float elapsedSec = std::max( 0.0f, (float)DF3_UsToSec( level.time - st.startTimeUs ) );
	df3_cam::RoffSample sample{};
	if ( !df3_cam::SampleRoffClip( *roff->clip, elapsedSec, sample ) )
	{
		st.active = false;
		ent->next_roff_time = 0;
		return;
	}

	// Process any notetracks whose timestamps fell in (lastSampleSec, elapsedSec].
	std::vector<const char *> notes;
	df3_cam::CollectRoffNotesInWindow( *roff->clip, st.lastSampleSec, elapsedSec, notes );
	st.lastSampleSec = elapsedSec;
	for ( const char *nt : notes )
	{
		G_RoffNotetrackCallback( ent, nt );
		// A "loop rof" notetrack resets ent->roff_ctr to 0 and returns early.
		if ( ent->roff_ctr == 0 )
		{
			st.active = false;
			return;
		}
	}

	vec3_t curOrigin, curAngles;
	VectorAdd( st.startOrigin, sample.posDelta, curOrigin );
	VectorAdd( st.startAngles, sample.rotDelta, curAngles );

	if ( ent->client )
	{
		VectorCopy( curAngles, ent->s.apos.trBase );
		ent->s.apos.trTime = level.time;
		ent->s.apos.trType = TR_INTERPOLATE;
		VectorCopy( curAngles, ent->client->ps.viewangles );
		VectorCopy( curAngles, ent->currentAngles );
		VectorCopy( curAngles, ent->s.angles );
		if ( ent->NPC )
		{
			ent->NPC->desiredYaw = curAngles[YAW];
		}

		VectorCopy( curOrigin, ent->s.pos.trBase );
		ent->s.pos.trTime = level.time;
		ent->s.pos.trType = TR_INTERPOLATE;
		VectorCopy( curOrigin, ent->client->ps.origin );
		VectorCopy( curOrigin, ent->currentOrigin );
	}
	else
	{
		VectorCopy( curAngles, ent->s.apos.trBase );
		VectorCopy( sample.angVel, ent->s.apos.trDelta );
		ent->s.apos.trTime = level.time;
		ent->s.apos.trType = sample.finished ? TR_STATIONARY : TR_LINEAR;
		VectorCopy( curAngles, ent->pos2 );
		VectorCopy( curAngles, ent->currentAngles );

		VectorCopy( curOrigin, ent->s.pos.trBase );
		VectorCopy( sample.vel, ent->s.pos.trDelta );
		ent->s.pos.trTime = level.time;
		ent->s.pos.trType = sample.finished ? TR_STATIONARY : TR_LINEAR;
		VectorCopy( curOrigin, ent->pos1 );
		VectorCopy( curOrigin, ent->currentOrigin );

		ent->alt_fire = qtrue;
	}

	const int curFrame = std::clamp( (int)std::floor( elapsedSec * roff->mLerp ) + 1, 1, std::max( 1, roff->frames ) );
	ent->roff_ctr = curFrame;

	// Link every tick so spatial queries & visibility stay exact (MDL-07).
	gi.linkentity( ent );

	if ( sample.finished )
	{
		st.active = false;
		ent->next_roff_time = 0;
		VectorClear( ent->s.pos.trDelta );
		VectorClear( ent->s.apos.trDelta );
		G_TaskIDComplete( ent, TID_MOVE_NAV );
		return;
	}

	// Re-evaluate continuously on the very next server tick (eliminates 100 ms stepping).
	ent->next_roff_time = level.time;
}
