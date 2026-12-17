/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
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

#pragma once

// The engine functions the renderer calls. These files used to reach the engine
// through the refimport table, which is gone; the declarations are here so that
// the image loaders and the noise table can call Com_Printf and the filesystem
// by name like everything else in the renderer does.
// LOAD-15: df3FileLoc_t, which both sides of the engine interface name.
// tr_engine_api.h deliberately includes nothing, so it comes in ahead of it.
#include "../../core/file_loc.h"
#include "tr_engine_api.h"

#include "../common/tr_public.h"
#include "tr_font.h"


/*
================================================================================
Noise Generation
================================================================================
*/
// Initialize the noise generator.
void R_NoiseInit( void );

// Get random 4-component vector.
float R_NoiseGet4f( float x, float y, float z, float t );

// Get the noise time.
float GetNoiseTime( int t );

/*
================================================================================
 Image Loading
================================================================================
*/
// Initialize the image loader.
void R_ImageLoader_Init();

typedef void (*ImageLoaderFn)( const char *filename, byte **pic, int *width, int *height );
// The same decode with the file already read - LOAD-01. Every loader has
// both, and the buffer one is the half a worker thread could run.
typedef void (*ImageBufferLoaderFn)( const char *filename, byte *buf, long len, byte **pic, int *width, int *height );

// Adds a new image loader to handle a new image type. The extension should not
// begin with a period (a full stop).
qboolean R_ImageLoader_Add( const char *extension, ImageLoaderFn imageLoader, ImageBufferLoaderFn bufferLoader );

// Load an image from file.
void R_LoadImage( const char *shortname, byte **pic, int *width, int *height );

// What decoding the pictures cost. See the note in tr_image_load.cpp.
typedef enum {
	DF3_IMG_TGA,
	DF3_IMG_JPG,
	DF3_IMG_PNG,
	DF3_IMG_KTX2,
	DF3_IMG_OTHER,

	DF3_IMG_FORMATS
} df3ImageFormat_t;

extern int tr_imageLoads;
extern int tr_imageLoadMs;
extern int tr_imageTexels;

// The decode total in nanoseconds, read as a delta by a caller that wants to
// know how much of ITS time went on pictures - LOAD-05. Nothing prints it.
extern int64_t tr_imageLoadNs;

// Reading is not decoding. See the note in tr_image_load.cpp: a texture in a
// retail pk3 is a deflated zip entry, and every picture loader has to go
// through this rather than call FS_ReadFile itself so that the two halves can
// be told apart.
extern int64_t tr_imageReadNs;
extern int tr_imageReadFiles;
extern int tr_imageReadBytes;

long R_ImageReadFile( const char *name, void **buffer );

// Prints the totals and the per-format breakdown, then clears them.
void R_ImageLoadReport( void );

// The decode-gap window is one load - LOAD-01. Reset where the negative cache
// is: R_InitImages, which is a map change, a vid_restart and an fs_restart.
void R_ImageDecodeGapReset( void );

// Forget which picture names were not there. Called wherever the filesystem
// could have changed under us - LOAD-06.
void R_ForgetMissingImages( void );

// And how many pictures ONE registration call decodes - the number that decides
// whether a batch exists to hand a job pool. See the note in tr_image_load.cpp.
typedef enum {
	DF3_REG_MODEL,
	DF3_REG_SHADER,
	DF3_REG_SHADER_NOMIP,
	DF3_REG_SKIN,

	DF3_REG_KINDS
} df3RegKind_t;

void R_RegisterBatchEnter( int kind );
void R_RegisterBatchLeave( void );
void R_RegisterBatchReport( void );

// Load raw image data from TGA image.
void LoadTGA( const char *name, byte **pic, int *width, int *height );

// Load raw image data from JPEG image.
void LoadJPG( const char *filename, byte **pic, int *width, int *height );

// Load raw image data from PNG image.
void LoadPNG( const char *filename, byte **data, int *width, int *height );

