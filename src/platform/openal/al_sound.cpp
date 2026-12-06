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

// THE SOUND DEVICE IS OPENAL SOFT - SND-01, first step, 24.09.
//
// What changed is only the last hop. The engine's mixer (snd_dma.cpp,
// snd_mix.cpp) still paints id's ring, dma.buffer, ahead of the position this
// file reports; this file still copies out of the ring at that position and
// wraps at its end. Under SDL3 the copy went into an audio stream from SDL's
// thread. Here it goes into a queue of OpenAL buffers on a source, from a
// thread of our own, because OpenAL is PUSHED where SDL PULLED: nobody calls us
// when the device is hungry, somebody has to notice that a buffer was played,
// refill it and queue it again. That is al_thread below - the same shape DF1
// gave its device (df1engine src/audio/audio_device.cpp) and for the same
// reason: one device library for three engines, and the music, the effects
// and later the positioned sources all end at the same door.
//
// What is asked of the device, and why (docs/SHARED/DF-Shared-AV-Spec.md, 3):
//   the mixer's rate    44.1 kHz from s_khz, as before. The device may run at
//                       another rate; OpenAL resamples this one source.
//   no HRTF             OpenAL Soft switches it on by itself for headphones and
//                       its default dataset is Apache-2.0 (DF-Shared-Licensing):
//                       it is not shipped and not asked for.
//   direct channels     the mix is already stereo and already panned; with
//                       AL_SOFT_direct_channels its two channels reach the two
//                       speakers as they are instead of through a virtual-
//                       speaker panner that colours them.
//   16-bit buffers      AL_FORMAT_STEREO16 is the base format every OpenAL has.
//   an underrun         stops the source, and only alSourcePlay starts it again
//                       (AV spec 3.3), so the thread checks the state after
//                       every refill rather than trusting it never happens.
//
// And what this is NOT yet: positioned sources and EFX reverberation. Those are
// SND-01's second step, and they replace the mixer rather than feed it.

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>

#include "core/q_shared.h"
#include "client/client.h"
#include "audio/snd_local.h"
#include "platform/openal/al_sound.h"

extern dma_t dma;

static void S_ListOutputDevices_f( void );

qboolean snd_inited = qfalse;

namespace
{
	// FOUR BUFFERS OF 1024 FRAMES: about 93 ms queued at 44.1 kHz. The mixer
	// already paints s_mixahead (0.2 s) ahead of the reported position, so the
	// queue is not where latency is decided; it is what the device may drain
	// while the thread sleeps. Four is AV spec 3.3's count.
	constexpr int kBuffers = 4;
	constexpr int kBufferFrames = 1024;

	// The ring, in mono samples: a power of two, because the mixer masks
	// positions with dma.samples - 1. 32768 is 371 ms of stereo at 44.1 kHz,
	// comfortably more than s_mixahead - the SDL device computed the same
	// number from its frame count, and this is the answer it reached.
	constexpr int kRingSamples = 32768;

	ALCdevice *al_device = nullptr;
	ALCcontext *al_context = nullptr;
	ALuint al_source = 0;
	ALuint al_buffers[kBuffers] = {};
	ALenum al_format = AL_FORMAT_STEREO16;

	// Held by the mixer between SNDDMA_BeginPainting and SNDDMA_Submit, and by
	// the thread while it copies out of the ring: the ring is never read half
	// painted. The SDL device used the stream's own lock the same way.
	std::mutex al_ringMutex;
	bool al_painting = false;

	std::thread al_thread;
	std::atomic<bool> al_running{ false };
	// Paused by the window losing focus (SNDDMA_Activate). The thread must not
	// take that stop for an underrun and start the source again.
	std::atomic<bool> al_paused{ false };

	// What the thread did, for the line SNDDMA_Shutdown prints and the bench
	// reads: a device that opened is not a device that was fed.
	std::atomic<int> al_refills{ 0 };
	std::atomic<int> al_underruns{ 0 };
	std::atomic<int> al_errors{ 0 };

	std::atomic<int> dmapos{ 0 };		// mono samples into the ring
	std::vector<short> al_scratch;

	cvar_t *s_alDevice;

	// Log OpenAL errors unconditionally (including Release), rate-limited so
	// a disconnected device cannot flood the console on every 4 ms wake.
	bool AL_CheckError( const char *where )
	{
		const ALenum err = alGetError();
		if ( err == AL_NO_ERROR )
			return true;

		const int n = al_errors.fetch_add( 1, std::memory_order_relaxed );
		if ( n < 8 )
		{
			Com_Printf( S_COLOR_YELLOW "OpenAL: error 0x%x in %s\n", (unsigned)err, where );
		}
		return false;
	}

