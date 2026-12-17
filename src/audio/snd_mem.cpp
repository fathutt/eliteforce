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

// snd_mem.c: sound caching
#include "../server/exe_headers.h"

#include "snd_local.h"
#include "snd_codec.h"
#include "platform/openal/al_sound.h"
#include "../core/wav_parse.h"

#include <string>
#include <vector>

/*
===============================================================================

WAV loading

===============================================================================
*/

extern sfx_t		s_knownSfx[];
extern	int			s_numSfx;

extern cvar_t		*s_lip_threshold_1;
extern cvar_t		*s_lip_threshold_2;
extern cvar_t		*s_lip_threshold_3;
extern cvar_t		*s_lip_threshold_4;

/*
============
GetWavinfo

The walk is in src/core/wav_parse.h now: a pointer, a length, no file
globals, and chunk arithmetic in 64 bits. See the long note at the top of that
header for the four things measured on what used to be here - a read past the
end of a four-byte file, a division by a bit depth of nought, a signed overflow
that left the cursor BELOW the buffer, and a sample count taken from the header
and compared with nothing.

WHAT WENT WITH IT. DumpChunks, which walked the file with no bound at all and
was reachable only from a commented-out line; and a loop-length check that sat
below a memset of this whole struct and above the only assignment to that field,
so it could not fire once.
============
*/
wavinfo_t GetWavinfo( const char *name, byte *wav, int wavlength )
{
	wavinfo_t		info;
	df3WavInfo_t	parsed;
	df3WavResult_t	result;

	memset( &info, 0, sizeof( info ) );

	result = DF3_WavParse( (const unsigned char *)wav, wavlength, &parsed );
	if ( result != DF3_WAV_OK ) {
		Com_Printf( S_COLOR_YELLOW "sound %s was not loaded: %s\n",
			name, DF3_WavReason( result ) );
		return info;
	}

	info.format		= parsed.format;
	info.rate		= parsed.rate;
	info.width		= parsed.width;
	info.channels	= parsed.channels;
	info.samples	= parsed.samples;
	info.dataofs	= parsed.dataofs;

	return info;
}


// Upload decoded mono 16-bit PCM at its native sample rate directly to OpenAL
// (SND-12; OpenAL Soft handles resampling natively without load-time sinc cost).
static qboolean S_UploadMono16Buffer( sfx_t *sfx, const short *pcm, int frames, int rate )
{
	if ( frames <= 0 || rate <= 0 || !pcm )
		return qfalse;

	const uint32_t buf = df3::al::CreateBufferMono16( pcm, frames, rate );
	if ( !buf )
		return qfalse;

	sfx->alBuffer              = buf;
	sfx->iSampleRate           = rate;
	sfx->iSoundLengthInSamples = frames;
	sfx->iAlBufferBytes        = frames * (int)sizeof( int16_t );
	SND_AccountAlBuffer( sfx->iAlBufferBytes, sfx );
	return qtrue;
}

// R_CheckMP3s and S_MP3_CalcVols_f lived here: a console command that walked
// sound/ and rewrote every .mp3 in place to carry an ID3v1 comment holding its
// peak volume and unpacked size. Raven's own tool wrote that tag and this
// re-created it, and nothing outside this project has ever read it. The
// replacement decoder answers both questions directly, so the tag is gone and
// so is the command that maintained it.





// adjust filename for foreign languages and WAV/MP3 issues.
//
// returns qfalse if failed to load, else fills in *pData
//
extern	cvar_t	*com_buildScript;
// The extension swaps below write three characters and a terminator over the
// last three characters of the name, so the destination is four bytes wide and
// the size is sizeof("mp3") rather than anything about psFilename. That is
// worth spelling out: this function takes a char * and cannot know how big the
// buffer is, which is why these are the only six string copies in the tree that
// the size-carrying overloads in q_string.h could not take. The arithmetic is
// what makes them safe, not the buffer.
// Sound files are asked for by one name and can be on disk under several. The
// extension in the request is not the truth about the format - the header is,
// and S_CodecSniff reads it - so this only has to find the file.
//
// Ogg is tried last, so an installation that has both keeps whichever the
// retail data shipped and only reaches a replacement when there is nothing else.
static void S_TryExtension( char *psFilename, int iNameStrlen, const char *psExt3 )
{
	psFilename[iNameStrlen-3] = psExt3[0];
	psFilename[iNameStrlen-2] = psExt3[1];
	psFilename[iNameStrlen-1] = psExt3[2];
}