// Load raw image data from JPEG input. Compiled for both games - the definition
// never was conditional - and now declared for both too.
void LoadJPGFromBuffer( byte *inputBuffer, size_t len, byte **pic, int *width, int *height );

// The decode half of the other two, with the file already in memory - LOAD-01.
// See the long note in tr_image_tga.cpp.
void LoadTGAFromBuffer( const char *name, byte *buffer, long len, byte **pic, int *width, int *height );
void LoadPNGFromBuffer( const char *filename, byte *buf, long len, byte **data, int *width, int *height );
void LoadJPGFromFileBuffer( const char *name, byte *buffer, long len, byte **pic, int *width, int *height );

/*
A PICTURE FOUND AND READ, WAITING TO BE DECODED - LOAD-01.

The token between the half of a load that must run where the filesystem is and
the half that can run anywhere. R_ImageBeginLoad fills one; R_ImageFinishLoad
consumes it and frees the bytes. Nothing outside the loader reads the fields:
they are here because the caller has to hold one, not because it has to
understand one.

It carries its own search cursor and its own bookkeeping rather than leaving
them in file statics, and that is the whole reason it is a struct. With the two
halves apart, a second load can begin before the first has finished - which is
the point - and a static holding "which format answered" or "what the header
said" would then be describing the wrong picture.
*/
typedef struct {
	char		name[MAX_QPATH];	// the candidate that answered, with its extension
	char		wanted[MAX_QPATH];	// the name the caller asked for
	byte		*file;				// the filesystem's buffer; the second half frees it
	long		len;
	int			headerWidth;		// what the header said, 0 if it was not recognised
	int			headerHeight;
	int			headerFormat;		// df3ImageHeaderFormat_t
	int			slot;				// which format is charged for the time
	int			probe;				// where the search across extensions got to
	void		*decode;			// ImageBufferLoaderFn for this candidate
	int64_t		startedNs;
	int			startedMs;
	// What the decode itself cost, measured where it ran. With the decode on a
	// worker, wall clock from the read to the collect is mostly waiting, and
	// charging that to a picture would make the format breakdown a report on
	// the queue rather than on the decoders.
	int64_t		decodeNs;
	// LOAD-15: where the file is, when the bytes have not been moved yet.
	//
	// Reading a picture out of a pack is inflate, and inflate is the largest
	// thing left in a load. It is also the one part of a read that needs
	// nothing but two buffers, so it can happen on the worker that is going to
	// decode the picture anyway - which is 23 threads rather than 2x.
	//
	// What the main thread cannot hand over is the SIZE. LOAD-01 creates the
	// image_t before the pixels exist and fills it later, so the dimensions
	// have to be known here. They come out of the header, and the header is at
	// the front of the file - so the main thread inflates a bounded prefix and
	// nothing more, and the worker inflates the whole thing when it gets there.
	//
	// If the header cannot be read from that prefix, deferred stays false and
	// the whole file is read here, exactly as before. That branch already
	// existed for files with no recognisable header at all.
	//
	// ownMalloc says which free to use. The filesystem's buffer comes from the
	// zone, and the zone has no lock, so a buffer a worker allocated is plain
	// malloc and has to go back the same way.
	df3FileLoc_t	loc;
	qboolean		deferredRead;
	qboolean		ownMalloc;
} df3ImageFile_t;

// The half that must run where the filesystem is. qfalse means nothing was
// read - a name in the negative cache, or no candidate that exists.
qboolean R_ImageBeginLoad( const char *shortname, df3ImageFile_t *f );

// The half that can run anywhere. Frees the bytes either way.
//
// fallthrough is what the old single-call path did and the deferred one cannot:
// a file that reads but does not decode is tried again at the next extension.
// That needs the filesystem, so a caller that has already handed out a handle
// for this picture passes qfalse and gets no pixels instead.
void R_ImageFinishLoad( df3ImageFile_t *f, byte **pic, int *width, int *height,
	qboolean fallthrough );

