/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include <stdlib.h>
#include <stdio.h>

#include <SDL3/SDL.h>

#include "qcommon/q_shared.h"
#include "client/client.h"
#include "client/snd_local.h"

extern dma_t		dma;

// THE DEVICE IS A STREAM NOW, and that is the whole shape of this file's move
// from SDL2 to SDL3.
//
// SDL2 opened a device and handed it a callback that wrote into a buffer SDL
// owned. SDL3 opens a STREAM bound to a device: the callback is told how many
// bytes are wanted and PUTS them, the stream resamples and reformats to
// whatever the device actually runs at, and the device's own format stops
// being something this code has to accept and live with.
//
// What did not change is everything above it. The engine's mixer writes into
// dma.buffer and this file copies out of it at dmapos, wrapping at the end -
// that ring is id's and it is untouched.
static SDL_AudioStream	*sdl_stream = NULL;

qboolean snd_inited = qfalse;

cvar_t *s_sdlBits;
cvar_t *s_sdlSpeed;
cvar_t *s_sdlChannels;
cvar_t *s_sdlDevSamps;
cvar_t *s_sdlMixSamps;

/* The audio callback. All the magic happens here. */
static int dmapos = 0;
static int dmasize = 0;

/*
===============
SNDDMA_AudioCallback
===============
*/
static void SDLCALL SNDDMA_AudioCallback(void *userdata, SDL_AudioStream *stream,
	int additional, int total)
{
	int len = additional;

	// ADDITIONAL, NOT TOTAL. The first is what the stream is short by right
	// now; the second is everything it would like to be holding. Feeding the
	// second is feeding the queue faster than it drains, which on a ring the
	// mixer is writing behind us is latency that only grows.
	if (len <= 0)
		return;

	int pos = (dmapos * (dma.samplebits/8));
	if (pos >= dmasize)
		dmapos = pos = 0;

	if (!snd_inited)  /* shouldn't happen, but just in case... */
	{
		// SILENCE, and it has to be PUT rather than skipped: a stream that is
		// given nothing underruns, and an underrun is heard as a click rather
		// than as a gap.
		static const byte quiet[1024] = { 0 };

		while (len > 0)
		{
			const int chunk = (len > (int)sizeof(quiet)) ? (int)sizeof(quiet) : len;

			SDL_PutAudioStreamData(stream, quiet, chunk);
			len -= chunk;
		}

		return;
	}
	else
	{
		int tobufend = dmasize - pos;  /* bytes to buffer's end. */
		int len1 = len;
		int len2 = 0;

		if (len1 > tobufend)
		{
			len1 = tobufend;
			len2 = len - len1;
		}
		SDL_PutAudioStreamData(stream, dma.buffer + pos, len1);
		if (len2 <= 0)
			dmapos += (len1 / (dma.samplebits/8));
		else  /* wraparound? */
		{
			SDL_PutAudioStreamData(stream, dma.buffer, len2);
			dmapos = (len2 / (dma.samplebits/8));
		}
	}

	if (dmapos >= dmasize)
		dmapos = 0;
}

// The formats SDL3 has, by their SDL3 names. The unsigned sixteen-bit pair went
// away with SDL2 - nothing produced them and no device took them - and the
// endian suffix is LE/BE rather than LSB/MSB.
static struct
{
	SDL_AudioFormat	enumFormat;
	const char	*stringFormat;
} formatToStringTable[ ] =
{
	{ SDL_AUDIO_U8,     "SDL_AUDIO_U8" },
	{ SDL_AUDIO_S8,     "SDL_AUDIO_S8" },
	{ SDL_AUDIO_S16LE,  "SDL_AUDIO_S16LE" },
	{ SDL_AUDIO_S16BE,  "SDL_AUDIO_S16BE" },
	{ SDL_AUDIO_S32LE,  "SDL_AUDIO_S32LE" },
	{ SDL_AUDIO_S32BE,  "SDL_AUDIO_S32BE" },
	{ SDL_AUDIO_F32LE,  "SDL_AUDIO_F32LE" },
	{ SDL_AUDIO_F32BE,  "SDL_AUDIO_F32BE" }
};

static const size_t formatToStringTableSize = ARRAY_LEN( formatToStringTable );

