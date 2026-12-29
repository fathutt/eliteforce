/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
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

#include "../../server/exe_headers.h"

#include <atomic>
#include <limits>
#include <string>

#include "tr_common.h"
#include "../common/image_header.h"
#include "asset/dfm.h"
#include "asset/ktx2.h"
#include "bc7enc_rdo/bc7decomp.h"

const int MAX_IMAGE_LOADERS = 10;
struct ImageLoaderMap
{
	const char *extension;
	ImageLoaderFn loader;
	// The same decode with the file already read. Both are kept rather than
	// the first being written in terms of the second, because a loader that
	// reads its own file also owns the free, and one of the three frees a
	// buffer libjpeg is still pointing at until it does not - LOAD-01.
	ImageBufferLoaderFn bufferLoader;
} imageLoaders[MAX_IMAGE_LOADERS];
int numImageLoaders;

/*
=================
Finds the image loader associated with the given extension.
=================
*/
const ImageLoaderMap *FindImageLoader ( const char *extension )
{
	for ( int i = 0; i < numImageLoaders; i++ )
	{
		if ( Q_stricmp (extension, imageLoaders[i].extension) == 0 )
		{
			return &imageLoaders[i];
		}
	}

	return nullptr;
}

/*
=================
Adds a new image loader to load the specified image file extension.
The 'extension' string should not begin with a period (full stop).
=================
*/
qboolean R_ImageLoader_Add ( const char *extension, ImageLoaderFn imageLoader, ImageBufferLoaderFn bufferLoader )
{
	if ( numImageLoaders >= MAX_IMAGE_LOADERS )
	{
		CL_RefPrintf (PRINT_DEVELOPER, "R_AddImageLoader: Cannot add any more image loaders (maximum %d).\n", MAX_IMAGE_LOADERS);
		return qfalse;
	}

	if ( FindImageLoader (extension) != nullptr )
	{
		CL_RefPrintf (PRINT_DEVELOPER, "R_AddImageLoader: Image loader already exists for extension \"%s\".\n", extension);
		return qfalse;
	}

	ImageLoaderMap *newImageLoader = &imageLoaders[numImageLoaders];
	newImageLoader->extension = extension;
	newImageLoader->loader = imageLoader;
	newImageLoader->bufferLoader = bufferLoader;

	numImageLoaders++;

	return qtrue;
}

/*
=================
Initializes the image loader, and adds the built-in
image loaders
=================
*/
void R_ImageLoader_Init()
{
	Com_Memset (imageLoaders, 0, sizeof (imageLoaders));
	numImageLoaders = 0;

	R_ImageLoader_Add ("jpg", LoadJPG, LoadJPGFromFileBuffer);
	R_ImageLoader_Add ("png", LoadPNG, LoadPNGFromBuffer);
	R_ImageLoader_Add ("tga", LoadTGA, LoadTGAFromBuffer);
}

/*
=================
Loads any of the supported image types into a cannonical
32 bit format.
=================
*/
// WHAT DECODING THE PICTURES COSTS, and it is the third measurement of the same
// nine seconds.
int	tr_imageLoads;
int	tr_imageLoadMs;
int	tr_imageTexels;

// The same total in nanoseconds, so that a CALLER can ask how much of its own
// time went on pictures - LOAD-05. A millisecond clock cannot answer that: one
// picture is 1.25 ms and a caller wants the difference between two readings
// taken a few of them apart. Nothing prints this; it is read as a delta.
int64_t	tr_imageLoadNs;

// AND HOW MUCH OF IT IS NOT DECODING AT ALL.
int64_t	tr_imageReadNs;
int		tr_imageReadFiles;
int		tr_imageReadBytes;

// AND WHAT THE HEADER SAID THE SIZE WAS - LOAD-01.
int	tr_imageHeaderChecked;
int	tr_imageHeaderUnknown;
int	tr_imageHeaderWrong;

static df3ImageHeaderFormat_t	tr_imageHeaderFormat;
static int						tr_imageHeaderWidth;
static int						tr_imageHeaderHeight;

long R_ImageReadFile( const char *name, void **buffer )
{
	const int64_t	started = Sys_Nanoseconds();
	const long		len = FS_ReadFile( (char *)name, buffer );

	tr_imageReadNs += Sys_Nanoseconds() - started;

	if ( *buffer != nullptr && len > 0 ) {
		tr_imageReadFiles++;
		tr_imageReadBytes += (int)len;
	}

	// The last file read is the one a successful decode came out of: a loader
	// that failed is followed by another read, and the answer is compared only
	// after something decoded. See R_LoadImage.
	tr_imageHeaderFormat = DF3_IMGHDR_NONE;
	tr_imageHeaderWidth = 0;
	tr_imageHeaderHeight = 0;

	if ( *buffer != nullptr && len > 0 ) {
		tr_imageHeaderFormat = DF3_ImageHeaderSize( (const unsigned char *)*buffer,
			(size_t)len, &tr_imageHeaderWidth, &tr_imageHeaderHeight );
	}

	return len;
}

// THE READ ITSELF MOVES TO THE WORKER - LOAD-15.
#define DF3_IMAGE_PREFIX	4096

// Set by R_ImagePipeInit from r_imageThreads, rather than reading the cvar
// here: this file is the loader that both the deferred and the blocking path
// share, it includes tr_common.h and not tr_local.h, and reaching for a
// renderer cvar from it is how that boundary stops meaning anything. Zero means
// there are no workers to hand a read to.
int	tr_imageDeferReads;