// AST-35: Finish a KTX2 load (f->headerFormat == DF3_IMGHDR_KTX2) directly into
// df3::ktx2::Image without RGBA decode, or load a KTX2 directly by VFS name.
namespace df3 { namespace ktx2 { struct Image; } }
qboolean R_ImageFinishKtx2( df3ImageFile_t *f, df3::ktx2::Image &out );
qboolean R_LoadKtx2ByName( const char *shortname, df3::ktx2::Image &out );

/*
THE SAME SECOND HALF, CUT AGAIN, ALONG THE THREAD BOUNDARY - LOAD-01.

R_ImageFinishLoad is the two of these in a row, and it is what a caller on the
main thread should keep using. A caller that runs the decode on a worker needs
them apart, because only ONE of them is safe there.

  R_ImageDecodeOnly   the decode and nothing else. Touches the pixel allocator,
                      which is malloc, and the decode sink, which is per-thread.
                      Does not free the file, does not move a counter, does not
                      print.

  R_ImageCollectLoad  everything else: the filesystem's buffer freed, the
                      counters, the header cross-check, the gap between decodes,
                      the negative cache. Every one of those is a global with no
                      lock, so this runs where it always did.

The split is the whole thread boundary, said in two function names rather than
in a comment somebody has to find.
*/
void R_ImageDecodeOnly( df3ImageFile_t *f, byte **pic, int *width, int *height );
void R_ImageCollectLoad( df3ImageFile_t *f, byte *pic, int width, int height );

// Give up without decoding, and free the bytes. For a caller that has read a
// file and then decided it does not want the picture after all.
void R_ImageAbandonLoad( df3ImageFile_t *f );

/*
WHAT A DECODER IS ALLOWED TO TOUCH - LOAD-01. See tr_image_decode.cpp.

Decoded pixels come from here and go back here, and never through the zone: the
zone is one global free list with no lock, and it is what stood between the
three decoders above and a worker thread. The buffer that R_LoadImage and
R_LoadHDRImage hand back is one of these, so every caller frees it with
R_ImageFreePixels - Z_Free on one of these is a corrupted heap, and
tools/ci/check_image_pixels.py refuses the tree that does it.
*/
void		*R_ImageAllocPixels( size_t bytes );
void		R_ImageFreePixels( void *p );
long long	R_ImagePixelBytes( void );
int			R_ImagePixelBlocks( void );

/*
And what a decoder may say, from a thread that must not print. With no sink
installed this is CL_RefPrintf. A worker installs one, decodes, ends it, and the
main thread replays it when it collects the picture - so the messages arrive in
one piece, in the order that thread produced them, next to the name of the file
that caused them.
*/
void		R_ImageDecodeSinkBegin( char *buf, int size );
void		R_ImageDecodeSinkEnd( void );
void		R_ImageDecodeSinkReplay( const char *buf );
void QDECL	R_ImageDecodePrintf( int level, const char *fmt, ... );

/*
================================================================================
 Image saving
================================================================================
*/
// Convert raw image data to JPEG format and store in buffer.
size_t RE_SaveJPGToBuffer( byte *buffer, size_t bufSize, int quality, int image_width, int image_height, byte *image_buffer, int padding, bool flip_vertical );

// Save raw image data as JPEG image file.
void RE_SaveJPG( const char * filename, int quality, int image_width, int image_height, byte *image_buffer, int padding );

// Save raw image data as PNG image file.
int RE_SavePNG( const char *filename, byte *buf, size_t width, size_t height, int byteDepth );

void *R_Malloc( int iSize, memtag_t eTag, qboolean bZeroit=qfalse );
void R_Free( void *ptr );
int R_MemSize( memtag_t eTag );
void R_MorphMallocTag( void *pvBuffer, memtag_t eDesiredTag );
void *R_Hunk_Alloc( int iSize, qboolean bZeroit=qtrue );
