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

// R_ImageDimsAccepted
static qboolean R_ImageDimsAccepted( const char *name, int width, int height )
{
	if ( width <= 0 || height <= 0 || width > MAX_TEXTURE_SIZE || height > MAX_TEXTURE_SIZE ) {
		CL_RefPrintf( PRINT_ALL, "Refusing to load invalid-dims(%d,%d) pic \"%s\"...\n",
			width, height, name );
		return qfalse;
	}

	// Non-power-of-two retail textures (e.g. EF1 borg/wall3 128x129) are resampled
	// cleanly to power-of-two by R_ImagePlanUpload / ResampleTexture during upload.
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

// R_ImagePipeApply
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

// R_ImagePipeDecodeJob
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

// R_ImagePipeDrain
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

// R_ImagePipeInit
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

// R_ImagePipeLoad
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