static qboolean S_LoadSound_FileLoadAndNameAdjuster(char *psFilename, byte **pData, int *piSize, int iNameStrlen, qboolean bProbe = qfalse)
{
	// bProbe: find the file the same way and say whether it is there, reading
	// nothing - S_SoundFileFound, for a game with the sound off. DET-04.
	*pData = nullptr;
	bool found = false;
	auto tryRead = [&]() -> bool {
		if ( bProbe ) {
			*piSize = FS_ReadFile( psFilename, nullptr );
			return *piSize > 0;
		}
		*piSize = FS_ReadFile( psFilename, (void **)pData );
		return *pData != nullptr;
	};

	char *psVoice = strstr(psFilename,"chars");
	if (psVoice)
	{
		// cache foreign voices...
		//
		if (com_buildScript->integer)
		{
			fileHandle_t hFile;
			//German
			memcpy(psVoice,"chr_d",5);	// same number of letters as "chars"
			FS_FOpenFileRead(psFilename, &hFile, qfalse);		//cache the wav
			if (!hFile)
			{
				Q_strncpyz(&psFilename[iNameStrlen-3],"mp3",sizeof("mp3"));		//not there try mp3
				FS_FOpenFileRead(psFilename, &hFile, qfalse);	//cache the mp3
			}
			if (hFile)
			{
				FS_FCloseFile(hFile);
			}
			Q_strncpyz(&psFilename[iNameStrlen-3],"wav",sizeof("wav"));	//put it back to wav

			//French
			memcpy(psVoice,"chr_f",5);	// same number of letters as "chars"
			FS_FOpenFileRead(psFilename, &hFile, qfalse);		//cache the wav
			if (!hFile)
			{
				Q_strncpyz(&psFilename[iNameStrlen-3],"mp3",sizeof("mp3"));		//not there try mp3
				FS_FOpenFileRead(psFilename, &hFile, qfalse);	//cache the mp3
			}
			if (hFile)
			{
				FS_FCloseFile(hFile);
			}
			Q_strncpyz(&psFilename[iNameStrlen-3],"wav",sizeof("wav"));	//put it back to wav

			//Spanish
			memcpy(psVoice,"chr_e",5);	// same number of letters as "chars"
			FS_FOpenFileRead(psFilename, &hFile, qfalse);		//cache the wav
			if (!hFile)
			{
				Q_strncpyz(&psFilename[iNameStrlen-3],"mp3",sizeof("mp3"));		//not there try mp3
				FS_FOpenFileRead(psFilename, &hFile, qfalse);	//cache the mp3
			}
			if (hFile)
			{
				FS_FCloseFile(hFile);
			}
			Q_strncpyz(&psFilename[iNameStrlen-3],"wav",sizeof("wav"));	//put it back to wav

			memcpy(psVoice,"chars",5);	//put it back to chars
		}

		// account for foreign voices...
		//
		extern cvar_t* s_language;
		if (s_language && Q_stricmp("DEUTSCH",s_language->string)==0)
		{
			memcpy(psVoice,"chr_d",5);	// same number of letters as "chars"
		}
		else if (s_language && Q_stricmp("FRANCAIS",s_language->string)==0)
		{
			memcpy(psVoice,"chr_f",5);	// same number of letters as "chars"
		}
		else if (s_language && Q_stricmp("ESPANOL",s_language->string)==0)
		{
			memcpy(psVoice,"chr_e",5);	// same number of letters as "chars"
		}
		else
		{
			psVoice = nullptr;	// use this ptr as a flag as to whether or not we substituted with a foreign version
		}
	}

	found = tryRead();	// try WAV
	if ( !found ) {
		S_TryExtension( psFilename, iNameStrlen, "mp3" );
		found = tryRead();	// try MP3

		if ( !found ) {
			S_TryExtension( psFilename, iNameStrlen, "ogg" );
			found = tryRead();	// try Ogg
		}

		if ( !found )
		{
			//hmmm, not found, ok, maybe we were trying a foreign noise ("arghhhhh.mp3" that doesn't matter?) but it
			// was missing?   Can't tell really, since both types are now in sound/chars. Oh well, fall back to English for now...

			if (psVoice)	// were we trying to load foreign?
			{
				// yep, so fallback to re-try the english...
				//
#ifndef FINAL_BUILD
				Com_Printf(S_COLOR_YELLOW "Foreign file missing: \"%s\"! (using English...)\n",psFilename);
#endif

				memcpy(psVoice,"chars",5);

				S_TryExtension( psFilename, iNameStrlen, "wav" );
				found = tryRead();	// try English WAV
				if ( !found )
				{
					S_TryExtension( psFilename, iNameStrlen, "mp3" );
					found = tryRead();	// try English MP3
				}
				if ( !found )
				{
					S_TryExtension( psFilename, iNameStrlen, "ogg" );
					found = tryRead();	// try English Ogg
				}
			}

			if (!found)
			{
				return qfalse;	// sod it, give up...
			}
		}
	}

	return qtrue;
}