/*
===============
SNDDMA_PrintAudiospec
===============
*/
static void SNDDMA_PrintAudiospec(const char *str, const SDL_AudioSpec *spec)
{
	const char	*fmt = NULL;

	Com_Printf( "%s:\n", str );

	for( size_t i = 0; i < formatToStringTableSize; i++ ) {
		if( spec->format == formatToStringTable[ i ].enumFormat ) {
			fmt = formatToStringTable[ i ].stringFormat;
		}
	}

	if( fmt ) {
		Com_Printf( "  Format:   %s\n", fmt );
	} else {
		Com_Printf( "  Format:   " S_COLOR_RED "UNKNOWN (%d)\n", (int)spec->format);
	}

	Com_Printf( "  Freq:     %d\n", (int) spec->freq );
	Com_Printf( "  Channels: %d\n", (int) spec->channels );
}

static int SNDDMA_ExpandSampleFrequencyKHzToHz(int khz)
{
	switch (khz)
	{
		default:
		case 44: return 44100;
		case 22: return 22050;
		case 11: return 11025;
	}
}

/*
===============
SNDDMA_Init
===============
*/
qboolean SNDDMA_Init(int sampleFrequencyInKHz)
{
	SDL_AudioSpec desired;
	SDL_AudioSpec obtained;
	int deviceFrames = 0;
	int tmp;

	if (snd_inited)
		return qtrue;

	if (!s_sdlBits) {
		s_sdlBits = Cvar_Get("s_sdlBits", "16", CVAR_ARCHIVE_ND,
		"sample format asked of SDL: 16 signed 16-bit, 8 unsigned 8-bit, anything else 16" );
		s_sdlChannels = Cvar_Get("s_sdlChannels", "2", CVAR_ARCHIVE_ND,
		"channel count asked of SDL, 2 stereo; a mono device disables stereo panning" );
		s_sdlDevSamps = Cvar_Get("s_sdlDevSamps", "0", CVAR_ARCHIVE_ND,
		"SDL device buffer in sample frames, 0 lets SDL choose" );
		s_sdlMixSamps = Cvar_Get("s_sdlMixSamps", "0", CVAR_ARCHIVE_ND,
		"engine mix buffer in samples, 0 means device frames x channels x 10" );
	}

	Com_Printf( "SDL_Init( SDL_INIT_AUDIO )... " );

	if (!SDL_WasInit(SDL_INIT_AUDIO))
	{
		// TRUE ON SUCCESS. SDL2 returned nought and this asked for minus one,
		// which is a comparison that was wrong in SDL2 as well - it only never
		// showed because the failing path returns a negative that is not -1
		// about as often as audio fails to start.
		if (!SDL_Init(SDL_INIT_AUDIO))
		{
			Com_Printf( "FAILED (%s)\n", SDL_GetError( ) );
			return qfalse;
		}
	}

	Com_Printf( "OK\n" );

	Com_Printf( "SDL audio driver is \"%s\".\n", SDL_GetCurrentAudioDriver( ) );

	memset(&desired, '\0', sizeof (desired));
	memset(&obtained, '\0', sizeof (obtained));

	tmp = ((int) s_sdlBits->value);
	if ((tmp != 16) && (tmp != 8))
		tmp = 16;

	desired.freq = SNDDMA_ExpandSampleFrequencyKHzToHz(sampleFrequencyInKHz);
	desired.format = ((tmp == 16) ? SDL_AUDIO_S16 : SDL_AUDIO_U8);
	desired.channels = (int) s_sdlChannels->value;

	// THE DEVICE BUFFER IS A HINT AND NOT A FIELD.
	//
	// SDL2 took a sample count in the spec and reported back what it got.
	// SDL3's spec has no such field: the stream sits between this code and the
	// device and the device's buffer is its own business, adjustable only
	// through a hint. The cvar is kept because somebody chasing latency on a
	// particular machine is exactly who set it, and left at nought SDL picks -
	// which is what the block of guesses this replaces was doing by hand.
	if (s_sdlDevSamps->value)
	{
		SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,
			va("%i", (int)s_sdlDevSamps->value));
	}

	sdl_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
		&desired, SNDDMA_AudioCallback, NULL);

	if ( !sdl_stream )
	{
		Com_Printf("SDL_OpenAudioDeviceStream() failed: %s\n", SDL_GetError());
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		return qfalse;
	}

	// WHAT THE STREAM TAKES, not what the device runs at.
	//
	// These are two different things in SDL3 and only the first one matters
	// here: the stream converts. The device's own format is printed beside it
	// because a person reading a bug report about crackling wants to see both.
	SDL_GetAudioStreamFormat(sdl_stream, &obtained, NULL);
	SNDDMA_PrintAudiospec("what the stream takes", &obtained);

	{
		SDL_AudioSpec deviceSpec;

		if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(sdl_stream),
				&deviceSpec, &deviceFrames))
		{
			SNDDMA_PrintAudiospec("what the device runs at", &deviceSpec);
			Com_Printf( "  Frames:   %d\n", deviceFrames );
		}
	}

	// dma.samples needs to be big, or id's mixer will just refuse to
	//  work at all; we need to keep it significantly bigger than the
	//  amount of SDL callback samples, and just copy a little each time
	//  the callback runs.
	// 32768 is what the OSS driver filled in here on my system. I don't
	//  know if it's a good value overall, but at least we know it's
	//  reasonable...this is why I let the user override.
	tmp = s_sdlMixSamps->value;
	if (!tmp)
	{
		// The device's frame count where it answered, and the old default
		// where it did not. 1024 is what the guesses this replaces picked for
		// every rate from 22050 up, which is every rate this engine asks for.
		const int frames = deviceFrames > 0 ? deviceFrames : 1024;

		tmp = (frames * obtained.channels) * 10;
	}

	if (tmp & (tmp - 1))  // not a power of two? Seems to confuse something.
	{
		int val = 1;
		while (val < tmp)
			val <<= 1;

		tmp = val;
	}

	dmapos = 0;
	dma.samplebits = SDL_AUDIO_BITSIZE(obtained.format);
	dma.channels = obtained.channels;
	dma.samples = tmp;
	dma.submission_chunk = 1;
	dma.speed = obtained.freq;
	dmasize = (dma.samples * (dma.samplebits/8));
	dma.buffer = (byte *)calloc(1, dmasize);

	// A STREAM OPENS PAUSED, so this is what starts the sound rather than a
	// tidy-up. SDL2 opened the device paused too and this line said "start
	// callback"; it means the same thing and it is not optional.
	Com_Printf("Starting SDL audio callback...\n");
	SDL_ResumeAudioStreamDevice(sdl_stream);

	Com_Printf("SDL audio initialized.\n");
	snd_inited = qtrue;
	return qtrue;
}

