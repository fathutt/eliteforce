#include "client.h"
#include "cl_hotreload.h"
#include "asset/dfw.h"
#include "core/file_watcher.h"
#include "ui/rml/cl_rml.h"

#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr int kHotReloadDebounceMs = 75;
constexpr int kHotReloadMaxWatchDirs = 16;
constexpr int kViewposRestoreTimeoutMs = 15000;
constexpr int kDevCmdPollIntervalMs = 40;
constexpr const char *kDevCmdFile = "dev_cmd.cfg";
constexpr const char *kDevCmdDoneFile = "dev_cmd.done";

struct PendingViewposRestore {
	bool active = false;
	char mapName[MAX_QPATH] = {};
	int prevServerId = 0;
	int queuedAtMs = 0;
	vec3_t origin = { 0.0f, 0.0f, 0.0f };
	vec3_t angles = { 0.0f, 0.0f, 0.0f };
};

cvar_t *r_hotReload = nullptr;
std::unique_ptr<df3::FileWatcher> s_watcher;
PendingViewposRestore s_pendingViewpos;
int s_lastDevCmdPollMs = 0;
uint32_t s_devCmdSeq = 0;

void Cmd_DevCmdDone_f( void ) {
	const std::string stamp = std::to_string( ++s_devCmdSeq ) + "\n";
	FS_WriteFile( kDevCmdDoneFile, stamp.data(), static_cast<int>( stamp.size() ) );
}

