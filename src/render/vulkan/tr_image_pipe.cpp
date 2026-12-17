/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// tr_image_pipe.cpp - handing out a picture before its pixels exist - LOAD-01.
//
// WHAT THE MEASUREMENT SAID, and it decided the shape rather than the size.
// A retail load on the card: 880 ms of decoding across 708 files, and 1628 ms
// of OTHER work sitting between those decodes, in pieces of half a millisecond
// to five - 57 of 698 decodes follow the previous one immediately, the rest
// have a gap in front of them. So there is somewhere to put the decoding. But
// there is nothing to run ahead of: nobody knows the next picture's name until
// the shader that asks for it has been parsed, and 2256 of 2343 register-model
// calls decode nothing at all. A fan-out has nothing to fan.
//
// So the shape is a PIPELINE, and the sentence is not "decode early" but "do
// not wait behind". R_FindImageFile returns an image_t the moment the file has
// been read, with its VkImage and its descriptor slot already made - which is
// what the shader parser was actually waiting for - and the pixels catch up.
//
// WHAT MAKES THAT POSSIBLE is that the size is needed synchronously and the
// pixels are not. The size decides the power-of-two refusal, image->width, and
// vk_create_image; and a JPEG, PNG or Targa header gives it in a hundred bytes
// against five milliseconds for a decode. That the header always agrees with
// the decoder is not assumed: it is checked on every file the engine reads and
// printed at the end of the load, and it was 1369 retail files with zero
// disagreements before a line of this was written.
//
// WHAT THIS COMMIT DOES NOT DO IS THREADS. Everything here still happens on the
// main thread - the drain decodes what the queue holds. That is deliberate:
// this is where the structural risk lives (an image_t that exists before its
// pixels, a VkImage created from a plan rather than from a resample, a gap
// during which something could sample it), and it is worth being wrong about
// on one thread first. The decoders are already ready to move - see
// tr_image_decode.cpp for the allocator and the console sink that took two
// commits on their own.
//
// THE GAP, which is the thing to be afraid of. Between R_AllocImage and the
// drain the image is in the hash table and in the pool, and its VkImage exists
// with undefined contents. Anything that samples it in that window draws
// garbage. So the queue is drained at the top of every frame, before anything
// is recorded, and at the end of registration. Those two are not belt and
// braces: registration ends without a frame in between often enough, and a
// frame can be drawn mid-registration by the loading screen.

#include "../../server/exe_headers.h"

#include "tr_local.h"
#include "../common/image_header.h"
#include "../../core/jobs.h"
#include "asset/ktx2.h"

// How much room a decoder gets to complain in while it is on a worker. Long
// enough for a handful of libjpeg's lines; a decoder that says more than this
// says so - DF3_SinkDropped is replayed with the rest.
#define DF3_PIPE_SINK	1024

typedef struct imagePending_s {
	struct imagePending_s	*next;
	image_t					*image;
	df3ImageFile_t			file;

	// Filled by the worker, read by the drain. Nothing else touches them, and
	// the counter is what orders the two.
	df3Jobs::Counter		counter;
	byte					*pic;
	int						width;
	int						height;
	char					said[DF3_PIPE_SINK];
} imagePending_t;

static imagePending_t	*tr_pipeHead;
static imagePending_t	*tr_pipeTail;
static int				tr_pipeCount;

// What the load did, reported beside the rest of the image cost. "deferred" is
// how many pictures were handed out before their pixels; "straight" is how many
// went the old way because the pipeline could not take them; "late" counts the
// ones whose decode failed after the handle was out, which is the case with no
// good answer and therefore the one worth watching.
static int	tr_pipeDeferred;
static int	tr_pipeStraight;
static int	tr_pipeLate;
static int	tr_pipeResized;
static int	tr_pipeDrains;

// THE QUESTION THE WHOLE TASK IS ABOUT. "ready" is a picture whose decode had
// already finished by the time the drain reached it - the decode was hidden.
// "waited" is one the drain had to stand and wait for, and the time it stood
// there. A pipeline whose every picture is "waited" is a pipeline that has
// moved the work without hiding any of it, and the report has to be able to
// say so.
static int		tr_pipeReady;
static int		tr_pipeWaited;
static int64_t	tr_pipeWaitNs;

