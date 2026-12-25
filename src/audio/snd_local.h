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

// snd_local.h -- private sound definitions

#ifndef SND_LOCAL_H
#define SND_LOCAL_H

#include <cstdint>
#include "../core/q_shared.h"

// Declarations only - the implementation is compiled once, in snd_codec.cpp.
#define DR_MP3_NO_STDIO
#include "dr_libs/dr_mp3.h"

// Only a pointer to it is held here; the implementation is compiled once, as C,
// from third_party/stb/stb_vorbis.c.
using stb_vorbis = struct stb_vorbis;
#include "../core/qcommon.h"
#include "snd_public.h"

// from snd_ambient.cpp
extern void AS_Init( void );
extern void AS_Free( void );

typedef struct sfx_s {
	uint32_t		alBuffer;				// OpenAL buffer handle (ALuint), 0 if not uploaded
	int				iSampleRate;			// native sample rate of alBuffer (Hz)
	int				iAlBufferBytes;			// decoded PCM size uploaded to OpenAL (for cache budget)
	bool			bDefaultSound;			// couldn't be loaded, so placeholder
	bool			bInMemory;				// true when uploaded to OpenAL, false when evicted
	// Already complained about. One warning per sound rather than one per frame.
	bool			bReported;
	// With the sound off: whether S_SoundFileFound has been asked. DET-04.
	bool			bProbed;
	short			iLastLevelUsedOn;		// used for cacheing purposes
	int 			iSoundLengthInSamples;	// length in mono frames at iSampleRate
	char 			sSoundName[MAX_OSPATH];
	int				iLastTimeUsed;
	// How long the file lasts, in ms, as the game counts a voice line: 0 until
	// asked, -1 when there is no file to ask. See S_VoiceLengthMs (snd_mem.cpp).
	int				iVoiceLengthMs;
	// The line's loudness every VOICE_ENVELOPE_MS, for the mouth (DET-04): no bins
	// until asked, -1 when there is no file to ask. See S_VoiceEnvelope.
	unsigned short	*pVoiceEnvelope;
	int				iVoiceEnvelopeBins;
	float			fVoiceVolRange;
	// Precomputed Rhubarb lip-sync viseme track (.dfls, MDL-09): opaque
	// df3::dfls::Track* owned by sfx_t; iVoiceLipsyncState: 0=unprobed, 1=loaded, -1=absent.
	void			*pVoiceLipsync;
	signed char		iVoiceLipsyncState;

	struct sfx_s	*next;					// hash chain when registering
} sfx_t;

// Decoding state for one streamed music track (used by legacy snd_dma music
// until SND-13 dfmusic replaces it, and by tests/snd_codec_test.cpp).
typedef struct soundStream_s
{
	int			codec;			// soundCodec_t; int so this header need not include snd_codec.h
	qboolean	open;
	qboolean	wantStereo;
	int			channels;		// what the source has, not what the caller asked for
	int			rate;
	drmp3		mp3;			// valid while open and codec == CODEC_MP3
	stb_vorbis	*vorbis;		// valid while open and codec == CODEC_VORBIS
	// Vorbis decodes from memory only, so a stream opened from a file owns a
	// copy of it. NULL when the caller's buffer is being used directly.
	byte		*ownedData;

	// The compressed bytes this was opened over, when it was opened over bytes
	// rather than a file handle (kept for cloning in music crossfader).
	const byte	*sourceData;
	int			sourceLen;

	byte		window[50000];
	int			writePos;
	int			windowPos;
} soundStream_t;

#define	WAV_FORMAT_PCM		1
#define WAV_FORMAT_ADPCM	2
#define WAV_FORMAT_MP3		3

typedef struct {
	int			format;
	int			rate;
	int			width;
	int			channels;
	int			samples;
	int			dataofs;		// chunk starts this many bytes from file start
} wavinfo_t;

//====================================================================

extern	vec3_t	listener_origin;

extern cvar_t *s_allowDynamicMusic;
extern cvar_t *s_initsound;
extern cvar_t *s_khz;
extern cvar_t *s_nosound;
extern cvar_t *s_show;
extern cvar_t *s_volume;
extern cvar_t *s_volumeVoice;

wavinfo_t GetWavinfo (const char *name, byte *wav, int wavlength);

qboolean S_LoadSound( sfx_t *sfx );
int		 S_VoiceLengthMs( sfx_t *sfx );
#define VOICE_ENVELOPE_MS	50	// the rate the talk poses were authored at (s_lipSyncRate's default)
qboolean S_VoiceEnvelope( sfx_t *sfx );
qboolean S_SoundFileFound( sfx_t *sfx );

void	 SND_setup( void );
void	 SND_AccountAlBuffer( int deltaBytes, sfx_t *pKeepThisOne = nullptr );
int		 SND_FreeOldestSound( sfx_t *pButNotThisOne = nullptr );
void	 SND_TouchSFX( sfx_t *sfx );

void S_DisplayFreeMemory( void );
void S_memoryLoad( sfx_t *sfx );

#endif	// #ifndef SND_LOCAL_H