	bool AL_FillBuffer( ALuint buffer )
	{
		const int want = kBufferFrames * dma.channels;
		const short *ring = reinterpret_cast<const short *>( dma.buffer );
		short *out = al_scratch.data();

		int pos = dmapos.load( std::memory_order_relaxed );
		int done = 0;
		while ( done < want )
		{
			int n = dma.samples - pos;
			if ( n > want - done )
				n = want - done;
			memcpy( out + done, ring + pos, n * sizeof( short ) );
			done += n;
			pos += n;
			if ( pos >= dma.samples )
				pos = 0;
		}
		dmapos.store( pos, std::memory_order_release );

		alBufferData( buffer, al_format, out, want * (ALsizei)sizeof( short ), dma.speed );
		return AL_CheckError( "alBufferData" );
	}

	void AL_ThreadFunc()
	{
		while ( al_running.load() )
		{
			{
				std::lock_guard<std::mutex> lock( al_ringMutex );

				ALint processed = 0;
				alGetSourcei( al_source, AL_BUFFERS_PROCESSED, &processed );
				if ( AL_CheckError( "alGetSourcei(AL_BUFFERS_PROCESSED)" ) )
				{
					while ( processed-- > 0 )
					{
						ALuint buffer = 0;
						alSourceUnqueueBuffers( al_source, 1, &buffer );
						if ( !AL_CheckError( "alSourceUnqueueBuffers" ) || buffer == 0 )
							break;
						if ( !AL_FillBuffer( buffer ) )
							break;
						alSourceQueueBuffers( al_source, 1, &buffer );
						if ( !AL_CheckError( "alSourceQueueBuffers" ) )
							break;
						al_refills++;
					}
				}

				if ( !al_paused.load() )
				{
					ALint state = AL_PLAYING;
					alGetSourcei( al_source, AL_SOURCE_STATE, &state );
					if ( AL_CheckError( "alGetSourcei(AL_SOURCE_STATE)" ) && state != AL_PLAYING )
					{
						alSourcePlay( al_source );
						if ( AL_CheckError( "alSourcePlay" ) )
							al_underruns++;
					}
				}
			}

			// A fifth of one buffer (23 ms): the thread spends almost all of
			// its life here, and wakes often enough that the queue never runs
			// below three buffers.
			std::this_thread::sleep_for( std::chrono::milliseconds( 4 ) );
		}
	}

	int AL_ExpandSampleFrequencyKHzToHz( int khz )
	{
		switch ( khz )
		{
			default:
			case 44: return 44100;
			case 22: return 22050;
			case 11: return 11025;
		}
	}

	ALCdevice *AL_OpenDevice( const char *name )
	{
		ALCdevice *device = alcOpenDevice( ( name && *name ) ? name : nullptr );
		if ( !device && name && *name )
		{
			// A device named in the settings that is not plugged in today is
			// a reason to use the default one, not a reason to be silent.
			Com_Printf( S_COLOR_YELLOW "OpenAL: no device \"%s\", opening the default one\n", name );
			device = alcOpenDevice( nullptr );
		}
		return device;
	}
}