/*
=================
R_ImageDimsAccepted

The power-of-two refusal, moved in front of the decode.

It used to run on the decoded size and it now runs on the header's, which is the
same number - that is what the header gate measured. Moving it matters because
the alternative is refusing a picture after an image_t for it is already in the
hash table, and taking one back out is a worse problem than this check is.

The old version also leaked: it returned NULL with the decoded pixels still
allocated, which for a 2048x2048 refusal is sixteen megabytes. Nothing in the
retail data trips it, so nothing ever noticed.
=================
*/
static qboolean R_ImageDimsAccepted( const char *name, int width, int height )
{
	if ( ( width & ( width - 1 ) ) || ( height & ( height - 1 ) ) ) {
		CL_RefPrintf( PRINT_ALL, "Refusing to load non-power-2-dims(%d,%d) pic \"%s\"...\n",
			width, height, name );
		return qfalse;
	}

	return qtrue;
}

/*
=================
R_ImageMapGreyScale

r_mapGreyScale, which walks the pixels and so belongs with them rather than with
the handle. Unchanged from where it used to sit inside R_FindImageFile.
=================
*/
static void R_ImageMapGreyScale( byte *pic, int width, int height )
{
	byte	*img;
	int		i;

	if ( pic == nullptr || !tr.mapLoading || r_mapGreyScale->value <= 0 ) {
		return;
	}

	for ( i = 0, img = pic; i < width * height; i++, img += 4 ) {
		if ( r_mapGreyScale->integer ) {
			byte luma = LUMA( img[0], img[1], img[2] );
			img[0] = luma;
			img[1] = luma;
			img[2] = luma;
		}
		else {
			float luma = LUMA( img[0], img[1], img[2] );
			img[0] = LERP( img[0], luma, r_mapGreyScale->value );
			img[1] = LERP( img[1], luma, r_mapGreyScale->value );
			img[2] = LERP( img[2], luma, r_mapGreyScale->value );
		}
	}
}

/*
=================
R_ImagePipeApply

The pixels have arrived. Put them in the image that was handed out for them.

THREE THINGS CAN HAVE GONE WRONG by now, and each has an answer rather than an
assumption:

  THE DECODE FAILED. The handle is already out and something is drawing with
  it, so there is no returning NULL. The image is filled with nothing, which
  reads as black, and the file is named in a warning. A file that exists, whose
  header this engine understood, and which then failed to decode is a broken
  installation.

  THE SIZE MOVED. The decoder disagreed with the header. That has never once
  happened over 1369 retail files, and it is answered rather than asserted:
  the image takes the decoder's size and vk_upload_image_prepared builds it
  again to fit.

  A CVAR MOVED. r_picmip between the handle and the drain changes the planned
  size. Same answer, same count - vk_upload_image_prepared notices that what it
  generated does not fit what was created and rebuilds.
=================
*/
static void R_ImagePipeApply( image_t *image, byte *pic, int width, int height )
{
	if ( pic == nullptr ) {
		tr_pipeLate++;

		CL_RefPrintf( PRINT_WARNING,
			"the pixels for \"%s\" never arrived: the file was read and its "
			"header understood, and then the decoder refused it. The picture is "
			"black. LOAD-01\n", image->imgName );

		vk_upload_image_prepared( image, nullptr );
		return;
	}

	if ( width != (int)image->width || height != (int)image->height ) {
		tr_pipeResized++;

		CL_RefPrintf( PRINT_WARNING,
			"\"%s\" was handed out as %ix%i and decoded as %ix%i. The image is "
			"being built again - see src/render/common/image_header.h\n",
			image->imgName, image->width, image->height, width, height );

		image->width = width;
		image->height = height;
	}

	R_ImageMapGreyScale( pic, width, height );

	vk_upload_image_prepared( image, pic );

	R_ImageFreePixels( pic );
}

/*
=================
R_ImagePipeDecodeJob

The decode, on whichever thread the pool gives it.

WHAT IT IS ALLOWED TO TOUCH is R_ImageDecodeOnly and nothing else: pixels from
malloc, and a sink of its own for anything the decoder wants to say. The
filesystem buffer is not freed here, no counter moves, and nothing is printed -
all of that is R_ImageCollectLoad, on the thread that owns those globals.

The sink is not politeness. libjpeg calls its error handler from inside the
decode, and that handler used to reach CL_RefPrintf, which writes into a console
buffer with no lock. Rare is not safe; it is only hard to reproduce.
=================
*/
static void R_ImagePipeDecodeJob( void *user, unsigned index ) noexcept
{
	imagePending_t	*p = (imagePending_t *)user;

	(void)index;

	R_ImageDecodeSinkBegin( p->said, sizeof( p->said ) );
	R_ImageDecodeOnly( &p->file, &p->pic, &p->width, &p->height );
	R_ImageDecodeSinkEnd();
}

