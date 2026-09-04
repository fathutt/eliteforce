// tr_cache.cpp - Cache models, images, and more..

#include "tr_local.h"
#include "../rd-common/mdx_check.h"
#include "tr_cache.h"
#include <algorithm>

namespace
{

void NormalizePath( char *out, const char *path, size_t outSize )
{
	assert(outSize == MAX_QPATH);
	Q_strncpyz(out, path, outSize);
	Q_strlwr(out);
}

}

// This differs significantly from Raven's own caching code.
// For starters, we are allowed to use ri-> whatever because we don't care about running on dedicated (use rd-vanilla!)

CModelCacheManager *CModelCache = new CModelCacheManager();

CachedFile::CachedFile()
	: pDiskImage(nullptr)
	, iLevelLastUsedOn(0)
	, iPAKChecksum(-1)
	, iAllocSize(0)
{
}

/*
WHAT REGISTERING A MODEL COSTS, BEFORE ANY OF IT IS DESIGNED AGAINST.

899 ms over 755 calls on a 3070, a retail map, with DEP-13 and LOAD-06 already
in - the largest single line left in the load and the one nobody has split.

There are four candidates and no reason to believe any particular one:

  the two caches   FindAsset and FindFile are std::find_if over a VECTOR with
                   a strcmp per entry. A map loads several hundred models and
                   asks for each of them more than once, so this is quadratic
                   in a way that would not show up on a small map.
  the file         CModelCache::LoadFile, which is FS_ReadFile - and LOAD-06
                   has just taken most of the searching out of that.
  the loaders      R_LoadMD3, R_LoadMDXM, R_LoadMDXA: parsing, welding normals,
                   building surfaces.
  the shaders      a model names a shader per surface, and R_FindShader is
                   1845 ms of the same load. AllocateShaders replays that list
                   for every model that comes back out of the cache.

"It must be the linear scan" is exactly the kind of sentence that produced six
wrong designs in one day last week, and SHD-15 died of it in the other
direction - arithmetic said the shader cache walk was 540 ms and the measurement
said one. So: counters first, on all four, and the next commit is whichever one
the run names.
*/
int64_t		tr_modelFindAssetNs;
int			tr_modelFindAssetCalls;
int64_t		tr_modelFindAssetSteps;
int64_t		tr_modelFindFileNs;
int			tr_modelFindFileCalls;
int64_t		tr_modelFindFileSteps;
int64_t		tr_modelReadNs;
int			tr_modelReadFiles;
int			tr_modelReadBytes;
int64_t		tr_modelShaderNs;
int			tr_modelShaderCalls;
int			tr_modelShaderReplays;

CModelCacheManager::FileCache::iterator CModelCacheManager::FindFile( const char *path )
{
	const int64_t	started = Sys_Nanoseconds();
	FileCache::iterator it;

	tr_modelFindFileCalls++;

	// Counted by hand rather than with find_if, because the number of entries
	// LOOKED AT is the whole question and find_if will not say.
	for ( it = std::begin(files); it != std::end(files); ++it )
	{
		tr_modelFindFileSteps++;
		if ( strcmp( path, it->path ) == 0 )
			break;
	}

	tr_modelFindFileNs += Sys_Nanoseconds() - started;
	return it;
}

static const byte FakeGLAFile[] =
{
	0x32, 0x4C, 0x47, 0x41, 0x06, 0x00, 0x00, 0x00, 0x2A, 0x64, 0x65, 0x66, 0x61, 0x75, 0x6C, 0x74,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x01, 0x00, 0x00, 0x00,
	0x14, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x18, 0x01, 0x00, 0x00, 0x68, 0x00, 0x00, 0x00,
	0x26, 0x01, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x4D, 0x6F, 0x64, 0x56, 0x69, 0x65, 0x77, 0x20,
	0x69, 0x6E, 0x74, 0x65, 0x72, 0x6E, 0x61, 0x6C, 0x20, 0x64, 0x65, 0x66, 0x61, 0x75, 0x6C, 0x74,
	0x00, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD,
	0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD,
	0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0xCD, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
	0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFD, 0xBF, 0xFE, 0x7F, 0xFE, 0x7F, 0xFE, 0x7F,
	0x00, 0x80, 0x00, 0x80, 0x00, 0x80
};

