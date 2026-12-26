# Star Trek: Elite Force II -- 64-bit Single-Player fgame static library
# Imported from vanilla Ritual Entertainment EF2 1.10 SDK (MP & BotLib removed per SCOPE.md).

file(GLOB EF2_GAME_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/game/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/game/*.c"
	)

set(EF2_SHARED_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplaydatabase.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplayformulamanager.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/gameplaymanager.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared/qcommon/output.cpp"
	"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
	)

add_library(ef2_fgame SHARED
	${EF2_GAME_SOURCES}
	${EF2_SHARED_SOURCES}
	)

set_target_properties(ef2_fgame PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	C_STANDARD 11
	C_VISIBILITY_PRESET hidden
	CXX_VISIBILITY_PRESET hidden
	VISIBILITY_INLINES_HIDDEN ON
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
	)

target_include_directories(ef2_fgame PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}/game"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared"
	"${CMAKE_CURRENT_SOURCE_DIR}/exec"
	)

# Isolated server host library: keeps EF2's legacy q_shared.h / g_public.h headers
# strictly PRIVATE so df3.x86_64 never gets EF2 headers on its include path.
add_library(ef2_server_host STATIC
	"${CMAKE_SOURCE_DIR}/src/server/ef2_world_col.cpp"
	"${CMAKE_SOURCE_DIR}/src/server/ef2_server.cpp"
	)
set_target_properties(ef2_server_host PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	)
target_include_directories(ef2_server_host PRIVATE
	"${CMAKE_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}/game"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared"
	"${CMAKE_CURRENT_SOURCE_DIR}/exec"
	)
target_link_libraries(ef2_server_host PUBLIC ef2_fgame detour recast)
if(NOT MSVC)
	target_compile_options(ef2_server_host PRIVATE -Wno-error)
endif()

target_compile_definitions(ef2_fgame PRIVATE
	GAME_DLL
	EF2_SINGLEPLAYER_ONLY=1
	)

if(NOT MSVC)
	target_compile_definitions(ef2_fgame PRIVATE
		LINUX
		stricmp=strcasecmp
		strcmpi=strcasecmp
		strnicmp=strncasecmp
		_stricmp=strcasecmp
		_strnicmp=strncasecmp
		)
	target_compile_options(ef2_fgame PRIVATE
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
		-Wno-format-security
		-Wno-format
		-Wno-char-subscripts
		-Wno-overloaded-virtual
		-Wno-strict-aliasing
		-Wno-invalid-offsetof
		-Wno-comment
		-Wno-misleading-indentation
		-Wno-dangling-else
		-Wno-address
		-Wno-nonnull-compare
		-Wno-class-memaccess
		-Wno-stringop-truncation
		-Wno-stringop-overflow
		-Wno-array-bounds
		-Wno-restrict
		-Wno-maybe-uninitialized
		-Wno-uninitialized
		)
else()
	# Match Clang's -Wno-write-strings for legacy EF2 1.10 SDK string literals.
	target_compile_definitions(ef2_fgame PRIVATE
		MSVC_BUILD
		_CRT_SECURE_NO_WARNINGS
		_CRT_NONSTDC_NO_DEPRECATE
		NOMINMAX
		)
	target_compile_options(ef2_fgame PRIVATE
		/Zc:strictStrings-
		/W0
		)
endif()