static void R_ImagePipePush( image_t *image, const df3ImageFile_t *f )
{
	imagePending_t	*p = (imagePending_t *)R_Malloc( sizeof( *p ), TAG_TEMP_WORKSPACE, qfalse );

	p->next = nullptr;
	p->image = image;
	p->file = *f;
	p->pic = nullptr;
	p->width = 0;
	p->height = 0;
	p->said[0] = '\0';
	p->counter.pending.store( 0 );

	if ( tr_pipeTail != nullptr ) {
		tr_pipeTail->next = p;
	} else {
		tr_pipeHead = p;
	}

	tr_pipeTail = p;
	tr_pipeCount++;
	tr_pipeDeferred++;

	// ON THE LIST BEFORE IT IS DISPATCHED. A worker can finish before Dispatch
	// returns, and a drain from another point in the frame must find the entry
	// whichever of the two happened first.
	df3Jobs::Dispatch( R_ImagePipeDecodeJob, p, 1, 0, &p->counter );
}

/*
=================
R_ImagePipeDrain

Everything outstanding, in the order it was asked for.

IN ORDER, and that is not decoration. The queue is drained before a frame is
recorded, and a frame draws whatever is on screen; a picture that was asked for
first is the one most likely to be wanted first. It also keeps the decode order
identical to the order the old single-threaded path used, which is what makes
the before-and-after screenshots comparable at all.

fallthrough is qfalse here, and that is the whole difference the deferred path
pays for: the handle is out under this name, so trying the next extension would
mean quietly loading a different file behind a size that has already been
promised.
=================
*/
void R_ImagePipeDrain( void )
{
	if ( tr_pipeHead == nullptr ) {
		return;
	}

	tr_pipeDrains++;

	while ( tr_pipeHead != nullptr ) {
		imagePending_t	*p = tr_pipeHead;
		byte			*pic;
		int				width, height;

		tr_pipeHead = p->next;
		if ( tr_pipeHead == nullptr ) {
			tr_pipeTail = nullptr;
		}
		tr_pipeCount--;

		if ( df3Jobs::IsBusy( &p->counter ) ) {
			const int64_t	began = Sys_Nanoseconds();

			df3Jobs::Wait( &p->counter );

			tr_pipeWaited++;
			tr_pipeWaitNs += Sys_Nanoseconds() - began;
		}
		else {
			df3Jobs::Wait( &p->counter );
			tr_pipeReady++;
		}

		pic = p->pic;
		width = p->width;
		height = p->height;

		// What the decoder had to say, in one piece, next to the file that
		// caused it - and on the thread that owns the console.
		R_ImageDecodeSinkReplay( p->said );

		R_ImageCollectLoad( &p->file, pic, width, height );
		R_ImagePipeApply( p->image, pic, width, height );

		R_Free( p );
	}
}

/*
=================
R_ImagePipeCancel

Waits for every queued decode job and discards its result without touching
p->image or Vulkan. Called from RE_Shutdown before vk_delete_textures() frees
image_t entries so a late drain cannot write into freed memory (FND-75).
=================
*/
void R_ImagePipeCancel( void )
{
	while ( tr_pipeHead != nullptr ) {
		imagePending_t *p = tr_pipeHead;

		tr_pipeHead = p->next;
		if ( tr_pipeHead == nullptr ) {
			tr_pipeTail = nullptr;
		}
		tr_pipeCount--;

		df3Jobs::Wait( &p->counter );

		if ( p->pic != nullptr ) {
			R_ImageFreePixels( p->pic );
			p->pic = nullptr;
		}

		R_ImageAbandonLoad( &p->file );
		R_Free( p );
	}
}