qboolean CModelCacheManager::LoadFile( const char *pFileName, void **ppFileBuffer, qboolean *pbAlreadyCached )
{
	char path[MAX_QPATH];
	NormalizePath(path, pFileName, sizeof(path));

	auto cacheEntry = FindFile(path);
	if ( cacheEntry != std::end(files) )
	{
		*ppFileBuffer = cacheEntry->pDiskImage;
		*pbAlreadyCached = qtrue;

		return qtrue;
	}

	*pbAlreadyCached = qfalse;

	// special case intercept first...
	if (!strcmp (sDEFAULT_GLA_NAME ".gla", path))
	{
		// return fake params as though it was found on disk...
		void *pvFakeGLAFile = R_Z_Malloc(sizeof (FakeGLAFile), TAG_FILESYS, qfalse);

		memcpy(pvFakeGLAFile, &FakeGLAFile[0], sizeof (FakeGLAFile));
		*ppFileBuffer = pvFakeGLAFile;

		return qtrue;
	}

	const int64_t	readStarted = Sys_Nanoseconds();
	int len = FS_ReadFile(path, ppFileBuffer);

	tr_modelReadNs += Sys_Nanoseconds() - readStarted;
	if ( len > 0 )
	{
		tr_modelReadFiles++;
		tr_modelReadBytes += len;
	}

	if ( len == -1 || *ppFileBuffer == NULL )
	{
		return qfalse;
	}

	// Every model goes through here, and this is the only place that knows how
	// long the file actually is: the loaders are handed a pointer and nothing
	// else, which is why not one of them ever compared an offset against the
	// end of the file. R_LoadMDXM takes ofsEnd straight out of the file and
	// allocates and copies that many bytes out of this buffer. See
	// rd-common/mdx_check.h.
	//
	// A malformed model is treated as a missing one, which every caller already
	// handles - that is what a file that is not there gives them.
	//
	// The record sizes the checker counts in are spelled out there so that it
	// depends on nothing and can be handed malformed files by a test. Spelled
	// out is not the same as right, so they are tied to the real structures
	// here, where mdx_format.h is in scope. Two of the BSP element sizes were
	// guessed wrong when the same thing was done for cm_load.cpp, and only the
	// measurement caught it.
	static_assert( sizeof( mdxmSurface_t ) == 4 * 10, "mdxmSurface_t" );
	static_assert( sizeof( mdxmVertex_t ) == 32, "mdxmVertex_t" );
	static_assert( sizeof( mdxmVertexTexCoord_t ) == 8, "mdxmVertexTexCoord_t" );
	static_assert( sizeof( mdxmTriangle_t ) == 12, "mdxmTriangle_t" );
	static_assert( sizeof( mdxmLOD_t ) == 4, "mdxmLOD_t" );
	static_assert( sizeof( mdxmLODSurfOffset_t ) == 4, "mdxmLODSurfOffset_t" );
	static_assert( offsetof( mdxmSurfHierarchy_t, childIndexes ) == 144,
		"mdxmSurfHierarchy_t up to childIndexes" );
	static_assert( offsetof( mdxaSkel_t, children ) == 172,
		"mdxaSkel_t up to children" );
	static_assert( sizeof( mdxaCompQuatBone_t ) == 14, "mdxaCompQuatBone_t" );
	static_assert( sizeof( md3Surface_t ) == 108, "md3Surface_t" );
	static_assert( sizeof( md3Shader_t ) == 68, "md3Shader_t" );
	static_assert( sizeof( md3Triangle_t ) == 12, "md3Triangle_t" );
	static_assert( sizeof( md3St_t ) == 8, "md3St_t" );
	static_assert( sizeof( md3XyzNormal_t ) == 8, "md3XyzNormal_t" );
	static_assert( sizeof( md3Tag_t ) == 112, "md3Tag_t" );

	{
		const char *bad = MDX_CheckModel( (const unsigned char *)*ppFileBuffer, (size_t)len );

		if ( bad ) {
			CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "%s: %s\n", path, bad );
			FS_FreeFile( *ppFileBuffer );
			*ppFileBuffer = NULL;
			return qfalse;
		}
	}

	CL_RefPrintf( PRINT_DEVELOPER, "C_LoadFile(): Loaded %s from disk\n", pFileName );

	return qtrue;
}