void PollDevCmdFile() {
	if ( Cvar_VariableIntegerValue( "devMode" ) == 0 ) {
		return;
	}
	const int nowMs = Sys_Milliseconds();
	if ( s_lastDevCmdPollMs != 0 && nowMs - s_lastDevCmdPollMs < kDevCmdPollIntervalMs ) {
		return;
	}
	s_lastDevCmdPollMs = nowMs;

	if ( !FS_FileExists( kDevCmdFile ) ) {
		return;
	}

	const char *osPath = FS_BuildOSPath(
		Cvar_VariableString( "fs_homepath" ),
		FS_GetCurrentGameDir(),
		kDevCmdFile );
	if ( !osPath || !osPath[0] ) {
		return;
	}

	std::ifstream in( osPath, std::ios::binary );
	if ( !in.is_open() ) {
		return;
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	in.close();

	const std::string body = ss.str();
	FS_HomeRemove( kDevCmdFile );
	if ( body.empty() ) {
		return;
	}

	FS_HomeRemove( kDevCmdDoneFile );
	Com_Printf( "HotReload: executing %s (%zu bytes)\n", kDevCmdFile, body.size() );
	Cbuf_AddText( body.c_str() );
	if ( body.back() != '\n' ) {
		Cbuf_AddText( "\n" );
	}
	Cbuf_AddText( "__dev_cmd_done\n" );
}

bool HotReloadAllowed() {
	// DET-10: never run hot reload during journal recording or replay playback.
	if ( com_journal && com_journal->integer != 0 ) {
		return false;
	}
	return r_hotReload && r_hotReload->integer != 0;
}

void StopWatcher() {
	if ( s_watcher ) {
		s_watcher->stop();
		s_watcher.reset();
	}
}

void StartOrSyncWatcher() {
	StopWatcher();
	if ( !HotReloadAllowed() ) {
		return;
	}

	char dirs[kHotReloadMaxWatchDirs][MAX_OSPATH];
	const int count = FS_GetWatchDirs( dirs, kHotReloadMaxWatchDirs );
	if ( count <= 0 ) {
		return;
	}

	auto watcher = std::make_unique<df3::FileWatcher>( kHotReloadDebounceMs );
	int added = 0;
	for ( int i = 0; i < count; ++i ) {
		if ( watcher->addWatch( dirs[i], true ) > 0 ) {
			++added;
		}
	}
	if ( added <= 0 ) {
		return;
	}

	watcher->start();
	s_watcher = std::move( watcher );
	// BUG-5: pick up any assets created on disk before r_hotReload was turned on.
	FS_RefreshLooseIndices();
	Com_Printf( "HotReload: watching %d director%s (debounce %d ms)\n",
		added, added == 1 ? "y" : "ies", kHotReloadDebounceMs );
}

void QueueLevelReloadWithViewpos( const char *reason, const std::string &mapBase ) {
	char curMap[MAX_QPATH];
	int curServerId = 0;
	vec3_t origin = { 0.0f, 0.0f, 0.0f };
	vec3_t angles = { 0.0f, 0.0f, 0.0f };

	if ( !SV_GetHotReloadViewpos( curMap, sizeof( curMap ), &curServerId, origin, angles ) ) {
		return;
	}
	if ( !curMap[0] || Q_stricmp( curMap, mapBase.c_str() ) != 0 ) {
		return;
	}

	s_pendingViewpos.active = true;
	Q_strncpyz( s_pendingViewpos.mapName, curMap, sizeof( s_pendingViewpos.mapName ) );
	s_pendingViewpos.prevServerId = curServerId;
	s_pendingViewpos.queuedAtMs = Sys_Milliseconds();
	VectorCopy( origin, s_pendingViewpos.origin );
	VectorCopy( angles, s_pendingViewpos.angles );

	Com_Printf( "HotReload: reloading level '%s' (%s)\n", curMap, reason );
	Cbuf_AddText( va( "devmapbsp %s\n", curMap ) );
}

bool ValidateDfwBeforeReload( const std::string &vfsPath ) {
	void *raw = nullptr;
	const int len = FS_ReadFile( vfsPath.c_str(), &raw );
	if ( len <= 0 || !raw ) {
		Com_Printf( S_COLOR_YELLOW "HotReload: ignoring unreadable level '%s' (keeping current level)\n",
			vfsPath.c_str() );
		return false;
	}

	dfw::World world;
	std::string err;
	const bool ok = dfw::ReadBytes(
		static_cast<const uint8_t *>( raw ),
		static_cast<size_t>( len ),
		world,
		err );
	FS_FreeFile( raw );

	if ( !ok ) {
		Com_Printf( S_COLOR_YELLOW "HotReload: invalid level '%s' (%s) - keeping current level\n",
			vfsPath.c_str(), err.c_str() );
		return false;
	}
	return true;
}

void TryRestorePendingViewpos() {
	if ( !s_pendingViewpos.active ) {
		return;
	}
	if ( Sys_Milliseconds() - s_pendingViewpos.queuedAtMs > kViewposRestoreTimeoutMs ) {
		s_pendingViewpos.active = false;
		return;
	}

	char curMap[MAX_QPATH];
	int curServerId = 0;
	vec3_t dummyOrigin, dummyAngles;
	if ( !SV_GetHotReloadViewpos( curMap, sizeof( curMap ), &curServerId, dummyOrigin, dummyAngles ) ) {
		return;
	}
	if ( curServerId == s_pendingViewpos.prevServerId ) {
		return;
	}
	if ( Q_stricmp( curMap, s_pendingViewpos.mapName ) != 0 ) {
		s_pendingViewpos.active = false;
		return;
	}

	// Cmd_SetViewpos_f subtracts 25 from Z and TeleportPlayer adds 1,
	// so +24 restores the exact captured ps->origin[2].
	// Signature: setviewpos x y z yaw pitch
	const float x = s_pendingViewpos.origin[0];
	const float y = s_pendingViewpos.origin[1];
	const float z = s_pendingViewpos.origin[2] + 24.0f;
	const float yaw = s_pendingViewpos.angles[YAW];
	const float pitch = s_pendingViewpos.angles[PITCH];
	s_pendingViewpos.active = false;

	Cbuf_AddText( va( "setviewpos %.3f %.3f %.3f %.3f %.3f\n", x, y, z, yaw, pitch ) );
}

} // namespace

void CL_HotReloadInit( void ) {
	r_hotReload = Cvar_Get( "r_hotReload", "0", 0,
		"enable dev hot reload for textures, .dfm materials, .dfo models, .dfscript scripts, RmlUi, .dfl lighting, .dfw levels, shaders.pak, and .spv shaders" );
	Cmd_AddCommand( "__dev_cmd_done", Cmd_DevCmdDone_f );
	if ( HotReloadAllowed() ) {
		StartOrSyncWatcher();
	}
}