std::atomic<int64_t>	tr_imageFetchNs{ 0 };	// summed across workers, so larger than wall clock
std::atomic<int>		tr_imageFetchFiles{ 0 };
std::atomic<int>		tr_imageFetchBytes{ 0 };
int		tr_imagePrefixTried;
int		tr_imagePrefixShort;	// the header would not come out of the prefix

// Any thread. Fills in the bytes a located file was standing in for.
qboolean R_ImageFetchDeferred( df3ImageFile_t *f )
{
	const int64_t	started = Sys_Nanoseconds();
	byte			*buf;
	int				got;

	if ( !f->deferredRead ) {
		return qtrue;
	}

	f->deferredRead = qfalse;

	// malloc, not the zone: the zone has no lock and this runs on a worker.
	buf = (byte *)malloc( (size_t)f->len + 1 );
	if ( buf == nullptr ) {
		return qfalse;
	}

	got = FS_FetchLocated( &f->loc, buf, (int)f->len );

	if ( got != (int)f->len ) {
		free( buf );
		return qfalse;
	}

	buf[f->len] = 0;
	f->file = buf;
	f->ownMalloc = qtrue;

	tr_imageFetchNs.fetch_add( Sys_Nanoseconds() - started, std::memory_order_relaxed );
	tr_imageFetchFiles.fetch_add( 1, std::memory_order_relaxed );
	tr_imageFetchBytes.fetch_add( (int)f->len, std::memory_order_relaxed );

	return qtrue;
}

// One free for two kinds of buffer. The filesystem's comes from the zone; one a
// worker fetched came from malloc, and giving either to the other's free is a
// heap corruption that shows up somewhere else entirely.
void R_ImageFreeFileBuffer( df3ImageFile_t *f )
{
	if ( f->file == nullptr ) {
		return;
	}

	if ( f->ownMalloc ) {
		free( f->file );
	} else {
		FS_FreeFile( f->file );
	}

	f->file = nullptr;
	f->ownMalloc = qfalse;
}

// The answers come from the token rather than from a static, because with the
// two halves of a load apart there can be more than one in flight - LOAD-01.
static void R_ImageHeaderAgrees( const char *name, int headerFormat,
	int headerWidth, int headerHeight, int width, int height )
{
	if ( headerFormat == DF3_IMGHDR_NONE ) {
		tr_imageHeaderUnknown++;
		return;
	}

	tr_imageHeaderChecked++;

	if ( headerWidth == width && headerHeight == height ) {
		return;
	}

	tr_imageHeaderWrong++;

	// Loud, and every time. A quiet counter would be a defect that has to be
	// looked for; this one arrives.
	CL_RefPrintf( PRINT_WARNING,
		"image header disagrees with the decoder for \"%s\": header says %ix%i, "
		"decoder says %ix%i. LOAD-01 rests on these being the same - see "
		"src/render/common/image_header.h\n",
		name, headerWidth, headerHeight, width, height );
}

/*
AND WHICH FORMAT, because "parallelise the decoding" is a different piece of work
from "one decoder is slow".

708 files in 3658 ms is 5.2 ms each: slow for a Targa, ordinary for a PNG. Which
of the two the time belongs to decides whether the answer is a thread pool or one
decoder, and it is an array and a switch away.

Keyed on the name the caller asked for rather than on which loader answered.
R_ImageFindAndRead falls back through all of them when the extension is missing or
wrong, so the loader that succeeds is not always the one the name names - and
what a person can act on is "the PNGs cost this much", said by name.
*/
static int	tr_imageFormatMs[DF3_IMG_FORMATS];
static int	tr_imageFormatCount[DF3_IMG_FORMATS];

static const char *tr_imageFormatName[DF3_IMG_FORMATS] = {
	"tga", "jpg", "png", "ktx2", "other"
};

// AND WHAT A DECODER THREAD WOULD HAVE TO HIDE BEHIND - LOAD-01.
int64_t	tr_imageGapNs;
int		tr_imageGapCount;
int		tr_imageGapBuckets[7];		// <0.1ms, <0.5, <1, <2, <5, <20, the rest
static int64_t	tr_imageLastDecodeEndNs;

static const char *tr_imageGapBucketName[7] = {
	"<0.1ms", "<0.5ms", "<1ms", "<2ms", "<5ms", "<20ms", ">=20ms"
};

/*
THE WINDOW HAS TO BE THE LOAD, and the first version of this got it wrong.

The counter reset itself where the report is printed, which is the END of a
load - so a map's window ran from the previous map's report to this one, and on
the second map of a session that window contained thirteen seconds of GAMEPLAY.
It printed 8370 ms of gaps inside a 2648 ms load, which is not a subtle error:
it is a number larger than the thing it is a part of. Worth writing down because
it was mine and it took a second look to see it.

Reset where the negative cache is reset - R_InitImages, which is a map change, a
vid_restart and an fs_restart.
*/
void R_ImageDecodeGapReset( void )
{
	tr_imageGapNs = 0;
	tr_imageGapCount = 0;
	tr_imageLastDecodeEndNs = 0;
	Com_Memset( tr_imageGapBuckets, 0, sizeof( tr_imageGapBuckets ) );
}