void* CModelCacheManager::Allocate( int iSize, void *pvDiskBuffer, const char *psModelFileName, qboolean *bAlreadyFound, memtag_t eTag )
{
	int		iChecksum;
	char	sModelName[MAX_QPATH];

	/* Standard NULL checking. */
	if( !psModelFileName || !psModelFileName[0] )
		return NULL;

	if( !bAlreadyFound )
		return NULL;

	NormalizePath(sModelName, psModelFileName, sizeof(sModelName));

	CachedFile *pFile = nullptr;
	auto cacheEntry = FindFile(sModelName);
	if (cacheEntry == files.end())
	{
		/* Create this image. */

		if( pvDiskBuffer )
			Z_MorphMallocTag( pvDiskBuffer, eTag );
		else
			pvDiskBuffer = R_Z_Malloc(iSize, eTag, qfalse);

		files.emplace_back();
		pFile = &files.back();
		pFile->pDiskImage = pvDiskBuffer;
		pFile->iAllocSize = iSize;
		Q_strncpyz(pFile->path, sModelName, sizeof(pFile->path));

		if( FS_FileIsInPAK( sModelName, &iChecksum ) )
			pFile->iPAKChecksum = iChecksum;  /* Otherwise, it will be -1. */

		*bAlreadyFound = qfalse;
	}
	else
	{
		/*
		 * Already found it.
		 * TODO: shader caching.
		 */
		*bAlreadyFound = qtrue;
		pFile = &(*cacheEntry);
	}

	pFile->iLevelLastUsedOn = C_GetLevel();

	return pFile->pDiskImage;
}

/*
 * Clears out the cache (done on renderer shutdown I suppose)
 */
// "I suppose" is doing a lot of work in that comment, and the file profile says
// what actually happens: on t1_sour 279 files are read a second time for 20.8 MB,
// and on t1_rail 31 files for 15.1 MB, one of them models/players/_humanoid/
// _humanoid.gla at 11.5 MB. Every one of them is read exactly twice.
//
// Twice is the shape of a wipe between two registration passes. A map load has
// two: the server spawns the map's entities and their models are registered
// against a renderer whose tr is wiped, and then the client registers the same
// models again. If the file cache is emptied between the two, everything the
// server touched is inflated a second time.
//
// So this counts what it drops, and the report prints it beside the model
// numbers. If the count is nonzero in the middle of a load, that is the answer.
int		tr_modelCacheDrops;
int		tr_modelCacheDropped;
int64_t	tr_modelCacheDroppedBytes;

void CModelCacheManager::DeleteAllModelHandles( void )
{
	AssetCache().swap(assets);
}

void CModelCacheManager::DeleteAll( void )
{
	tr_modelCacheDrops++;

	for ( auto& file : files )
	{
		tr_modelCacheDropped++;
		tr_modelCacheDroppedBytes += file.iAllocSize;
		R_Z_Free(file.pDiskImage);
	}

	FileCache().swap(files);
	AssetCache().swap(assets);

	// The animation.cfg cache keys off the same models and has to go with them:
	// a cached model with a re-read cfg has frame numbers that no longer match
	// its skeleton.
	extern void RE_AnimationCFGs_DeleteAll( void );
	RE_AnimationCFGs_DeleteAll();
}

/*
 * Scans the cache for assets which don't match the checksum, and dumps
 * those that don't match.
 */