// HOW LONG A VOICE LINE IS, FROM THE FILE AND NOTHING ELSE - DET-03.
//
// The game waits for a voice line as long as the line lasts (S_StartSound
// latches this, G_VoiceTaken takes it). It used to take the length of the
// loaded sample, which is the file resampled to dma.speed - so a game with no
// sound had no length at all and did not wait, and two sound devices could
// disagree by a millisecond, which is a frame when it falls on the boundary.
// This asks the file: its frames over its own rate, found the way
// S_LoadSound_Actual finds it (language, then wav/mp3/ogg), and decoded not at
// all - a compressed file is walked frame header by frame header. With the
// sound on or off, on any device, the answer is the same.
int S_VoiceLengthMs( sfx_t *sfx )
{
	if ( sfx->iVoiceLengthMs ) {
		return sfx->iVoiceLengthMs > 0 ? sfx->iVoiceLengthMs : 0;
	}
	sfx->iVoiceLengthMs = -1;

	// the same name S_LoadSound_Actual makes up
	if ( strlen( sfx->sSoundName ) < 5 || sfx->sSoundName[0] == '*' ) {
		return 0;
	}
	char sLoadName[MAX_QPATH];
	Q_strncpyz( sLoadName, sfx->sSoundName, sizeof( sLoadName ) );
	Q_strlwr( sLoadName );
	COM_DefaultExtension( sLoadName, sizeof( sLoadName ), ".wav" );	// only when it has none

	byte *data = nullptr;
	int size = 0;
	if ( !S_LoadSound_FileLoadAndNameAdjuster( sLoadName, &data, &size, strlen( sLoadName ) ) ) {
		return 0;
	}

	long long iFrames = 0;
	int iRate = 0;
	if ( S_CodecSniff( data, size ) != CODEC_NONE ) {
		iFrames = S_CodecFrameCount( data, size, &iRate );
	} else {
		const wavinfo_t info = GetWavinfo( sLoadName, data, size );
		iFrames = info.samples;
		iRate = info.rate;
	}
	FS_FreeFile( data );

	if ( iFrames <= 0 || iRate <= 0 ) {
		return 0;
	}
	sfx->iVoiceLengthMs = (int)( iFrames * 1000 / iRate );
	if ( sfx->iVoiceLengthMs <= 0 ) {
		sfx->iVoiceLengthMs = 1;
	}
	return sfx->iVoiceLengthMs;
}