/*
===============
SNDDMA_Init
===============
*/
qboolean SNDDMA_Init( int sampleFrequencyInKHz )
{
	if ( snd_inited )
		return qtrue;

	if ( !s_alDevice )
	{
		s_alDevice = Cvar_Get( "s_alDevice", "", CVAR_ARCHIVE_ND | CVAR_LATCH,
			"OpenAL output device by name, empty for the system default; s_alDevices lists them" );
	}

	const int speed = AL_ExpandSampleFrequencyKHzToHz( sampleFrequencyInKHz );

	al_device = AL_OpenDevice( s_alDevice->string );
	if ( !al_device )
	{
		Com_Printf( "OpenAL: could not open an output device\n" );
		return qfalse;
	}

	// The attributes are asked for, and each extension is checked before its
	// attribute goes in: an OpenAL without it would refuse the whole list.
	std::vector<ALCint> attrs = { ALC_FREQUENCY, speed };
	if ( alcIsExtensionPresent( al_device, "ALC_SOFT_HRTF" ) == ALC_TRUE )
	{
		attrs.push_back( ALC_HRTF_SOFT );
		attrs.push_back( ALC_FALSE );
	}
	if ( alcIsExtensionPresent( al_device, "ALC_SOFT_output_limiter" ) == ALC_TRUE )
	{
		attrs.push_back( ALC_OUTPUT_LIMITER_SOFT );
		attrs.push_back( ALC_TRUE );
	}
	attrs.push_back( 0 );

	al_context = alcCreateContext( al_device, attrs.data() );
	if ( !al_context || alcMakeContextCurrent( al_context ) != ALC_TRUE )
	{
		Com_Printf( "OpenAL: could not create a context\n" );
		if ( al_context )
			alcDestroyContext( al_context );
		alcCloseDevice( al_device );
		al_context = nullptr;
		al_device = nullptr;
		return qfalse;
	}

	// Clear any prior OpenAL error state before creating objects (FND-125).
	alGetError();
	al_errors.store( 0, std::memory_order_relaxed );

	// No Doppler: the source is the whole mix and stands still (AV spec 3.4).
	alDopplerFactor( 0.0f );

	alGenSources( 1, &al_source );
	alGenBuffers( kBuffers, al_buffers );
	if ( !AL_CheckError( "alGenSources/alGenBuffers" ) || !al_source || !al_buffers[0] )
	{
		Com_Printf( "OpenAL: could not create the output source\n" );
		SNDDMA_Shutdown();
		return qfalse;
	}

	// The mix is where the listener is and already panned.
	alSourcei( al_source, AL_SOURCE_RELATIVE, AL_TRUE );
	alSource3f( al_source, AL_POSITION, 0.0f, 0.0f, 0.0f );
	alSourcef( al_source, AL_ROLLOFF_FACTOR, 0.0f );
	const bool direct = alIsExtensionPresent( "AL_SOFT_direct_channels" ) == AL_TRUE;
	if ( direct )
		alSourcei( al_source, AL_DIRECT_CHANNELS_SOFT, AL_TRUE );
	AL_CheckError( "alSource setup" );

	dmapos.store( 0, std::memory_order_release );
	dma.samplebits = 16;
	dma.channels = 2;
	dma.samples = kRingSamples;
	dma.submission_chunk = 1;
	dma.speed = speed;
	dma.buffer = (byte *)calloc( 1, dma.samples * ( dma.samplebits / 8 ) );
	if ( !dma.buffer )
	{
		Com_Printf( "OpenAL: failed to allocate DMA ring buffer\n" );
		SNDDMA_Shutdown();
		return qfalse;
	}
	al_format = AL_FORMAT_STEREO16;
	al_scratch.assign( kBufferFrames * dma.channels, 0 );

	// Primed with the ring, which is silence: the source starts on something.
	for ( ALuint buffer : al_buffers )
	{
		if ( !AL_FillBuffer( buffer ) )
		{
			Com_Printf( "OpenAL: failed to prime output buffers\n" );
			SNDDMA_Shutdown();
			return qfalse;
		}
	}
	alSourceQueueBuffers( al_source, kBuffers, al_buffers );
	alSourcePlay( al_source );
	if ( !AL_CheckError( "alSourceQueueBuffers/alSourcePlay" ) )
	{
		Com_Printf( "OpenAL: failed to start playback on output source\n" );
		SNDDMA_Shutdown();
		return qfalse;
	}

	ALCint deviceRate = 0;
	alcGetIntegerv( al_device, ALC_FREQUENCY, 1, &deviceRate );
	const ALchar *renderer = alGetString( AL_RENDERER );
	const ALchar *version = alGetString( AL_VERSION );

	// THE LINE THE BENCH READS. It is printed after the source was told to
	// play, so a device that failed anywhere above does not reach it.
	Com_Printf( "OpenAL device is \"%s\".\n", alcGetString( al_device, ALC_DEVICE_SPECIFIER ) );
	Com_Printf( "  %s %s, mixer %d Hz, device %d Hz, %d-frame buffers x %d%s\n",
		renderer ? renderer : "?", version ? version : "?", speed, deviceRate,
		kBufferFrames, kBuffers, direct ? ", direct channels" : "" );

	al_paused.store( false );
	al_running.store( true );
	al_thread = std::thread( AL_ThreadFunc );

	Cmd_AddCommand( "s_alDevices", S_ListOutputDevices_f );

	snd_inited = qtrue;
	return qtrue;
}