static void R_ImageNoteGap( int64_t startedNs )
{
	int64_t	gap;
	int		b;

	if ( tr_imageLastDecodeEndNs == 0 ) {
		return;					// the first one has nothing before it
	}

	gap = startedNs - tr_imageLastDecodeEndNs;
	if ( gap < 0 ) {
		return;
	}

	tr_imageGapNs += gap;
	tr_imageGapCount++;

	if ( gap < 100000 )				b = 0;
	else if ( gap < 500000 )		b = 1;
	else if ( gap < 1000000 )		b = 2;
	else if ( gap < 2000000 )		b = 3;
	else if ( gap < 5000000 )		b = 4;
	else if ( gap < 20000000 )		b = 5;
	else							b = 6;

	tr_imageGapBuckets[b]++;
}

// WHICH LOADER ACTUALLY ANSWERED is carried on the token, df3ImageFile_t::slot,
// and not in a static here.

static int R_ImageFormatSlot( const char *name )
{
	const char *ext = COM_GetExtension( name );

	if ( !Q_stricmp( ext, "tga" ) ) {
		return DF3_IMG_TGA;
	}
	if ( !Q_stricmp( ext, "jpg" ) || !Q_stricmp( ext, "jpeg" ) ) {
		return DF3_IMG_JPG;
	}
	if ( !Q_stricmp( ext, "png" ) ) {
		return DF3_IMG_PNG;
	}
	if ( !Q_stricmp( ext, "ktx2" ) ) {
		return DF3_IMG_KTX2;
	}
	return DF3_IMG_OTHER;
}

// A NAME THAT WAS NOT THERE LAST TIME IS NOT THERE NOW - LOAD-06.
#define	DF3_MISSING_HASH	1024
#define	DF3_MISSING_MAX		4096

typedef struct df3MissingName_s {
	struct df3MissingName_s	*next;
	char					name[MAX_QPATH];
} df3MissingName_t;

static df3MissingName_t		*tr_missing[DF3_MISSING_HASH];
static df3MissingName_t		tr_missingPool[DF3_MISSING_MAX];
static int					tr_missingCount;
static int					tr_missingHits;
static int					tr_missingFull;

static int R_MissingHash( const char *name )
{
	unsigned	h = 0;

	while ( *name ) {
		h = h * 31u + (unsigned char)tolower( (unsigned char)*name );
		name++;
	}

	return (int)( h & ( DF3_MISSING_HASH - 1 ) );
}

static qboolean R_NameIsKnownMissing( const char *name )
{
	const df3MissingName_t	*e;

	for ( e = tr_missing[R_MissingHash( name )]; e != nullptr; e = e->next ) {
		if ( !Q_stricmp( e->name, name ) ) {
			return qtrue;
		}
	}

	return qfalse;
}

static void R_RememberMissing( const char *name )
{
	const int	hash = R_MissingHash( name );
	df3MissingName_t	*e;

	// A limit that is handled and counted, not silent: past it the engine goes
	// back to asking the filesystem, which is slow and correct.
	if ( tr_missingCount >= DF3_MISSING_MAX ) {
		tr_missingFull++;
		return;
	}

	e = &tr_missingPool[tr_missingCount++];
	Q_strncpyz( e->name, name, sizeof( e->name ) );
	e->next = tr_missing[hash];
	tr_missing[hash] = e;
}

void R_ForgetMissingImages( void )
{
	Com_Memset( tr_missing, 0, sizeof( tr_missing ) );
	tr_missingCount = 0;
	tr_missingHits = 0;
	tr_missingFull = 0;
}