// THE MOUTH, FROM THE FILE - DET-04.
//
// A face used to open as wide as the mixer said the line was loud at that
// instant. The mixer runs on the sound card, and the client game writes what it
// makes of the answer into the entity - the talk pose, the blink, the nod -
// which is saved with the game; so a save depended on the sound device, and a
// game with the sound off had faces that never moved.
//
// This is the same measurement S_CheckAmplitude makes - ten samples a hundred
// apart at 44.1 kHz, shifted down to eight bits, squared and averaged - taken
// from the decoded file once per line, every VOICE_ENVELOPE_MS of it, and kept.
// S_VoiceRung reads it by how far into the line the game's clock is, and
// compares it with the loudest sample of the file times s_threshold1..4, as
// the mixer does. The sound on or off, any device: the same mouth.
qboolean S_VoiceEnvelope( sfx_t *sfx )
{
	if ( sfx->iVoiceEnvelopeBins ) {
		return sfx->iVoiceEnvelopeBins > 0 ? qtrue : qfalse;
	}
	sfx->iVoiceEnvelopeBins = -1;

	if ( strlen( sfx->sSoundName ) < 5 || sfx->sSoundName[0] == '*' ) {
		return qfalse;
	}
	char sLoadName[MAX_QPATH];
	Q_strncpyz( sLoadName, sfx->sSoundName, sizeof( sLoadName ) );
	Q_strlwr( sLoadName );
	COM_DefaultExtension( sLoadName, sizeof( sLoadName ), ".wav" );	// only when it has none

	byte *data = nullptr;
	int size = 0;
	if ( !S_LoadSound_FileLoadAndNameAdjuster( sLoadName, &data, &size, strlen( sLoadName ) ) ) {
		return qfalse;
	}

	short *pcm = nullptr;
	int frames = 0, rate = 0;
	if ( S_CodecSniff( data, size ) != CODEC_NONE ) {
		int channels = 0;
		if ( !S_CodecDecodeAll( data, size, qfalse, &pcm, &frames, &rate, &channels ) ) {
			FS_FreeFile( data );
			return qfalse;
		}
	} else {
		const wavinfo_t info = GetWavinfo( sLoadName, data, size );
		if ( info.channels != 1 || info.samples <= 0 || info.rate <= 0
			|| ( info.width != 1 && info.width != 2 )
			|| info.dataofs < 0 || (long long)info.dataofs + (long long)info.samples * info.width > size ) {
			FS_FreeFile( data );
			return qfalse;
		}
		frames = info.samples;
		rate = info.rate;
		pcm = (short *)Z_Malloc( frames * (int)sizeof( short ), TAG_TEMP_WORKSPACE, qfalse );
		const byte *src = data + info.dataofs;
		for ( int i = 0; i < frames; i++ ) {
			if ( info.width == 2 ) {
				short s;
				memcpy( &s, src + i * 2, sizeof( s ) );
				pcm[i] = LittleShort( s );
			} else {
				pcm[i] = (short)( ( src[i] - 128 ) << 8 );
			}
		}
	}
	FS_FreeFile( data );

	if ( frames <= 0 || rate <= 0 ) {
		if ( pcm ) {
			Z_Free( pcm );
		}
		return qfalse;
	}

	int volRange = 0;
	for ( int i = 0; i < frames; i++ ) {
		const int v = abs( (int)pcm[i] ) >> 8;
		if ( v > volRange ) {
			volRange = v;
		}
	}

	const int step = rate / 441 > 0 ? rate / 441 : 1;	// a hundred samples at 44.1 kHz
	const int bins = (int)( (long long)frames * 1000 / rate / VOICE_ENVELOPE_MS ) + 1;
	unsigned short *env = (unsigned short *)Z_Malloc( bins * (int)sizeof( unsigned short ), TAG_SND_RAWDATA, qfalse );
	for ( int b = 0; b < bins; b++ ) {
		const long long offset = (long long)b * VOICE_ENVELOPE_MS * rate / 1000;
		int total = 0, count = 0;
		for ( int i = 0; i < 10; i++ ) {
			const long long p = offset + (long long)i * step;
			if ( p >= frames ) {
				break;
			}
			const int s = pcm[p] >> 8;
			total += s * s;
			count++;
		}
		env[b] = (unsigned short)( count ? total / count : 0 );
	}
	Z_Free( pcm );

	sfx->pVoiceEnvelope = env;
	sfx->fVoiceVolRange = (float)volRange;
	sfx->iVoiceEnvelopeBins = bins;
	return qtrue;
}

// WHETHER A SOUND IS THERE, WITHOUT LOADING IT - DET-04.
//
// S_RegisterSound answers 0 for a sound it could not load, and the client game
// branches on that answer: CG_RegisterCustomSounds tries a second and a third
// name when the first is missing, so with the sound on it registers more names
// than with the sound off, the handles it keeps (clientInfo_t::sounds, saved
// with the game) come out numbered differently, and one tape played back
// without sound arrived at different numbers in 3 of a save's chunks. With the
// sound off the answer now comes from here: the same lookup S_LoadSound_Actual
// makes - language, then wav/mp3/ogg - asking only whether the file exists. A
// file that exists and does not decode still differs, and that is a broken
// install, not a replay.
qboolean S_SoundFileFound( sfx_t *sfx )
{
	if ( strlen( sfx->sSoundName ) < 5 || sfx->sSoundName[0] == '*' ) {
		return qfalse;
	}
	char sLoadName[MAX_QPATH];
	Q_strncpyz( sLoadName, sfx->sSoundName, sizeof( sLoadName ) );
	Q_strlwr( sLoadName );
	COM_DefaultExtension( sLoadName, sizeof( sLoadName ), ".wav" );	// only when it has none

	byte *data = nullptr;
	int size = 0;
	return S_LoadSound_FileLoadAndNameAdjuster( sLoadName, &data, &size, strlen( sLoadName ), qtrue );
}