/*
===============
SNDDMA_GetDMAPos
===============
*/
int SNDDMA_GetDMAPos(void)
{
	return dmapos;
}

/*
===============
SNDDMA_Shutdown
===============
*/
void SNDDMA_Shutdown(void)
{
	Com_Printf("Closing SDL audio device...\n");
	if (sdl_stream)
	{
		// Destroying the stream closes the device it opened, which is the one
		// call SDL_OpenAudioDeviceStream is documented to pair with.
		SDL_PauseAudioStreamDevice(sdl_stream);
		SDL_DestroyAudioStream(sdl_stream);
		sdl_stream = NULL;
	}
	SDL_QuitSubSystem(SDL_INIT_AUDIO);
	free(dma.buffer);
	dma.buffer = NULL;
	dmapos = dmasize = 0;
	snd_inited = qfalse;
	Com_Printf("SDL audio device shut down.\n");
}

/*
===============
SNDDMA_Submit

Send sound to device if buffer isn't really the dma buffer
===============
*/
void SNDDMA_Submit(void)
{
	if (sdl_stream)
		SDL_UnlockAudioStream(sdl_stream);
}

/*
===============
SNDDMA_BeginPainting
===============
*/
void SNDDMA_BeginPainting (void)
{
	// The lock is the STREAM'S now, and it is the same lock the callback runs
	// under - which is what makes the ring below safe to write while the audio
	// thread is reading it.
	if (sdl_stream)
		SDL_LockAudioStream(sdl_stream);
}


// (De)activates sound playback
void SNDDMA_Activate( qboolean activate )
{

	if ( activate )
	{
		S_ClearSoundBuffer();
	}

	if (!sdl_stream)
		return;

	if ( activate )
		SDL_ResumeAudioStreamDevice( sdl_stream );
	else
		SDL_PauseAudioStreamDevice( sdl_stream );
}