void CModelCacheManager::DumpNonPure( void )
{
	CL_RefPrintf( PRINT_DEVELOPER,  "CCacheManager::DumpNonPure():\n");

	for ( auto it = files.begin(); it != files.end(); /* empty */ )
	{
		int iChecksum;
		int iInPak = FS_FileIsInPAK( it->path, &iChecksum );

		if( iInPak == -1 || iChecksum != it->iPAKChecksum )
		{
			/* Erase the file because it doesn't match the checksum */
			CL_RefPrintf( PRINT_DEVELOPER, "Dumping none pure model \"%s\"", it->path );

			if( it->pDiskImage )
				R_Z_Free( it->pDiskImage );

			it = files.erase(it);
		}
		else
		{
			++it;
		}
	}

	CL_RefPrintf( PRINT_DEVELOPER, "CCacheManager::DumpNonPure(): Ok\n");
}

CModelCacheManager::AssetCache::iterator CModelCacheManager::FindAsset( const char *path )
{
	const int64_t	started = Sys_Nanoseconds();
	AssetCache::iterator it;

	tr_modelFindAssetCalls++;

	for ( it = std::begin(assets); it != std::end(assets); ++it )
	{
		tr_modelFindAssetSteps++;
		if ( strcmp( path, it->path ) == 0 )
			break;
	}

	tr_modelFindAssetNs += Sys_Nanoseconds() - started;
	return it;
}

// The loader half of the same split, kept where the loaders are.
extern int64_t	tr_modelLoadMD3Ns;
extern int		tr_modelLoadMD3Calls;
extern int64_t	tr_modelLoadMDXMNs;
extern int		tr_modelLoadMDXMCalls;
extern int64_t	tr_modelLoadMDXANs;
extern int		tr_modelLoadMDXACalls;
extern int		tr_modelLodProbes;
extern int		tr_modelLodFound;
extern int64_t	tr_modelRegisterNs;
extern int		tr_modelRegisterCalls;
extern int		tr_modelRegisterCached;
extern int64_t	tr_md3WeldNs;
extern int		tr_md3WeldFrames;
extern int		tr_md3WeldVerts;
extern int64_t	tr_md3ShaderNs;
extern int		tr_md3ShaderCalls;
extern int		tr_md3ShaderCacheHits;
extern int		tr_md3ShaderFromText;
extern int		tr_md3ShaderFromImage;
extern int64_t	tr_md3ShaderLookupNs;
extern int64_t	tr_md3ShaderParseNs;
extern int64_t	tr_md3ShaderFinishNs;
extern int64_t	tr_md3ShaderPicturesNs;
extern int64_t	tr_md3VboNs;
extern int		tr_md3VboCalls;
extern int64_t	tr_glmCacheNs;
extern int64_t	tr_glmAnimNs;
extern int64_t	tr_glmSurfNs;
extern int64_t	tr_glmShaderNs;
extern int		tr_glmShaderCalls;
extern int64_t	tr_glmLodNs;
extern int		tr_glmLodSurfs;
extern int64_t	tr_glmWeldNs;
extern int64_t	tr_glmVboNs;
extern int		tr_glmVboCalls;
extern int64_t	tr_vboMikktNs;
extern int		tr_vboMikktTris;
extern int64_t	tr_vboCreateNs;
extern int		tr_vboCreateCalls;
extern int		tr_vboCreateKB;

