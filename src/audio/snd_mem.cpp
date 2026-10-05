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
#include "snd_dsp.h"
#include "../core/wav_parse.h"

#include <string>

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


/*
================
ResampleSfx

Converts a sound to the mixer's rate as it loads - how well is s_quality's
(snd_dsp.h has the three). Repeating samples, which is what this did, mirrors a
22 kHz sound's top octave back down into what is heard (SND-10).
================
*/
int s_resampleMsTotal;	// for the developer line at the end of a level load
int s_resampleCount;

void ResampleSfx (sfx_t *sfx, int iInRate, int iInWidth, byte *pData)
{
	const int	iInCount	= sfx->iSoundLengthInSamples;
	const int	iQuality	= s_quality ? s_quality->integer : 2;
	const int	iStartMs	= Sys_Milliseconds();
	const double dStepScale	= (double)iInRate / dma.speed;	// this is usually 0.5, 1, or 2

	sfx->iSoundLengthInSamples = snd_dsp::ResampledLength( iInCount, dStepScale );
	sfx->pSoundData = (short *) SND_malloc( sfx->iSoundLengthInSamples*2 ,sfx );

	snd_dsp::Resample( pData, iInWidth, iInCount, dStepScale, iQuality,
		sfx->pSoundData, sfx->iSoundLengthInSamples );

	// work out max vol for this sample...
	sfx->fVolRange	= 0;
	for ( int i = 0; i < sfx->iSoundLengthInSamples; i++ )
	{
		int iSample = sfx->pSoundData[i];
		if (iSample < 0)
			iSample = -iSample;
		if (sfx->fVolRange < (iSample >> 8) )
		{
			sfx->fVolRange =  iSample >> 8;
		}
	}

	s_resampleMsTotal += Sys_Milliseconds() - iStartMs;
	s_resampleCount++;
}


//=============================================================================


void S_LoadSound_Finalize(wavinfo_t	*info, sfx_t *sfx, byte *data)
{
	//float	stepscale	= (float)info->rate / dma.speed;
	//int		len			= (int)(info->samples / stepscale);

	//len *= info->width;

	sfx->eSoundCompressionMethod = ct_16;
	sfx->iSoundLengthInSamples	 = info->samples;
	ResampleSfx( sfx, info->rate, info->width, data + info->dataofs );
}





// maybe I'm re-inventing the wheel, here, but I can't see any functions that already do this, so...
//
char *Filename_WithoutPath(const char *psFilename)
{
	static char sString[MAX_QPATH];	// !!
	const char *p = strrchr(psFilename,'\\');

  	if (!p++)
		p=psFilename;

	Q_strncpyz(sString,p);

	return sString;

}

// returns (eg) "\dir\name" for "\dir\name.bmp"
//
char *Filename_WithoutExt(const char *psFilename)
{
	static char sString[MAX_QPATH];	// !

	Q_strncpyz(sString,psFilename);

	char *p = strrchr(sString,'.');
	char *p2= strrchr(sString,'\\');

	// special check, make sure the first suffix we found from the end wasn't just a directory suffix (eg on a path'd filename with no extension anyway)
	//
	if (p && (p2==0 || (p2 && p>p2)))
		*p=0;

	return sString;

}



// Keeping a sound compressed trades memory for CPU, and is only worth it when
// the compressed file plus the decoder's own state is smaller than the PCM
// would be. s_mp3overhead is what the decoder costs; the comparison is the same
// one the old code made, with a real number in place of sizeof(MP3STREAM).
cvar_t *s_compressedOverhead = NULL;

void S_CodecInitCvars( void )
{
	s_compressedOverhead = Cvar_Get( "s_mp3overhead",
									 va( "%d", (int)( sizeof( soundStream_t ) + 5 * 1024 ) ),
									 CVAR_ARCHIVE );
}

