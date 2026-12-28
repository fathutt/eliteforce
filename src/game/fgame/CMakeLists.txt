# Hazard Engine -- 64-bit Single-Player fgame module (Season 1 + Season 2)
# Imported from vanilla Ritual Entertainment EF2 1.10 SDK (MP & BotLib removed).

file(GLOB HZ_GAME_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/game/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/game/*.c"
	)

set(HZ_SHARED_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplaydatabase.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplayformulamanager.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplaymanager.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/output.cpp"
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
	C_STANDARD 11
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
target_link_libraries(hazard_server_host PUBLIC detour recast)
# Propagate OBJECT files directly to linked executables so static archive
# stripping never drops CLASS_DECLARATION self-registrars on ld or MSVC.
target_sources(hazard_server_host INTERFACE $<TARGET_OBJECTS:hazard_game>)
if(NOT MSVC)
	target_compile_options(hazard_server_host PRIVATE -Wno-error)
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
	# GAME-01: keep real bug checks active (-Wformat, -Wformat-security, -Wuninitialized,
	# -Warray-bounds, -Wstrict-aliasing, -Wmisleading-indentation, -Wdangling-else, -Waddress);
	# suppress only pervasive 2003 SDK style noise.
	target_compile_options(hazard_game PRIVATE
		-Wno-write-strings
		-Wno-deprecated
		-Wno-deprecated-copy
		-Wno-unused-parameter
		-Wno-unused-variable
		-Wno-unused-but-set-variable
		-Wno-sign-compare
		-Wno-reorder
		-Wno-switch
		-Wno-parentheses
		-Wno-missing-field-initializers
		-Wno-char-subscripts
		-Wno-overloaded-virtual
		-Wno-invalid-offsetof
		-Wno-comment
		-Wno-ignored-qualifiers
		)
else()
	# GAME-01: drop /W0 so MSVC checks real bugs (/W3 + /we4715) while silencing 2003 style noise.
	target_compile_definitions(hazard_game PRIVATE
		MSVC_BUILD
		_CRT_SECURE_NO_WARNINGS
		_CRT_NONSTDC_NO_DEPRECATE
		NOMINMAX
		)
	target_compile_options(hazard_game PRIVATE
		/Zc:strictStrings-
		/W3
		/wd4018 # signed/unsigned mismatch
		/wd4100 # unreferenced formal parameter
		/wd4101 # unreferenced local variable
		/wd4127 # conditional expression is constant
		/wd4189 # initialized but not referenced
		/wd4201 # nameless struct/union
		/wd4244 # narrowing conversion
		/wd4267 # size_t to int narrowing
		/wd4305 # double to float truncation
		/wd4389 # signed/unsigned equality
		/wd4456 # local hides previous local
		/wd4457 # local hides parameter
		/wd4458 # local hides class member
		/wd4459 # local hides global
		/wd4706 # assignment within conditional
		/wd4996 # deprecated POSIX/CRT names
		)
endif()