void R_ImageLoadReport( void )
{
	int	i;

	if ( tr_imageLoads <= 0 ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL, "image decode: %i file(s), %i ms, %i.%01i Mtexel(s)\n",
		tr_imageLoads, tr_imageLoadMs,
		tr_imageTexels / 1048576, ( ( tr_imageTexels % 1048576 ) * 10 ) / 1048576 );

	// Reading is not decoding, and a texture in a pk3 is a deflated zip entry -
	// so this line is how much of the number above is inflating rather than
	// decoding. The attempts that failed to find a file are in here too, which
	// is the honest place for them: a miss is a directory walk and a hash, and
	// 667 of 708 names arrive without an extension and are tried three ways.
	CL_RefPrintf( PRINT_ALL, "  %-5s %5i ms over %i file(s), %i.%01i MB\n",
		"read", (int)( tr_imageReadNs / 1000000 ), tr_imageReadFiles,
		tr_imageReadBytes / 1048576, ( ( tr_imageReadBytes % 1048576 ) * 10 ) / 1048576 );

	// LOAD-15: how much of the reading left this thread.
	{
		const int64_t fetchNs = tr_imageFetchNs.load( std::memory_order_relaxed );
		const int fetchFiles = tr_imageFetchFiles.load( std::memory_order_relaxed );
		const int fetchBytes = tr_imageFetchBytes.load( std::memory_order_relaxed );
		CL_RefPrintf( PRINT_ALL, "  %-5s %5i ms over %i file(s), %i.%01i MB on the workers; "
			"%i located, %i prefix too short\n",
			"fetch", (int)( fetchNs / 1000000 ), fetchFiles,
			fetchBytes / 1048576, ( ( fetchBytes % 1048576 ) * 10 ) / 1048576,
			tr_imagePrefixTried, tr_imagePrefixShort );
	}

	// And how many searches never happened because the answer was already
	// known - LOAD-06. A small number here means the missing names are all
	// distinct and the cost is somewhere else.
	CL_RefPrintf( PRINT_ALL, "  %-5s %5i name(s) known missing, %i lookup(s) answered%s\n",
		"gone", tr_missingCount, tr_missingHits,
		tr_missingFull > 0 ? " (the table filled up)" : "" );

	for ( i = 0; i < DF3_IMG_FORMATS; i++ ) {
		if ( tr_imageFormatCount[i] > 0 || tr_imageFormatMs[i] > 0 ) {
			CL_RefPrintf( PRINT_ALL, "  %-5s %5i ms over %i file(s)\n",
				tr_imageFormatName[i], tr_imageFormatMs[i], tr_imageFormatCount[i] );
		}
	}

	tr_imageLoads = 0;
	tr_imageLoadMs = 0;
	tr_imageTexels = 0;
	Com_Memset( tr_imageFormatMs, 0, sizeof( tr_imageFormatMs ) );
	Com_Memset( tr_imageFormatCount, 0, sizeof( tr_imageFormatCount ) );
	tr_imageReadNs = 0;
	tr_imageReadFiles = 0;
	tr_imageFetchNs.store( 0, std::memory_order_relaxed );
	tr_imageFetchFiles.store( 0, std::memory_order_relaxed );
	tr_imageFetchBytes.store( 0, std::memory_order_relaxed );
	tr_imagePrefixTried = 0;
	tr_imagePrefixShort = 0;
	tr_imageReadBytes = 0;

	// AND WHAT A DECODER THREAD WOULD HIDE BEHIND - LOAD-01. See the note above
	// tr_imageGapNs. The total is what a worker running one picture behind
	// could cover; the histogram is what says whether the total means anything.
	if ( tr_imageGapCount > 0 ) {
		int	b;

		CL_RefPrintf( PRINT_ALL, "  %-5s %5i ms between %i decode(s)\n",
			"gaps", (int)( tr_imageGapNs / 1000000 ), tr_imageGapCount );

		for ( b = 0; b < 7; b++ ) {
			if ( tr_imageGapBuckets[b] > 0 ) {
				CL_RefPrintf( PRINT_ALL, "    %-8s %i\n",
					tr_imageGapBucketName[b], tr_imageGapBuckets[b] );
			}
		}
	}

	// AND WHETHER THE HEADER READER AGREES WITH THE DECODER - LOAD-01. The
	// "unknown" row is files it declined to recognise, which is an answer and
	// not a failure: those would go to the decoder as they do now. The "wrong"
	// row has to be zero, and it is what the pipeline is not allowed to start
	// without.
	if ( tr_imageHeaderChecked > 0 || tr_imageHeaderUnknown > 0 ) {
		CL_RefPrintf( PRINT_ALL,
			"  %-5s %i header(s) agreed, %i not recognised, %i DISAGREED\n",
			"sizes", tr_imageHeaderChecked, tr_imageHeaderUnknown,
			tr_imageHeaderWrong );
	}

	tr_imageHeaderChecked = 0;
	tr_imageHeaderUnknown = 0;
	tr_imageHeaderWrong = 0;

	// NOT reset here. The window is the load, and this runs at the end of one -
	// see the note above R_ImageDecodeGapReset.
}

// HOW MANY PICTURES ONE REGISTRATION CALL DECODES, and it is the question that
// decides the shape of the threading rather than a number for a report.
static const char *tr_regKindName[DF3_REG_KINDS] = {
	"register model", "register shader", "register shader nomip", "register skin"
};

// 0, 1, 2, 3, 4, 5-8, 9-16, 17 and over.
#define	DF3_REG_BUCKETS	8

static int	tr_regHist[DF3_REG_KINDS][DF3_REG_BUCKETS];
static int	tr_regCalls[DF3_REG_KINDS];
static int	tr_regImages[DF3_REG_KINDS];

// Only the OUTERMOST call is measured. A model registers the shaders of its
// surfaces and a shader loads the pictures of its stages, so the calls nest;
// counting each level separately would charge the same picture to two of them
// and make the totals larger than the seven hundred that exist.
static int	tr_regDepth;
static int	tr_regKind;
static int	tr_regStart;

static int R_RegBucket( int n )
{
	if ( n < 5 ) {
		return n;
	}
	if ( n < 9 ) {
		return 5;
	}
	if ( n < 17 ) {
		return 6;
	}
	return 7;
}

void R_RegisterBatchEnter( int kind )
{
	if ( tr_regDepth == 0 ) {
		tr_regKind = kind;
		tr_regStart = tr_imageLoads;
	}
	tr_regDepth++;
}

void R_RegisterBatchLeave( void )
{
	if ( tr_regDepth <= 0 ) {
		return;
	}

	tr_regDepth--;

	if ( tr_regDepth == 0 ) {
		const int	n = tr_imageLoads - tr_regStart;

		tr_regCalls[tr_regKind]++;
		tr_regImages[tr_regKind] += n;
		tr_regHist[tr_regKind][R_RegBucket( n )]++;
	}
}

static const char *tr_regBucketName[DF3_REG_BUCKETS] = {
	"0", "1", "2", "3", "4", "5-8", "9-16", "17+"
};