static qboolean S_KeepCompressed( sfx_t *sfx, byte *pbSrcData, int iSrcDataLen, int iRawPCMDataSize )
{
	if ( !s_compressedOverhead || iSrcDataLen + s_compressedOverhead->integer >= iRawPCMDataSize ) {
		return qfalse;
	}

	sfx->eSoundCompressionMethod	= ct_MP3;
	sfx->iCompressedDataLen			= iSrcDataLen;
	// 128 is the peak-volume default the old code used when a file carried no
	// tag saying otherwise. Every file lacks that tag now, so it is simply the
	// value: lip synching on a compressed sound uses the mixer's own amplitude
	// (see S_CheckAmplitude), not this.
	sfx->fVolRange					= 128;
	sfx->iSoundLengthInSamples		= ( iRawPCMDataSize / (int)sizeof( short ) ) / ( 44100 / dma.speed );

	sfx->pSoundData = (short *) SND_malloc( iSrcDataLen, sfx );
	memcpy( sfx->pSoundData, pbSrcData, iSrcDataLen );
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
	*pData = NULL;
	bool found = false;
	auto tryRead = [&]() -> bool {
		if ( bProbe ) {
			*piSize = FS_ReadFile( psFilename, NULL );
			return *piSize > 0;
		}
		*piSize = FS_ReadFile( psFilename, (void **)pData );
		return *pData != NULL;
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
			strncpy(psVoice,"chr_d",5);	// same number of letters as "chars"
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
			strncpy(psVoice,"chr_f",5);	// same number of letters as "chars"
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
			strncpy(psVoice,"chr_e",5);	// same number of letters as "chars"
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

			strncpy(psVoice,"chars",5);	//put it back to chars
		}

		// account for foreign voices...
		//
		extern cvar_t* s_language;
		if (s_language && Q_stricmp("DEUTSCH",s_language->string)==0)
		{
			strncpy(psVoice,"chr_d",5);	// same number of letters as "chars"
		}
		else if (s_language && Q_stricmp("FRANCAIS",s_language->string)==0)
		{
			strncpy(psVoice,"chr_f",5);	// same number of letters as "chars"
		}
		else if (s_language && Q_stricmp("ESPANOL",s_language->string)==0)
		{
			strncpy(psVoice,"chr_e",5);	// same number of letters as "chars"
		}
		else
		{
			psVoice = NULL;	// use this ptr as a flag as to whether or not we substituted with a foreign version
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

				strncpy(psVoice,"chars",5);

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

	byte *data = NULL;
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

	byte *data = NULL;
	int size = 0;
	if ( !S_LoadSound_FileLoadAndNameAdjuster( sLoadName, &data, &size, strlen( sLoadName ) ) ) {
		return qfalse;
	}

	short *pcm = NULL;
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

	byte *data = NULL;
	int size = 0;
	return S_LoadSound_FileLoadAndNameAdjuster( sLoadName, &data, &size, strlen( sLoadName ), qtrue );
}

// returns qtrue if this dir is allowed to keep loaded MP3s, else qfalse if they should be WAV'd instead...
//
// note that this is passed the original, un-language'd name
//
// (I was going to remove this, but on kejim_post I hit an assert because someone had got an ambient sound when the
//	perimter fence goes online that was an MP3, then it tried to get added as looping. Presumably it sounded ok or
//	they'd have noticed, but we therefore need to stop other levels using those. "sound/ambience" I can check for,
//	but doors etc could be anything. Sigh...)
//
#define SOUND_CHARS_DIR "sound/chars/"
#define SOUND_CHARS_DIR_LENGTH 12 // strlen( SOUND_CHARS_DIR )
static qboolean S_LoadSound_DirIsAllowedToKeepMP3s( const char *psFilename )
{
	if ( Q_stricmpn( psFilename, SOUND_CHARS_DIR, SOUND_CHARS_DIR_LENGTH ) == 0 )
		return qtrue;	// found a dir that's allowed to keep MP3s

	return qfalse;
}

/*
==============
S_LoadSound

The filename may be different than sfx->name in the case
of a forced fallback of a player specific sound	(or of a wav/mp3 substitution now -Ste)
==============
*/
qboolean gbInsideLoadSound = qfalse;
static qboolean S_LoadSound_Actual( sfx_t *sfx )
{
	byte	*data;
	short	*samples;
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
	// make up a local filename to try wav/mp3 substitutes...
	//
	Q_strncpyz(sLoadName, sfx->sSoundName, sizeof(sLoadName));
	Q_strlwr( sLoadName );
	//
	// Ensure name has an extension (which it must have, but you never know), and get ptr to it...
	//
	psExt = &sLoadName[strlen(sLoadName)-4];
	if (*psExt != '.')
	{
		//Com_Printf( "WARNING: soundname '%s' does not have 3-letter extension\n",sLoadName);
		COM_DefaultExtension(sLoadName,sizeof(sLoadName),".wav");	// so psExt below is always valid
		psExt = &sLoadName[strlen(sLoadName)-4];
		len = strlen(sLoadName);
	}

	if (!S_LoadSound_FileLoadAndNameAdjuster(sLoadName, &data, &size, len))
	{
		return qfalse;
	}

	SND_TouchSFX(sfx);
//=========
	if (S_CodecSniff(data, size) != CODEC_NONE)
	{
		// A compressed file. The extension is not consulted: it is what
		// someone typed, and the header is what the data is.
		//
		{
			const int iFrames = S_CodecFrameCount(data, size);
			const int iRawPCMDataSize = iFrames * (int)sizeof(short);

			if (iFrames == 0)
			{
				Com_Printf(S_COLOR_YELLOW"S_LoadSound: could not read \"%s\" as %s\n",
							sLoadName, S_CodecName(S_CodecSniff(data, size)));
				FS_FreeFile (data);
				return qfalse;
			}

			if (S_LoadSound_DirIsAllowedToKeepMP3s(sfx->sSoundName)	// NOT sLoadName, this uses original un-languaged name
				&&
				S_KeepCompressed(sfx, data, size, iRawPCMDataSize)
				)
			{
//				Com_DPrintf("(Keeping file \"%s\" compressed)\n",sLoadName);

			}
			else
			{
				// small file, not worth keeping as MP3 since it would increase in size (with MP3 header etc)...
				//
				Com_DPrintf("S_LoadSound: Unpacking \"%s\" to wav.\n",sLoadName);
				//
				// unpack and convert into WAV...
				//
				{
					short *psPcm = NULL;
					int iDecodedFrames = 0, iDecodedRate = 0, iDecodedChannels = 0;

					if (!S_CodecDecodeAll(data, size, qfalse, &psPcm, &iDecodedFrames, &iDecodedRate, &iDecodedChannels))
					{
						Com_Printf(S_COLOR_YELLOW"S_LoadSound: failed to decode \"%s\"\n",sLoadName);
						FS_FreeFile (data);
						return qfalse;
					}

					byte *pbUnpackBuffer = (byte *) psPcm;

					{
						// A wavinfo_t so the rest of the load path - resampling
						// and the peak-volume scan lip synching needs - does not
						// have to know this arrived compressed.
						info.format		= WAV_FORMAT_PCM;
						info.dataofs	= 0;
						info.rate		= iDecodedRate;
						info.width		= (int)sizeof(short);
						info.channels	= iDecodedChannels;
						info.samples	= iDecodedFrames;

						S_LoadSound_Finalize(&info,sfx,pbUnpackBuffer);

#ifdef Q3_BIG_ENDIAN
						// the MP3 decoder returns the samples in the correct endianness, but ResampleSfx byteswaps them,
						// so we have to swap them again...
						sfx->fVolRange	= 0;

						for (int i = 0; i < sfx->iSoundLengthInSamples; i++)
						{
							sfx->pSoundData[i] = LittleShort(sfx->pSoundData[i]);
							// C++11 defines double abs(short) which is not what we want here,
							// because double >> int is not defined. Force interpretation as int
							if (sfx->fVolRange < (abs(static_cast<int>(sfx->pSoundData[i])) >> 8))
							{
								sfx->fVolRange = abs(static_cast<int>(sfx->pSoundData[i])) >> 8;
							}
						}
#endif

						Z_Free(pbUnpackBuffer);
					}
				}
			}
		}
	}
	else
	{
		// loading a WAV, presumably...

//=========

		info = GetWavinfo( sLoadName, data, size );
		if ( info.channels != 1 ) {
			Com_Printf ("%s is a stereo wav file\n", sLoadName);
			FS_FreeFile (data);
			return qfalse;
		}

/*		if ( info.width == 1 ) {
			Com_Printf(S_COLOR_YELLOW "WARNING: %s is a 8 bit wav file\n", sLoadName);
		}

		if ( info.rate != 22050 ) {
			Com_Printf(S_COLOR_YELLOW "WARNING: %s is not a 22kHz wav file\n", sLoadName);
		}
*/
		samples = (short *)Z_Malloc(info.samples * sizeof(short) * 2, TAG_TEMP_WORKSPACE, qfalse);

		sfx->eSoundCompressionMethod = ct_16;
		sfx->iSoundLengthInSamples	 = info.samples;
		sfx->pSoundData = NULL;
		ResampleSfx( sfx, info.rate, info.width, data + info.dataofs );

		// Open AL

		Z_Free(samples);
	}

	FS_FreeFile( data );

	return qtrue;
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