void R_ModelCostReport( void )
{
	if ( tr_modelFindAssetCalls == 0 && tr_modelFindFileCalls == 0 ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL,
		"register model: %i call(s), %i ms; %i answered by the cache outright\n",
		tr_modelRegisterCalls, (int)( tr_modelRegisterNs / 1000000 ),
		tr_modelRegisterCached );

	CL_RefPrintf( PRINT_ALL,
		"model cache: %i asset lookup(s) over %i.%01i k step(s), %i ms; "
		"%i file lookup(s) over %i.%01i k step(s), %i ms\n",
		tr_modelFindAssetCalls,
		(int)( tr_modelFindAssetSteps / 1000 ),
		(int)( ( tr_modelFindAssetSteps % 1000 ) / 100 ),
		(int)( tr_modelFindAssetNs / 1000000 ),
		tr_modelFindFileCalls,
		(int)( tr_modelFindFileSteps / 1000 ),
		(int)( ( tr_modelFindFileSteps % 1000 ) / 100 ),
		(int)( tr_modelFindFileNs / 1000000 ) );

	CL_RefPrintf( PRINT_ALL,
		"  %-10s %5i ms over %i file(s), %i.%01i MB\n", "reading",
		(int)( tr_modelReadNs / 1000000 ), tr_modelReadFiles,
		tr_modelReadBytes / 1048576,
		( ( tr_modelReadBytes % 1048576 ) * 10 ) / 1048576 );

	// A model names a shader per surface, and the list is REPLAYED out of the
	// cache every time a model that is already loaded is registered again.
	CL_RefPrintf( PRINT_ALL,
		"  %-10s %5i ms over %i call(s) in %i replay(s)\n", "shaders",
		(int)( tr_modelShaderNs / 1000000 ), tr_modelShaderCalls,
		tr_modelShaderReplays );

	// A name without an extension is tried by three loaders, and each of those
	// walks up to MD3_MAX_LODS filenames. This is how many of those attempts
	// there were and how many found anything.
	CL_RefPrintf( PRINT_ALL,
		"  %-10s %i probe(s), %i found\n", "lods",
		tr_modelLodProbes, tr_modelLodFound );

	CL_RefPrintf( PRINT_ALL,
		"  %-10s %5i ms over %i call(s)\n", "md3",
		(int)( tr_modelLoadMD3Ns / 1000000 ), tr_modelLoadMD3Calls );
	CL_RefPrintf( PRINT_ALL,
		"  %-10s %5i ms over %i call(s)\n", "glm",
		(int)( tr_modelLoadMDXMNs / 1000000 ), tr_modelLoadMDXMCalls );
	CL_RefPrintf( PRINT_ALL,
		"  %-10s %5i ms over %i call(s)\n", "gla",
		(int)( tr_modelLoadMDXANs / 1000000 ), tr_modelLoadMDXACalls );

	// And what is inside the md3 loader. Parsing is what is left over: this
	// prints the three parts that can be pointed at, and the difference from
	// the md3 line above is the byte swapping and the unpacking.
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms over %i call(s)\n", "shaders",
		(int)( tr_md3ShaderNs / 1000000 ), tr_md3ShaderCalls );
	CL_RefPrintf( PRINT_ALL,
		"      %i cache, %i text, %i picture; lookup %i ms, parse %i ms, "
		"finish %i ms, of which pictures %i ms\n",
		tr_md3ShaderCacheHits, tr_md3ShaderFromText, tr_md3ShaderFromImage,
		(int)( tr_md3ShaderLookupNs / 1000000 ),
		(int)( tr_md3ShaderParseNs / 1000000 ),
		(int)( tr_md3ShaderFinishNs / 1000000 ),
		(int)( tr_md3ShaderPicturesNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms over %i frame(s), %i vertex gather(s)\n", "welding",
		(int)( tr_md3WeldNs / 1000000 ), tr_md3WeldFrames, tr_md3WeldVerts );
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms over %i call(s)\n", "vbo",
		(int)( tr_md3VboNs / 1000000 ), tr_md3VboCalls );

	// And what is inside the .glm loader, on the same terms. "gla" here is the
	// skeleton registration this loader does by recursion, so it is a part of
	// the glm line above and it also appears in the gla line - the two are the
	// same work seen from two sides, not two costs.
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms\n", "cache", (int)( tr_glmCacheNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms\n", "gla", (int)( tr_glmAnimNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms, of which shaders %i ms over %i call(s)\n", "surfaces",
		(int)( tr_glmSurfNs / 1000000 ),
		(int)( tr_glmShaderNs / 1000000 ), tr_glmShaderCalls );
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms over %i surface(s)\n", "lods",
		(int)( tr_glmLodNs / 1000000 ), tr_glmLodSurfs );
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms\n", "welding", (int)( tr_glmWeldNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL,
		"    %-8s %5i ms over %i call(s)\n", "glmvbo",
		(int)( tr_glmVboNs / 1000000 ), tr_glmVboCalls );

	// Both builders together, because the question - where does the vertex
	// buffer time go - is the same one for md3 and for glm and the two answers
	// would only ever be added up.
	CL_RefPrintf( PRINT_ALL,
		"  %-10s emptied %i time(s), %i entr(ies) dropped, %i.%01i MB\n", "cache drop",
		tr_modelCacheDrops, tr_modelCacheDropped,
		(int)( tr_modelCacheDroppedBytes / 1048576 ),
		(int)( ( ( tr_modelCacheDroppedBytes % 1048576 ) * 10 ) / 1048576 ) );

	CL_RefPrintf( PRINT_ALL,
		"  %-10s %i ms tangents over %i triangle(s), %i ms creating %i buffer(s), %i KB\n",
		"buffers",
		(int)( tr_vboMikktNs / 1000000 ), tr_vboMikktTris,
		(int)( tr_vboCreateNs / 1000000 ), tr_vboCreateCalls, tr_vboCreateKB );

	tr_modelFindAssetNs = 0;
	tr_modelFindAssetCalls = 0;
	tr_modelFindAssetSteps = 0;
	tr_modelFindFileNs = 0;
	tr_modelFindFileCalls = 0;
	tr_modelFindFileSteps = 0;
	tr_modelReadNs = 0;
	tr_modelReadFiles = 0;
	tr_modelReadBytes = 0;
	tr_modelShaderNs = 0;
	tr_modelShaderCalls = 0;
	tr_modelShaderReplays = 0;
	tr_modelLoadMD3Ns = 0;
	tr_modelLoadMD3Calls = 0;
	tr_modelLoadMDXMNs = 0;
	tr_modelLoadMDXMCalls = 0;
	tr_modelLoadMDXANs = 0;
	tr_modelLoadMDXACalls = 0;
	tr_modelLodProbes = 0;
	tr_modelLodFound = 0;
	tr_modelRegisterNs = 0;
	tr_modelRegisterCalls = 0;
	tr_modelRegisterCached = 0;
	tr_md3WeldNs = 0;
	tr_md3WeldFrames = 0;
	tr_md3WeldVerts = 0;
	tr_md3ShaderNs = 0;
	tr_md3ShaderCalls = 0;
	tr_md3ShaderCacheHits = 0;
	tr_md3ShaderFromText = 0;
	tr_md3ShaderFromImage = 0;
	tr_md3ShaderLookupNs = 0;
	tr_md3ShaderParseNs = 0;
	tr_md3ShaderFinishNs = 0;
	tr_md3ShaderPicturesNs = 0;
	tr_md3VboNs = 0;
	tr_md3VboCalls = 0;
	tr_glmCacheNs = 0;
	tr_glmAnimNs = 0;
	tr_glmSurfNs = 0;
	tr_glmShaderNs = 0;
	tr_glmShaderCalls = 0;
	tr_glmLodNs = 0;
	tr_glmLodSurfs = 0;
	tr_glmWeldNs = 0;
	tr_glmVboNs = 0;
	tr_glmVboCalls = 0;
	tr_vboMikktNs = 0;
	tr_vboMikktTris = 0;
	tr_vboCreateNs = 0;
	tr_vboCreateCalls = 0;
	tr_vboCreateKB = 0;
	tr_modelCacheDrops = 0;
	tr_modelCacheDropped = 0;
	tr_modelCacheDroppedBytes = 0;
}