/*
===============
SNDDMA_GetDMAPos
===============
*/
int SNDDMA_GetDMAPos( void )
{
	return dmapos.load( std::memory_order_acquire );
}

/*
===============
SNDDMA_Shutdown
===============
*/
void SNDDMA_Shutdown( void )
{
	if ( !snd_inited && !al_device && !al_context && !al_source
		&& !al_thread.joinable() && !dma.buffer )
	{
		return;
	}

	Com_Printf( "Closing OpenAL device...\n" );

	Cmd_RemoveCommand( "s_alDevices" );
	al_running.store( false, std::memory_order_release );
	if ( al_painting )
	{
		// If Sys_Exit called us mid-paint, release the lock before joining al_thread.
		al_painting = false;
		al_ringMutex.unlock();
	}
	if ( al_thread.joinable() )
		al_thread.join();

	// THE SECOND LINE THE BENCH READS: how much of the ring went to the device.
	// Underruns are counted and not judged - a loaded machine that starves the
	// thread is heard as a gap, and the count is where to look for it.
	if ( dma.speed > 0 )
	{
		Com_Printf( "OpenAL: fed %d buffer(s), %.1f s of sound, %d underrun(s)\n",
			al_refills.load(), (double)al_refills.load() * kBufferFrames / dma.speed,
			al_underruns.load() );
	}
	al_refills.store( 0 );
	al_underruns.store( 0 );

	if ( al_source )
	{
		alSourceStop( al_source );
		alSourcei( al_source, AL_BUFFER, 0 );
		alDeleteSources( 1, &al_source );
		al_source = 0;
	}
	if ( al_buffers[0] )
	{
		alDeleteBuffers( kBuffers, al_buffers );
		memset( al_buffers, 0, sizeof( al_buffers ) );
	}
	alcMakeContextCurrent( nullptr );
	if ( al_context )
	{
		alcDestroyContext( al_context );
		al_context = nullptr;
	}
	if ( al_device )
	{
		alcCloseDevice( al_device );
		al_device = nullptr;
	}

	free( dma.buffer );
	dma.buffer = nullptr;
	dmapos.store( 0, std::memory_order_release );
	snd_inited = qfalse;
	Com_Printf( "OpenAL device shut down.\n" );
}

/*
===============
SNDDMA_BeginPainting
===============
*/
void SNDDMA_BeginPainting( void )
{
	if ( !snd_inited )
		return;
	al_ringMutex.lock();
	al_painting = true;
}

/*
===============
SNDDMA_Submit
===============
*/
void SNDDMA_Submit( void )
{
	// Unlocked only by the caller that locked it: the device may have gone
	// away between the two, and an unlock of a mutex nobody holds is undefined.
	if ( !al_painting )
		return;
	al_painting = false;
	al_ringMutex.unlock();
}

/*
===============
SNDDMA_Activate

(De)activates sound playback when the window gains or loses focus
===============
*/
void SNDDMA_Activate( qboolean activate )
{
	if ( activate )
		S_ClearSoundBuffer();

	// Hold al_ringMutex across al_paused and alSourcePlay/Pause so the streaming
	// thread cannot race pause against its underrun restart (FND-96).
	std::lock_guard<std::mutex> lock( al_ringMutex );
	if ( !al_source )
		return;

	al_paused.store( !activate, std::memory_order_release );
	if ( activate )
		alSourcePlay( al_source );
	else
		alSourcePause( al_source );
	AL_CheckError( activate ? "SNDDMA_Activate(play)" : "SNDDMA_Activate(pause)" );
}

/*
===============
S_ListOutputDevices_f

The names s_alDevice takes, as OpenAL spells them.
===============
*/
static void S_ListOutputDevices_f( void )
{
	const bool all = alcIsExtensionPresent( nullptr, "ALC_ENUMERATE_ALL_EXT" ) == ALC_TRUE;
	const ALCchar *list = alcGetString( nullptr, all ? ALC_ALL_DEVICES_SPECIFIER : ALC_DEVICE_SPECIFIER );
	int count = 0;
	// Names, each ended by a zero, the whole list ended by a second one.
	for ( const ALCchar *name = list; name && *name; name += strlen( name ) + 1 )
		Com_Printf( "  %2d: %s\n", count++, name );
	Com_Printf( "%d OpenAL output device(s); s_alDevice \"%s\"\n", count,
		s_alDevice ? s_alDevice->string : "" );
}