/*
=================
R_ImagePipeInit

The pool, started where the image system is.

IT IS A GLOBAL AND Init() SHUTS DOWN WHATEVER WAS THERE, so calling this from
R_Init is also what makes vid_restart work: the old workers are joined before
the new ones exist. Nothing else in the tree owns the pool yet - it was built,
tested and left switched off in August, waiting for a measurement to ask for it,
and this is the measurement asking.

A pool of nought is not a broken pool. df3Jobs::Dispatch with no workers runs
the job on the thread that dispatched it, so r_imageThreads 0 gives back exactly
the single-threaded pipeline, which is the control every number here needs.
=================
*/
void R_ImagePipeInit( void )
{
	R_ImagePipeCancel();
	df3Jobs::Init( r_imageThreads->integer );

	// LOAD-15: the loader asks this rather than the cvar - see the note beside
	// it in tr_image_load.cpp. WorkerCount rather than the cvar's own value,
	// because -1 means "one per core" and what the loader needs to know is
	// whether anybody is actually going to run the read.
	extern int	tr_imageDeferReads;

	tr_imageDeferReads = df3Jobs::WorkerCount();

	CL_RefPrintf( PRINT_ALL, "image decoding: %i worker(s)\n",
		df3Jobs::WorkerCount() );
}

int R_ImagePipePending( void )
{
	return tr_pipeCount;
}

void R_ImagePipeReport( void )
{
	int	prepared, rebuilt;

	R_ImageFillReport( &prepared, &rebuilt );

	if ( tr_pipeDeferred == 0 && tr_pipeStraight == 0 ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL,
		"image pipe: %i deferred, %i straight, %i drain(s) on %i worker(s); "
		"%i filled in place, %i rebuilt, %i resized, %i NEVER ARRIVED\n",
		tr_pipeDeferred, tr_pipeStraight, tr_pipeDrains, df3Jobs::WorkerCount(),
		prepared, rebuilt, tr_pipeResized, tr_pipeLate );

	// AND WHETHER ANY OF IT WAS ACTUALLY HIDDEN.
	if ( tr_pipeReady > 0 || tr_pipeWaited > 0 ) {
		CL_RefPrintf( PRINT_ALL,
			"  %-12s %i decode(s) were already done, %i were waited for, %i ms of waiting\n",
			"hidden", tr_pipeReady, tr_pipeWaited, (int)( tr_pipeWaitNs / 1000000 ) );
	}

	tr_pipeDeferred = 0;
	tr_pipeStraight = 0;
	tr_pipeDrains = 0;
	tr_pipeResized = 0;
	tr_pipeLate = 0;
	tr_pipeReady = 0;
	tr_pipeWaited = 0;
	tr_pipeWaitNs = 0;
}