void R_RegisterBatchReport( void )
{
	int	kind, b;

	for ( kind = 0; kind < DF3_REG_KINDS; kind++ ) {
		if ( tr_regCalls[kind] == 0 ) {
			continue;
		}

		CL_RefPrintf( PRINT_ALL, "%s: %i call(s), %i picture(s) decoded\n",
			tr_regKindName[kind], tr_regCalls[kind], tr_regImages[kind] );

		for ( b = 0; b < DF3_REG_BUCKETS; b++ ) {
			if ( tr_regHist[kind][b] > 0 ) {
				CL_RefPrintf( PRINT_ALL, "    %-5s picture(s): %i call(s)\n",
					tr_regBucketName[b], tr_regHist[kind][b] );
			}
		}
	}

	Com_Memset( tr_regHist, 0, sizeof( tr_regHist ) );
	Com_Memset( tr_regCalls, 0, sizeof( tr_regCalls ) );
	Com_Memset( tr_regImages, 0, sizeof( tr_regImages ) );
}

// FINDING THE FILE AND DECODING IT ARE TWO THINGS - LOAD-01.
// Where a search starts:
//   -4 (DF3_IMGPROBE_KTX2_DATA): canonical singular data/ KTX2 path (AST-35),
//      e.g. "textures/yavin/wall" -> "texture/yavin/wall.ktx2", winning ahead of .png.
//   -3 (DF3_IMGPROBE_KTX2_LOCAL): original stem with .ktx2 when different from singular.
//   -2 (DF3_IMGPROBE_FIRST): canonical singular data/ PNG path (AMG-03), e.g.
//      "textures/yavin/wall" -> "texture/yavin/wall.png", winning ahead of
//      legacy plural paths.
//   -1 (DF3_IMGPROBE_VERBATIM): the caller's exact name when it already carries
//      an extension we have a loader for (or .ktx2).
//   0..numImageLoaders-1: legacy plural/original stem with each loader extension
#define DF3_IMGPROBE_KTX2_DATA	(-4)
#define DF3_IMGPROBE_KTX2_LOCAL	(-3)
#define DF3_IMGPROBE_FIRST		(-2)
#define DF3_IMGPROBE_VERBATIM	(-1)

static std::atomic<int> tr_imageFromData{ 0 };

// Software KTX2 -> RGBA8 decoder for callers of R_LoadImage (sky cubemap faces,
// CPU image queries). Allocates strictly via R_ImageAllocPixels (LOAD-01).
static void LoadKTX2FromBuffer( const char *name, byte *buffer, long len, byte **pic, int *width, int *height )
{
	*pic = nullptr;
	*width = 0;
	*height = 0;

	if ( buffer == nullptr || len <= 0 )
	{
		return;
	}

	df3::ktx2::Image img{};
	std::string err;
	if ( !df3::ktx2::Parse( buffer, static_cast<size_t>( len ), img, err ) )
	{
		R_ImageDecodePrintf( PRINT_WARNING, "KTX2: failed to parse '%s': %s\n",
			name ? name : "", err.c_str() );
		return;
	}
	if ( img.IsCubemap() || img.depth != 0 || img.levels.empty() )
	{
		R_ImageDecodePrintf( PRINT_WARNING, "KTX2: '%s' is not a 2D image (faces=%u depth=%u levels=%zu)\n",
			name ? name : "", img.faceCount, img.depth, img.levels.size() );
		return;
	}

	const df3::ktx2::MipLevel &mip0 = img.levels[0];
	if ( mip0.width == 0 || mip0.height == 0 ||
		mip0.width > df3::ktx2::kMaxDimension || mip0.height > df3::ktx2::kMaxDimension )
	{
		return;
	}
	const uint8_t *src = mip0.FaceData( 0, 0, img.faceCount );
	if ( src == nullptr )
	{
		return;
	}
	const size_t totalPx = static_cast<size_t>( mip0.width ) * static_cast<size_t>( mip0.height );
	if ( totalPx > ( std::numeric_limits<size_t>::max() / 4u ) )
	{
		return;
	}
	const size_t outBytes = totalPx * 4u;

	if ( img.vkFormat == df3::ktx2::kVkFormatR8G8B8A8Unorm || img.vkFormat == df3::ktx2::kVkFormatR8G8B8A8Srgb )
	{
		if ( mip0.faceBytes < outBytes )
		{
			return;
		}
		byte *dst = static_cast<byte *>( R_ImageAllocPixels( outBytes ) );
		if ( dst == nullptr )
		{
			return;
		}
		Com_Memcpy( dst, src, outBytes );
		*pic = dst;
		*width = static_cast<int>( mip0.width );
		*height = static_cast<int>( mip0.height );
		return;
	}

	if ( img.vkFormat == df3::ktx2::kVkFormatBc7UnormBlock || img.vkFormat == df3::ktx2::kVkFormatBc7SrgbBlock )
	{
		const uint32_t bxCount = ( mip0.width + 3u ) / 4u;
		const uint32_t byCount = ( mip0.height + 3u ) / 4u;
		const size_t needed = static_cast<size_t>( bxCount ) * static_cast<size_t>( byCount ) * 16u;
		if ( mip0.faceBytes < needed )
		{
			return;
		}
		byte *dst = static_cast<byte *>( R_ImageAllocPixels( outBytes ) );
		if ( dst == nullptr )
		{
			return;
		}
		bc7decomp::color_rgba blk[16];
		for ( uint32_t by = 0; by < byCount; ++by )
		{
			for ( uint32_t bx = 0; bx < bxCount; ++bx )
			{
				const uint8_t *bPtr = src + ( static_cast<size_t>( by ) * bxCount + bx ) * 16u;
				if ( !bc7decomp::unpack_bc7( bPtr, blk ) )
				{
					R_ImageFreePixels( dst );
					R_ImageDecodePrintf( PRINT_WARNING, "KTX2: invalid BC7 block in '%s'\n", name ? name : "" );
					return;
				}
				for ( uint32_t py = 0; py < 4u; ++py )
				{
					const uint32_t y = by * 4u + py;
					if ( y >= mip0.height )
					{
						break;
					}
					for ( uint32_t px = 0; px < 4u; ++px )
					{
						const uint32_t x = bx * 4u + px;
						if ( x >= mip0.width )
						{
							break;
						}
						const size_t di = ( static_cast<size_t>( y ) * mip0.width + x ) * 4u;
						const bc7decomp::color_rgba &c = blk[py * 4u + px];
						dst[di + 0u] = c.r;
						dst[di + 1u] = c.g;
						dst[di + 2u] = c.b;
						dst[di + 3u] = c.a;
					}
				}
			}
		}
		*pic = dst;
		*width = static_cast<int>( mip0.width );
		*height = static_cast<int>( mip0.height );
		return;
	}

	R_ImageDecodePrintf( PRINT_WARNING, "KTX2: unsupported software-decode VkFormat %u for '%s'\n",
		img.vkFormat, name ? name : "" );
}