qhandle_t CModelCacheManager::GetModelHandle( const char *fileName )
{
	char path[MAX_QPATH];
	NormalizePath(path, fileName, sizeof(path));

	const auto it = FindAsset(path);
	if( it == std::end(assets) )
		return -1; // asset not found

	return it->handle;
}

void CModelCacheManager::InsertModelHandle( const char *fileName, qhandle_t handle )
{
	char path[MAX_QPATH];
	NormalizePath(path, fileName, sizeof(path));

	Asset asset;
	asset.handle = handle;
	Q_strncpyz(asset.path, path, sizeof(asset.path));
	assets.emplace_back(asset);
}

qboolean CModelCacheManager::LevelLoadEnd( qboolean deleteUnusedByLevel )
{
	qboolean bAtLeastOneModelFreed	= qfalse;

	CL_RefPrintf( PRINT_DEVELOPER, S_COLOR_GREEN "CModelCacheManager::LevelLoadEnd():\n");

	for ( auto it = files.begin(); it != files.end(); /* empty */ )
	{
		bool bDeleteThis = false;

		if( deleteUnusedByLevel )
			bDeleteThis = (it->iLevelLastUsedOn != C_GetLevel());
		else
			bDeleteThis = (it->iLevelLastUsedOn < C_GetLevel());

		if( bDeleteThis )
		{
			CL_RefPrintf( PRINT_DEVELOPER, S_COLOR_GREEN "Dumping \"%s\"", it->path);
			if( it->pDiskImage )
			{
				R_Z_Free( it->pDiskImage );
				bAtLeastOneModelFreed = qtrue;	// FIXME: is this correct? shouldn't it be in the next lower scope?
			}

			it = files.erase(it);
		}
		else
		{
			++it;
		}
	}

	CL_RefPrintf( PRINT_DEVELOPER, S_COLOR_GREEN "CModelCacheManager::LevelLoadEnd(): Ok\n");

	return bAtLeastOneModelFreed;
}

