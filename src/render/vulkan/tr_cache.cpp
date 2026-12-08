// tr_cache.cpp - Cache models, images, and more..

#include "tr_local.h"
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

void R_ModelCostReport( void )
{
	if ( tr_modelFindAssetCalls == 0 && tr_modelFindFileCalls == 0 ) {
		return;
	}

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