int R_ImageDataLoadCount( void )
{
	return tr_imageFromData.load( std::memory_order_relaxed );
}

static qboolean R_ImageFindAndRead( const char *shortname, int *probe, df3ImageFile_t *f )
{
	const char				*extension = COM_GetExtension( shortname );
	const qboolean			verbatimIsKtx2 = ( Q_stricmp( extension, "ktx2" ) == 0 ) ? qtrue : qfalse;
	const ImageLoaderMap	*imageLoader = FindImageLoader( extension );
	const ImageLoaderMap	*pngLoader = FindImageLoader( "png" );
	char					extensionlessName[MAX_QPATH];
	char					singularKtx2Path[MAX_QPATH];
	char					localKtx2Path[MAX_QPATH];
	char					singularPngPath[MAX_QPATH];
	const std::string		singularStem = df3::dfm::SingularDataPath(
		df3::dfm::NormalizeStem( shortname ) );
	const qboolean			haveSingularKtx2 = ( !singularStem.empty() &&
		singularStem.size() + 5 < sizeof( singularKtx2Path ) ) ? qtrue : qfalse;
	const qboolean			haveSingularPng = ( pngLoader != nullptr && !singularStem.empty() &&
		singularStem.size() + 4 < sizeof( singularPngPath ) ) ? qtrue : qfalse;

	COM_StripExtension( shortname, extensionlessName, sizeof( extensionlessName ) );
	if ( haveSingularKtx2 )
	{
		Com_sprintf( singularKtx2Path, sizeof( singularKtx2Path ), "%s.ktx2", singularStem.c_str() );
	}
	else
	{
		singularKtx2Path[0] = '\0';
	}
	if ( extensionlessName[0] && strlen( extensionlessName ) + 5 < sizeof( localKtx2Path ) )
	{
		Com_sprintf( localKtx2Path, sizeof( localKtx2Path ), "%s.ktx2", extensionlessName );
	}
	else
	{
		localKtx2Path[0] = '\0';
	}
	if ( haveSingularPng )
	{
		Com_sprintf( singularPngPath, sizeof( singularPngPath ), "%s.png", singularStem.c_str() );
	}
	else
	{
		singularPngPath[0] = '\0';
	}

	for ( ; *probe < numImageLoaders; (*probe)++ )
	{
		const ImageLoaderMap	*tryLoader = nullptr;
		const char				*name = nullptr;
		const qboolean			isDataProbe = ( *probe == DF3_IMGPROBE_FIRST || *probe == DF3_IMGPROBE_KTX2_DATA ) ? qtrue : qfalse;

		if ( *probe == DF3_IMGPROBE_KTX2_DATA )
		{
			if ( !haveSingularKtx2 )
			{
				continue;
			}
			tryLoader = nullptr;
			name = singularKtx2Path;
		}
		else if ( *probe == DF3_IMGPROBE_KTX2_LOCAL )
		{
			if ( !localKtx2Path[0] )
			{
				continue;
			}
			if ( haveSingularKtx2 && Q_stricmp( localKtx2Path, singularKtx2Path ) == 0 )
			{
				continue;
			}
			tryLoader = nullptr;
			name = localKtx2Path;
		}
		else if ( *probe == DF3_IMGPROBE_FIRST )
		{
			if ( !haveSingularPng )
			{
				continue;
			}
			tryLoader = pngLoader;
			name = singularPngPath;
		}
		else if ( *probe == DF3_IMGPROBE_VERBATIM )
		{
			if ( imageLoader == nullptr && !verbatimIsKtx2 )
			{
				continue;
			}
			if ( verbatimIsKtx2 )
			{
				if ( ( haveSingularKtx2 && Q_stricmp( shortname, singularKtx2Path ) == 0 ) ||
				     ( localKtx2Path[0] && Q_stricmp( shortname, localKtx2Path ) == 0 ) )
				{
					continue;
				}
			}
			else if ( haveSingularPng && Q_stricmp( shortname, singularPngPath ) == 0 )
			{
				// Already tried as the canonical singular PNG path.
				continue;
			}

			tryLoader = imageLoader;
			name = shortname;
		}
		else
		{
			tryLoader = &imageLoaders[*probe];

			if ( tryLoader == imageLoader )
			{
				// Already tried this one.
				continue;
			}

			name = va( "%s.%s", extensionlessName, tryLoader->extension );
			if ( haveSingularPng && Q_stricmp( name, singularPngPath ) == 0 )
			{
				// Already tried as the canonical singular PNG path.
				continue;
			}
		}

		// PER-CANDIDATE FIELDS ONLY, and this is not a tidiness point.
		f->name[0] = '\0';
		f->file = nullptr;
		f->len = 0;
		f->headerWidth = 0;
		f->headerHeight = 0;
		f->headerFormat = DF3_IMGHDR_NONE;
		f->decode = nullptr;
		f->deferredRead = qfalse;
		f->ownMalloc = qfalse;

		// LOAD-15: locate, read a prefix, and leave the rest to the worker.
		// Only worth it when there are workers to leave it to.
		const qboolean	canLocate = ( tr_imageDeferReads != 0 && FS_LocateSupported() ) ? qtrue : qfalse;

		if ( canLocate )
		{
			if ( !FS_LocateFile( name, &f->loc ) || f->loc.len <= 0 )
			{
				continue;
			}
		}

		if ( canLocate )
		{
			byte	prefix[DF3_IMAGE_PREFIX];
			int		want = ( f->loc.len < DF3_IMAGE_PREFIX ) ? f->loc.len : DF3_IMAGE_PREFIX;

			tr_imagePrefixTried++;

			if ( FS_FetchLocated( &f->loc, prefix, want ) == want )
			{
				int	w = 0, h = 0;
				const df3ImageHeaderFormat_t hdr =
					DF3_ImageHeaderSize( prefix, (size_t)want, &w, &h );

				if ( hdr != DF3_IMGHDR_NONE )
				{
					Q_strncpyz( f->name, name, sizeof( f->name ) );
					f->decode = tryLoader ? (void *)tryLoader->bufferLoader
						: ( ( hdr == DF3_IMGHDR_KTX2 ) ? (void *)LoadKTX2FromBuffer : nullptr );
					f->slot = R_ImageFormatSlot( name );
					f->len = f->loc.len;
					f->headerFormat = hdr;
					f->headerWidth = w;
					if ( isDataProbe ) {
						tr_imageFromData.fetch_add( 1, std::memory_order_relaxed );
					}
					f->headerHeight = h;
					f->deferredRead = qtrue;

					(*probe)++;
					return qtrue;
				}

				tr_imagePrefixShort++;
			}
		}

		f->len = R_ImageReadFile( name, (void **)&f->file );

		if ( f->file == nullptr || f->len <= 0 )
		{
			R_ImageFreeFileBuffer( f );

			continue;
		}

		Q_strncpyz( f->name, name, sizeof( f->name ) );
		f->decode = tryLoader ? (void *)tryLoader->bufferLoader
			: ( ( tr_imageHeaderFormat == DF3_IMGHDR_KTX2 ) ? (void *)LoadKTX2FromBuffer : nullptr );
		f->slot = R_ImageFormatSlot( name );

		// Recorded by R_ImageReadFile, which has just run on this file. Read
		// here rather than parsed again: one parse, one answer, and the cross
		// check in R_ImageFinishLoad compares that same answer with the decoder's.
		f->headerFormat = tr_imageHeaderFormat;
		f->headerWidth = tr_imageHeaderWidth;
		f->headerHeight = tr_imageHeaderHeight;
		if ( isDataProbe ) {
			tr_imageFromData.fetch_add( 1, std::memory_order_relaxed );
		}

		(*probe)++;
		return qtrue;
	}

	return qfalse;
}