/*
=================
R_ImagePipeLoad

What R_FindImageFile does once it knows the name is not already loaded.

Four ways out, and only the last of them is the pipeline:

  nothing was read              - the name does not exist. NULL, as before.
  the header was not recognised - the decoder is the only thing that knows how
                                  big it is, so decode first and create after,
                                  exactly as the engine always did.
  the plan needs the pixels     - r_texturebits at sixteen or below picks
                                  between two packed formats by looking for a
                                  used alpha channel. Same answer: decode first.
  everything is known           - create the image and its descriptor slot now,
                                  queue the decode, and return.
=================
*/
image_t *R_ImagePipeLoad( const char *name, imgFlags_t flags, uint32_t type )
{
	df3ImageFile_t	f;
	image_t			*image;
	imagePlan_t		plan;
	byte			*pic;
	int				width, height;

	if ( !R_ImageBeginLoad( name, &f ) ) {
		return nullptr;
	}

	// AST-35: KTX2 textures carry GPU-ready BC4/BC5/BC6H/BC7/RGBA blocks and mip
	// chains, so parse and upload them directly with zero RGBA decode, resample,
	// or runtime block compression. If the GPU lacks support for the KTX2 format
	// or the file is corrupt, fall through cleanly to the next candidate (.png).
	if ( f.headerFormat == DF3_IMGHDR_KTX2 ) {
		tr_pipeStraight++;
		df3::ktx2::Image ktx;
		if ( R_ImageFinishKtx2( &f, ktx ) ) {
			if ( !vk_ktx2_format_supported( ktx.vkFormat ) ) {
				CL_RefPrintf( PRINT_WARNING,
					"KTX2: GPU does not support VkFormat %u for '%s'; falling back\n",
					ktx.vkFormat, f.name );
			} else if ( !R_ImageDimsAccepted( name, (int)ktx.width, (int)ktx.height ) ) {
				return nullptr;
			} else {
				return R_CreateImageFromKtx2( name, ktx, flags, type );
			}
		}
		// Fall through to non-KTX2 candidates (e.g. .png beside .ktx2).
		R_ImageFinishLoad( &f, &pic, &width, &height, qtrue );
		if ( pic == nullptr ) {
			return nullptr;
		}
		if ( !R_ImageDimsAccepted( name, width, height ) ) {
			R_ImageFreePixels( pic );
			return nullptr;
		}
		R_ImageMapGreyScale( pic, width, height );
		image = R_CreateImage( name, pic, width, height, flags, 0, type );
		R_ImageFreePixels( pic );
		return image;
	}

	// NOT WHILE A FRAME IS BEING RECORDED, and this is the fix for a validation
	// error rather than a precaution.
	//
	// The window between the handle and the drain is closed by draining at the
	// top of every frame - which is right for everything that registers between
	// frames, and useless for the one thing that does not. RmlUi loads a texture
	// WHILE IT DRAWS: the interface is built during the frame, past the drain,
	// and the image is sampled in the same command buffer it was created in. The
	// layer said so by name:
	//
	//   vkQueueSubmit(): command buffer expects VkImage ... to be in layout
	//   SHADER_READ_ONLY_OPTIMAL - instead, current layout is UNDEFINED
	//
	// Twice per run, both immediately after "RmlUi: showing rml/main.rml".
	//
	// Guarding every place an image becomes a descriptor would be three call
	// sites today and a fourth one somebody adds later. vk.frame_count is
	// non-zero exactly while a command buffer is open, so asking it here closes
	// the window by construction: inside a frame the picture is decoded before
	// anything can see it, as it always was. It costs nothing where the work is
	// - a map load registers between frames, not inside one.
	if ( f.headerFormat == DF3_IMGHDR_NONE || !r_imagePipe->integer ||
		vk.frame_count > 0 ) {
		tr_pipeStraight++;

		R_ImageFinishLoad( &f, &pic, &width, &height, qtrue );

		if ( pic == nullptr ) {
			return nullptr;
		}

		if ( !R_ImageDimsAccepted( name, width, height ) ) {
			R_ImageFreePixels( pic );
			return nullptr;
		}

		R_ImageMapGreyScale( pic, width, height );

		image = R_CreateImage( name, pic, width, height, flags, 0, type );
		R_ImageFreePixels( pic );
		return image;
	}

	// From the header, before anything has been created for it - see the note
	// over R_ImageDimsAccepted.
	if ( !R_ImageDimsAccepted( name, f.headerWidth, f.headerHeight ) ) {
		R_ImageAbandonLoad( &f );
		return nullptr;
	}

	image = R_AllocImage( name, f.headerWidth, f.headerHeight, flags, 0, type );

	if ( vk.device == VK_NULL_HANDLE ) {
		image->uploadWidth = f.headerWidth;
		image->uploadHeight = f.headerHeight;
		image->mipLevels = 1;
		image->layers = 1;
		R_ImageAbandonLoad( &f );
		return image;
	}

	// PLANNED FROM THE REAL image_t, NOT FROM A COPY OF ITS ARGUMENTS.
	// R_AllocImage adds flags of its own - an external lightmap atlas gets
	// NO_COMPRESSION and NOSCALE from its name - and a plan made before that
	// would be a plan for a different picture.
	if ( !R_ImagePlanUpload( image, nullptr, qtrue, &plan ) ) {
		tr_pipeStraight++;

		// Nothing has seen this image yet, so the fallthrough is still safe:
		// the handle is not out until this function returns.
		R_ImageFinishLoad( &f, &pic, &width, &height, qtrue );
		R_ImagePipeApply( image, pic, width, height );
		return image;
	}

	image->internalFormat = plan.format;
	image->uploadWidth = plan.scaledWidth;
	image->uploadHeight = plan.scaledHeight;
	image->mipLevels = plan.mipLevels;
	image->layers = 1;

	vk_create_image( image, plan.scaledWidth, plan.scaledHeight, plan.mipLevels );

	R_ImagePipePush( image, &f );

	return image;
}