/*
 * Wrappers for the above funcs so they export properly.
 */

qboolean C_Models_LevelLoadEnd( qboolean deleteUnusedByLevel )
{
	return CModelCache->LevelLoadEnd(deleteUnusedByLevel);
}

qboolean C_Images_LevelLoadEnd()
{
	return qfalse;
}

/*
 * Shader storage and retrieval, unique to the model caching
 */

void CModelCacheManager::StoreShaderRequest( const char *psModelFileName, const char *psShaderName, int *piShaderIndexPoke )
{
	char sModelName[MAX_QPATH];
	NormalizePath(sModelName, psModelFileName, sizeof(sModelName));

	auto file = FindFile(sModelName);
	if ( file == files.end() )
	{
		return;
	}

	if( file->pDiskImage == NULL )
	{
		/* Shouldn't even happen. */
		assert(0);
		return;
	}

	int iNameOffset =		  psShaderName		- (char *)file->pDiskImage;
	int iPokeOffset = (char*) piShaderIndexPoke	- (char *)file->pDiskImage;

	file->shaderCache.push_back(ShaderCacheEntry(iNameOffset, iPokeOffset));
}

void CModelCacheManager::AllocateShaders( const char *psFileName )
{
	// if we already had this model entry, then re-register all the shaders it wanted...

	char sModelName[MAX_QPATH];
	NormalizePath(sModelName, psFileName, sizeof(sModelName));

	auto file = FindFile(sModelName);
	if ( file == files.end() )
	{
		return;
	}

	if( file->pDiskImage == NULL )
	{
		/* Shouldn't even happen. */
		assert(0);
		return;
	}

	tr_modelShaderReplays++;

	for( const ShaderCacheEntry& shader : file->shaderCache )
	{
		const int64_t	shaderStarted = Sys_Nanoseconds();
		char *psShaderName		=		 ((char*)file->pDiskImage + shader.nameOffset);
		int  *piShaderPokePtr	= (int *)((char*)file->pDiskImage + shader.pokeOffset);

		// Same NULL case as the two model loaders that fill this cache: tr is
		// wiped from Hunk_Clear until RE_BeginRegistration, and this replay can
		// be driven from inside that window. See the note in R_LoadMDXM.
		shader_t *sh = R_FindShader(psShaderName, lightmapsNone, stylesDefault, qtrue);
		if ( !sh || sh->defaultShader )
			*piShaderPokePtr = 0;
		else
			*piShaderPokePtr = sh->index;

		tr_modelShaderNs += Sys_Nanoseconds() - shaderStarted;
		tr_modelShaderCalls++;
	}
}