/*
==============
S_LoadSound

The filename may be different than sfx->name in the case
of a forced fallback of a player specific sound (or wav/mp3/ogg substitution).
==============
*/
qboolean gbInsideLoadSound = qfalse;
static qboolean S_LoadSound_Actual( sfx_t *sfx )
{
	byte	*data;
	wavinfo_t	info;
	int		size;
	char	*psExt;
	char	sLoadName[MAX_QPATH];

	int		len = strlen(sfx->sSoundName);
	if (len<5)
	{
		return qfalse;
	}

	// player specific sounds are never directly loaded...
	//
	if ( sfx->sSoundName[0] == '*') {
		return qfalse;
	}
	// make up a local filename to try wav/mp3/ogg substitutes...
	//
	Q_strncpyz(sLoadName, sfx->sSoundName, sizeof(sLoadName));
	Q_strlwr( sLoadName );
	//
	// Ensure name has an extension (which it must have, but you never know), and get ptr to it...
	//
	psExt = &sLoadName[strlen(sLoadName)-4];
	if (*psExt != '.')
	{
		COM_DefaultExtension(sLoadName,sizeof(sLoadName),".wav");
		psExt = &sLoadName[strlen(sLoadName)-4];
		len = strlen(sLoadName);
	}

	if (!S_LoadSound_FileLoadAndNameAdjuster(sLoadName, &data, &size, len))
	{
		return qfalse;
	}

	SND_TouchSFX(sfx);

	qboolean ok = qfalse;
	if (S_CodecSniff(data, size) != CODEC_NONE)
	{
		// Decode whole compressed SFX (MP3/OGG) to mono 16-bit PCM for OpenAL (AV spec 3.2).
		short *psPcm = nullptr;
		int iDecodedFrames = 0, iDecodedRate = 0, iDecodedChannels = 0;

		if (!S_CodecDecodeAll(data, size, qfalse, &psPcm, &iDecodedFrames, &iDecodedRate, &iDecodedChannels))
		{
			Com_Printf(S_COLOR_YELLOW"S_LoadSound: failed to decode \"%s\"\n",sLoadName);
			FS_FreeFile (data);
			return qfalse;
		}

		ok = S_UploadMono16Buffer( sfx, psPcm, iDecodedFrames, iDecodedRate );
		Z_Free( psPcm );
	}
	else
	{
		info = GetWavinfo( sLoadName, data, size );
		if ( info.channels != 1 || info.samples <= 0 || info.rate <= 0
			|| ( info.width != 1 && info.width != 2 ) ) {
			if ( info.channels > 1 ) {
				Com_Printf ("%s is a stereo wav file\n", sLoadName);
			}
			FS_FreeFile (data);
			return qfalse;
		}

		const byte *src = data + info.dataofs;
		if ( info.width == 2 && LittleShort( 256 ) == 256 )
		{
			ok = S_UploadMono16Buffer( sfx, (const short *)src, info.samples, info.rate );
		}
		else
		{
			std::vector<short> pcm( (size_t)info.samples );
			for ( int i = 0; i < info.samples; i++ )
			{
				if ( info.width == 2 )
				{
					short s;
					memcpy( &s, src + i * 2, sizeof( s ) );
					pcm[i] = LittleShort( s );
				}
				else
				{
					pcm[i] = (short)( ( (int)src[i] - 128 ) << 8 );
				}
			}
			ok = S_UploadMono16Buffer( sfx, pcm.data(), info.samples, info.rate );
		}
	}

	FS_FreeFile( data );

	return ok;
}


// wrapper function for above so I can guarantee that we don't attempt any audio-dumping during this call because
//	of a z_malloc() fail recovery...
//
qboolean S_LoadSound( sfx_t *sfx )
{
	gbInsideLoadSound = qtrue;	// !!!!!!!!!!!!!

		qboolean bReturn = S_LoadSound_Actual( sfx );

	gbInsideLoadSound = qfalse;	// !!!!!!!!!!!!!

	return bReturn;
}