// THE TWO HALVES, AND WHAT EACH OF THEM IS ALLOWED TO TOUCH - LOAD-01.
qboolean R_ImageBeginLoad( const char *shortname, df3ImageFile_t *f )
{
	Com_Memset( f, 0, sizeof( *f ) );

	f->probe = DF3_IMGPROBE_KTX2_DATA;
	f->slot = DF3_IMG_OTHER;
	f->startedMs = Sys_Milliseconds();
	f->startedNs = Sys_Nanoseconds();
	Q_strncpyz( f->wanted, shortname, sizeof( f->wanted ) );

	if ( R_NameIsKnownMissing( shortname ) ) {
		tr_missingHits++;
		return qfalse;
	}

	// Only a call that will actually decode something counts towards the gap -
	// a name the negative cache answered did no work and left the load thread
	// where it was. The gap is noted in the second half and only when something
	// was decoded: the first version noted it on every call, which counted the
	// three thousand nine hundred names that were looked for and not found as
	// though each were a decode. 3783 of 4617 "gaps" were under a tenth of a
	// millisecond because they were misses in a row.
	if ( !R_ImageFindAndRead( shortname, &f->probe, f ) ) {
		R_RememberMissing( shortname );
		return qfalse;
	}

	return qtrue;
}

void R_ImageDecodeOnly( df3ImageFile_t *f, byte **pic, int *width, int *height )
{
	const int64_t	began = Sys_Nanoseconds();

	*pic = nullptr;
	*width = 0;
	*height = 0;

	if ( f->decode == nullptr ) {
		return;
	}

	// LOAD-15: the bytes may not have been moved yet, and this is the thread
	// that is going to use them.
	if ( !R_ImageFetchDeferred( f ) ) {
		return;
	}

	if ( f->file == nullptr ) {
		return;
	}

	( (ImageBufferLoaderFn)f->decode )( f->name, f->file, f->len, pic, width, height );

	f->decodeNs += Sys_Nanoseconds() - began;
}

