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
	)

add_library(ef2_fgame STATIC
	${EF2_GAME_SOURCES}
	${EF2_SHARED_SOURCES}
	)

set_target_properties(ef2_fgame PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	CXX_EXTENSIONS OFF
	C_STANDARD 11
	)

target_include_directories(ef2_fgame PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}/game"
	"${CMAKE_CURRENT_SOURCE_DIR}/shared"
	"${CMAKE_CURRENT_SOURCE_DIR}/exec"
	)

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
endif()
