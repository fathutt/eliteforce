# Hazard Engine -- 64-bit Single-Player fgame module (Season 1 + Season 2)
# Imported from vanilla Ritual Entertainment EF2 1.10 SDK (MP & BotLib removed).

file(GLOB HZ_GAME_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/game/*.cpp"
	)

set(HZ_SHARED_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplaydatabase.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplayformulamanager.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplaymanager.cpp"
	)

# GAME-02: object library linked directly into hazard / hazard.exe (no DLL boundary;
# OBJECT prevents static-archive stripping of CLASS_DECLARATION self-registrars on
# both Linux ld and MSVC, while core math/color/string/dfscript come from src/core/).
add_library(hazard_game OBJECT
	${HZ_GAME_SOURCES}
	${HZ_SHARED_SOURCES}
	)

set_target_properties(hazard_game PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	)

target_include_directories(hazard_game PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}/game"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared"
	"${CMAKE_CURRENT_SOURCE_DIR}/exec"
	)

# Isolated server host library: keeps legacy fgame q_shared.h / g_public.h headers
# strictly PRIVATE so hazard never gets conflicting legacy headers on its include path.
add_library(hazard_server_host STATIC
	"${CMAKE_SOURCE_DIR}/src/server/hz_world_col.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/hz_server.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/hz_asset_bridge.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/hz_fx_bridge.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/hz_anim_runtime.cpp"
	)
set_target_properties(hazard_server_host PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	)
target_include_directories(hazard_server_host PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}/game"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared"
	"${CMAKE_CURRENT_SOURCE_DIR}/exec"
	)
target_link_libraries(hazard_server_host PUBLIC detour recast dffx df3physics)
# Propagate OBJECT files directly to linked executables so static archive
# stripping never drops CLASS_DECLARATION self-registrars on ld or MSVC.
target_sources(hazard_server_host INTERFACE $<TARGET_OBJECTS:hazard_game>)
if(NOT MSVC)
	target_compile_options(hazard_server_host PRIVATE
		-Wall
		-Wextra
		-Wunused-parameter
		-Wmissing-field-initializers
		-Wcomment
		-Wwrite-strings
		$<$<COMPILE_LANGUAGE:CXX>:-Winvalid-offsetof>
		)
endif()

target_compile_definitions(hazard_game PRIVATE
	GAME_DLL
	EF2_SINGLEPLAYER_ONLY=1
	)

if(NOT MSVC)
	target_compile_definitions(hazard_game PRIVATE
		LINUX
		stricmp=strcasecmp
		strcmpi=strcasecmp
		strnicmp=strncasecmp
		_stricmp=strcasecmp
		_strnicmp=strncasecmp
		)
	target_compile_options(hazard_game PRIVATE
		-Wall
		-Wextra
		-Wunused-parameter
		-Wmissing-field-initializers
		-Wcomment
		-Wwrite-strings
		$<$<COMPILE_LANGUAGE:CXX>:-Winvalid-offsetof>
		)
else()
	target_compile_definitions(hazard_game PRIVATE
		MSVC_BUILD
		_CRT_SECURE_NO_WARNINGS
		_CRT_NONSTDC_NO_DEPRECATE
		NOMINMAX
		)
	target_compile_options(hazard_game PRIVATE
		/W3
		)
endif()