void R_ImageCollectLoad( df3ImageFile_t *f, byte *pic, int width, int height )
{
	int	took;

	R_ImageFreeFileBuffer( f );

	if ( pic == nullptr ) {
		R_RememberMissing( f->wanted );

		// The loader that ANSWERED, not the extension that was asked for. A
		// miss keeps the requested name's slot, which is what makes a file
		// nobody could load land in "other" rather than being charged to a
		// format at random.
		f->slot = R_ImageFormatSlot( f->wanted );
	}

	// THE DECODE, NOT THE WAIT. f->decodeNs is measured around the decoder
	// wherever it ran; the wall clock from the read to here is the queue.
	took = (int)( f->decodeNs / 1000000 );
	tr_imageLoadMs += took;
	tr_imageLoadNs += f->decodeNs;
	tr_imageFormatMs[f->slot] += took;

	if ( pic ) {
		tr_imageLoads++;
		tr_imageTexels += width * height;
		tr_imageFormatCount[f->slot]++;

		R_ImageHeaderAgrees( f->name, f->headerFormat, f->headerWidth,
			f->headerHeight, width, height );

		// Between one DECODE and the next, which is the only pair a worker
		// could ever sit between.
		R_ImageNoteGap( f->startedNs );
		tr_imageLastDecodeEndNs = Sys_Nanoseconds();
	}
}

void R_ImageFinishLoad( df3ImageFile_t *f, byte **pic, int *width, int *height,
	qboolean fallthrough )
{
	for ( ;; ) {
		R_ImageDecodeOnly( f, pic, width, height );

		if ( *pic != nullptr || !fallthrough ) {
			break;
		}

		R_ImageFreeFileBuffer( f );

		if ( !R_ImageFindAndRead( f->wanted, &f->probe, f ) ) {
			break;
		}
	}

	R_ImageCollectLoad( f, *pic, *width, *height );
}

void R_ImageAbandonLoad( df3ImageFile_t *f )
{
	// A load abandoned before the bytes were fetched has nothing to free, and
	// clearing the flag is what stops a later free from following a location
	// into a pack that may be gone.
	f->deferredRead = qfalse;
	R_ImageFreeFileBuffer( f );
}

qboolean R_ImageFinishKtx2( df3ImageFile_t *f, df3::ktx2::Image &out )
{
	const int64_t began = Sys_Nanoseconds();
	std::string err;

	if ( !R_ImageFetchDeferred( f ) || f->file == nullptr || f->len <= 0 ) {
		R_ImageFreeFileBuffer( f );
		return qfalse;
	}

	const bool ok = df3::ktx2::Parse( f->file, (size_t)f->len, out, err );
	R_ImageFreeFileBuffer( f );

	if ( !ok ) {
		CL_RefPrintf( PRINT_WARNING, "KTX2: failed to parse '%s': %s\n", f->name, err.c_str() );
		return qfalse;
	}
	if ( out.IsCubemap() || out.depth != 0 || out.levels.empty() ) {
		CL_RefPrintf( PRINT_WARNING, "KTX2: '%s' is not a 2D texture (faces=%u depth=%u levels=%zu)\n",
			f->name, out.faceCount, out.depth, out.levels.size() );
		return qfalse;
	}

	f->decodeNs += Sys_Nanoseconds() - began;
	const int took = (int)( f->decodeNs / 1000000 );
	tr_imageLoadMs += took;
	tr_imageLoadNs += f->decodeNs;
	tr_imageFormatMs[DF3_IMG_KTX2] += took;
	tr_imageLoads++;
	tr_imageTexels += (int)( out.width * out.height );
	tr_imageFormatCount[DF3_IMG_KTX2]++;
	R_ImageHeaderAgrees( f->name, f->headerFormat, f->headerWidth, f->headerHeight,
		(int)out.width, (int)out.height );
	R_ImageNoteGap( f->startedNs );
	tr_imageLastDecodeEndNs = Sys_Nanoseconds();
	return qtrue;
}

qboolean R_LoadKtx2ByName( const char *shortname, df3::ktx2::Image &out )
{
	df3ImageFile_t f;
	if ( !R_ImageBeginLoad( shortname, &f ) ) {
		return qfalse;
	}
	if ( f.headerFormat != DF3_IMGHDR_KTX2 ) {
		R_ImageAbandonLoad( &f );
		return qfalse;
	}
	return R_ImageFinishKtx2( &f, out );
}

void R_LoadImage( const char *shortname, byte **pic, int *width, int *height )
{
	df3ImageFile_t	f;

	if ( !R_ImageBeginLoad( shortname, &f ) ) {
		*pic = nullptr;
		*width = 0;
		*height = 0;
		return;
	}

	R_ImageFinishLoad( &f, pic, width, height, qtrue );
}