void CL_HotReloadSyncWatches( void ) {
	s_pendingViewpos.active = false;
	if ( HotReloadAllowed() ) {
		StartOrSyncWatcher();
	} else {
		StopWatcher();
	}
}

void CL_HotReloadShutdown( void ) {
	s_pendingViewpos.active = false;
	StopWatcher();
}

void CL_HotReloadFrame( void ) {
	if ( !r_hotReload ) {
		return;
	}

	if ( !HotReloadAllowed() ) {
		if ( s_watcher ) {
			Com_Printf( "HotReload: stopped\n" );
			StopWatcher();
		}
		s_pendingViewpos.active = false;
		return;
	}

	if ( !s_watcher ) {
		StartOrSyncWatcher();
		if ( !s_watcher ) {
			return;
		}
	}

	TryRestorePendingViewpos();
	PollDevCmdFile();

	std::vector<df3::FileChangeEvent> events = s_watcher->poll();
	if ( events.empty() ) {
		return;
	}

	bool wantShaderPak = false;
	bool wantRmlStyle = false;
	std::string rmlStyleSample;
	bool wantRmlReleaseTextures = false;
	std::vector<std::string> spvFiles;
	std::vector<std::string> rmlDocs;
	std::vector<std::string> images;
	std::vector<std::string> materials;
	std::vector<std::string> dfoFiles;
	std::vector<std::string> dflFiles;
	std::vector<std::string> dfwFiles;
	std::vector<std::string> dfscriptFiles;
	bool wantColorLuts = false;

	for ( const df3::FileChangeEvent &ev : events ) {
		const std::string normRel = df3::ToLowerNormalizedPath( ev.relativePath );
		const df3::HotReloadKind kind = df3::ClassifyHotReloadPath( normRel );
		if ( kind == df3::HotReloadKind::None ) {
			continue;
		}

		if ( ev.action == df3::FileAction::Deleted ) {
			Com_DPrintf( "HotReload: ignoring delete of '%s' (keeping last-known-good)\n",
				normRel.c_str() );
			continue;
		}

		// Make newly created/replaced loose files immediately visible to VFS.
		FS_NotifyExternalFile( ev.originalPath.c_str(), normRel.c_str() );

		switch ( kind ) {
			case df3::HotReloadKind::ShaderPak:
				wantShaderPak = true;
				break;
			case df3::HotReloadKind::ShaderSpv:
				spvFiles.push_back( ev.originalPath );
				break;
			case df3::HotReloadKind::RmlStyle:
				wantRmlStyle = true;
				rmlStyleSample = normRel;
				break;
			case df3::HotReloadKind::RmlDocument:
				rmlDocs.push_back( normRel );
				break;
			case df3::HotReloadKind::Material:
				materials.push_back( normRel );
				break;
			case df3::HotReloadKind::Image:
				images.push_back( normRel );
				break;
			case df3::HotReloadKind::ModelDfo:
				dfoFiles.push_back( normRel );
				break;
			case df3::HotReloadKind::LightingDfl:
				dflFiles.push_back( normRel );
				break;
			case df3::HotReloadKind::LevelDfw:
				dfwFiles.push_back( normRel );
				break;
			case df3::HotReloadKind::ColorLut:
				wantColorLuts = true;
				break;
			case df3::HotReloadKind::ScriptDfscript:
				dfscriptFiles.push_back( normRel );
				break;
			case df3::HotReloadKind::None:
				break;
		}
	}

	// 1. Shaders pack / loose .spv modules (Vulkan shader modules + pipeline cache reset).
	// If shaders.pak changed in the same batch, prefer full pak reload to avoid double teardown.
	if ( wantShaderPak && cls.rendererStarted && re.ReloadShaderPak ) {
		re.ReloadShaderPak();
	} else if ( !spvFiles.empty() && cls.rendererStarted && re.ReloadShaderSpvBatch ) {
		std::vector<const char *> ptrs;
		ptrs.reserve( spvFiles.size() );
		for ( const std::string &p : spvFiles ) {
			ptrs.push_back( p.c_str() );
		}
		re.ReloadShaderSpvBatch( ptrs.data(), static_cast<int>( ptrs.size() ) );
	}

	// 2. Textures (in-place image_t* reload + missing-image cache reset).
	if ( cls.rendererStarted && re.ReloadImageByPath ) {
		for ( const std::string &path : images ) {
			if ( re.ReloadImageByPath( path.c_str() ) ) {
				wantRmlReleaseTextures = true;
			}
		}
	}

	// 3. Materials (.dfm -> shader_t* in-place).
	if ( cls.rendererStarted && re.ReloadMaterialByPath ) {
		for ( const std::string &path : materials ) {
			re.ReloadMaterialByPath( path.c_str() );
		}
	}

	// 3b. Models (.dfo -> dfoRenderModel_t in-place).
	if ( cls.rendererStarted && re.ReloadModelByPath ) {
		for ( const std::string &path : dfoFiles ) {
			re.ReloadModelByPath( path.c_str() );
		}
	}

	// 3c. Color grading 3D LUTs (.cube -> in-place 3D texture re-upload).
	if ( wantColorLuts && cls.rendererStarted && re.ReloadColorLuts ) {
		const int reloaded = re.ReloadColorLuts();
		Com_Printf( "HotReload: reloaded %d 3D LUT(s)\n", reloaded );
	}

	// 4. RmlUi textures / stylesheets / documents.
	if ( CL_RmlActive() ) {
		if ( wantRmlReleaseTextures ) {
			CL_RmlReleaseTextures();
		}
		if ( wantRmlStyle ) {
			CL_RmlHotReloadStyle( rmlStyleSample.c_str() );
		}
		for ( const std::string &path : rmlDocs ) {
			CL_RmlHotReloadDocument( path.c_str() );
		}
	}

	// 5. Level (.dfw) takes priority over .dfl in the same batch (e.g. rebake).
	bool queuedLevelReload = false;
	for ( const std::string &path : dfwFiles ) {
		const std::string base = df3::ExtractLevelBaseName( path );
		if ( base.empty() ) {
			continue;
		}
		char curMap[MAX_QPATH];
		if ( !SV_GetHotReloadViewpos( curMap, sizeof( curMap ), nullptr, nullptr, nullptr ) ||
			 Q_stricmp( curMap, base.c_str() ) != 0 ) {
			continue;
		}
		if ( ValidateDfwBeforeReload( path ) ) {
			QueueLevelReloadWithViewpos( path.c_str(), base );
			queuedLevelReload = true;
			break;
		}
	}

	// 6. Lighting (.dfl): in-place upload; fall back to level reload on page-count/hasDeluxe change.
	if ( !queuedLevelReload && cls.rendererStarted && re.ReloadDflLighting ) {
		for ( const std::string &path : dflFiles ) {
			const int rc = re.ReloadDflLighting( path.c_str() );
			if ( rc < 0 ) {
				const std::string base = df3::ExtractLevelBaseName( path );
				if ( !base.empty() ) {
					QueueLevelReloadWithViewpos( "dfl layout changed", base );
					break;
				}
			}
		}
	}

	// 7. Sequence scripts (.dfscript, ENG-21 & CIN-03): hot-reload active space cinematics
	// in-place (works even in CA_CINEMATIC without sv_running), and invalidate server VM cache.
	if ( !dfscriptFiles.empty() ) {
		for ( const std::string &path : dfscriptFiles ) {
			CL_CinHotReloadSpaceScene( path.c_str() );
		}
	}
	if ( !queuedLevelReload && !dfscriptFiles.empty() &&
	     com_sv_running && com_sv_running->integer &&
	     Cvar_VariableIntegerValue( "devMode" ) != 0 ) {
		for ( const std::string &path : dfscriptFiles ) {
			Cbuf_AddText( va( "dev_reloadscript \"%s\"\n", path.c_str() ) );
		}
	}
}
