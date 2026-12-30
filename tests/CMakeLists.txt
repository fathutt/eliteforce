#============================================================================
# Copyright (C) 2013 - 2018, OpenJK contributors
# Copyright (C) 2026, DF3 contributors
#
# This file is part of the DF3 / OpenJK source code.
#
# OpenJK is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License version 2 as
# published by the Free Software Foundation.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, see <http://www.gnu.org/licenses/>.
#============================================================================

# Make sure the user is not executing this script directly
if(NOT HAZARD_BUILD_ACTIVE)
	message(FATAL_ERROR "Use the top-level cmake script!")
endif(NOT HAZARD_BUILD_ACTIVE)

# Keep test executables out of the build root so tools/package/assemble.py
# never mistakes them for shipped binaries.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

# Reset directory-level warning and sanitiser flags inherited from the root
# CMakeLists so each unit test compiles and links with its exact contract.
set_directory_properties(PROPERTIES COMPILE_OPTIONS "" LINK_OPTIONS "")

find_package(Threads REQUIRED)

set(_df3_can_asan OFF)
set(_df3_can_tsan OFF)
if(NOT MSVC AND NOT WIN32)
	if(NOT DF3_ENABLE_TSAN AND NOT UseThreadSanitizer)
		set(_df3_can_asan ON)
	endif()
	if(NOT DF3_ENABLE_ASAN AND NOT DF3_ENABLE_UBSAN
	   AND NOT UseAddressSanitizer AND NOT UseUndefinedSanitizer)
		set(_df3_can_tsan ON)
	endif()
endif()

set(DF3_UNIT_TEST_TARGETS "")

# Helper: register a standalone C++ unit test target and its CTest entry.
# Modes:
#   ASAN       -O1 -g -UNDEBUG -Wall -Wextra -Werror + ASan/UBSan
#   ASAN_NOWERROR -O1 -g -UNDEBUG -Wall -Wextra + ASan/UBSan
#   ASAN_O2    -O2 -UNDEBUG -Wall -Werror + ASan/UBSan
#   TSAN       -O1 -g -UNDEBUG -Wall -Wextra -Werror + TSan
#   OPT        -O2 -UNDEBUG -Wall -Werror (no sanitiser)
#   OPT_EXTRA  -O2 -UNDEBUG -Wall -Wextra -Werror (no sanitiser)
#   PLAIN      -O1 -g -UNDEBUG -Wall -Wextra -Werror (no sanitiser)
function(df3_add_cxx_test name mode)
	cmake_parse_arguments(ARG "" "CXX_STD" "SOURCES;INCLUDES;DEFINES;LIBS;ARGS" ${ARGN})

	add_executable(${name} ${ARG_SOURCES})

	if(ARG_CXX_STD)
		set_target_properties(${name} PROPERTIES
			CXX_STANDARD ${ARG_CXX_STD}
			CXX_STANDARD_REQUIRED ON
			CXX_EXTENSIONS OFF)
	endif()

	if(NOT MSVC)
		if(mode STREQUAL "ASAN")
			target_compile_options(${name} PRIVATE -O1 -g -UNDEBUG -Wall -Wextra -Werror)
		elseif(mode STREQUAL "ASAN_NOWERROR")
			target_compile_options(${name} PRIVATE -O1 -g -UNDEBUG -Wall -Wextra)
		elseif(mode STREQUAL "ASAN_O2")
			target_compile_options(${name} PRIVATE -O2 -UNDEBUG -Wall -Werror)
		elseif(mode STREQUAL "TSAN")
			target_compile_options(${name} PRIVATE -O1 -g -UNDEBUG -Wall -Wextra -Werror)
		elseif(mode STREQUAL "OPT")
			target_compile_options(${name} PRIVATE -O2 -UNDEBUG -Wall -Werror)
		elseif(mode STREQUAL "OPT_EXTRA")
			target_compile_options(${name} PRIVATE -O2 -UNDEBUG -Wall -Wextra -Werror)
		elseif(mode STREQUAL "PLAIN")
			target_compile_options(${name} PRIVATE -O1 -g -UNDEBUG -Wall -Wextra -Werror)
		else()
			message(FATAL_ERROR "df3_add_cxx_test: unknown mode '${mode}'")
		endif()

		if(_df3_can_asan AND (mode STREQUAL "ASAN" OR mode STREQUAL "ASAN_NOWERROR"
		   OR mode STREQUAL "ASAN_O2"))
			target_compile_options(${name} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all)
			target_link_options(${name} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all)
		elseif(_df3_can_tsan AND mode STREQUAL "TSAN")
			target_compile_options(${name} PRIVATE -fsanitize=thread)
			target_link_options(${name} PRIVATE -fsanitize=thread)
		elseif(_df3_can_asan AND (DF3_ENABLE_ASAN OR DF3_ENABLE_UBSAN
		       OR UseAddressSanitizer OR UseUndefinedSanitizer))
			# In a sanitiser build (san), run the OPT/PLAIN/TSAN tests under
			# ASan/UBSan too so every unit test gets sanitiser coverage.
			target_compile_options(${name} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all)
			target_link_options(${name} PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=all)
		endif()
	else()
		target_compile_options(${name} PRIVATE /UNDEBUG)
	endif()

	if(ARG_INCLUDES)
		target_include_directories(${name} PRIVATE ${ARG_INCLUDES})
	endif()
	if(ARG_DEFINES)
		target_compile_definitions(${name} PRIVATE ${ARG_DEFINES})
	endif()
	if(ARG_LIBS)
		target_link_libraries(${name} PRIVATE ${ARG_LIBS})
	endif()

	add_test(NAME ${name} COMMAND $<TARGET_FILE:${name}> ${ARG_ARGS})
	list(APPEND DF3_UNIT_TEST_TARGETS ${name})
	set(DF3_UNIT_TEST_TARGETS "${DF3_UNIT_TEST_TARGETS}" PARENT_SCOPE)
endfunction()

# Third-party minizip objects compiled without our warning flags (for pk3_share_test).
add_library(df3_test_minizip OBJECT
	"${CMAKE_SOURCE_DIR}/third_party/minizip/unzip.c"
	"${CMAKE_SOURCE_DIR}/third_party/minizip/ioapi.c"
)
target_include_directories(df3_test_minizip PRIVATE
	"${CMAKE_SOURCE_DIR}/third_party/minizip/include"
	"${CMAKE_SOURCE_DIR}/third_party/minizip/include/minizip"
	${ZLIB_INCLUDE_DIR}
)
if(NOT MSVC)
	target_compile_options(df3_test_minizip PRIVATE -O1 -g -w)
endif()

# Third-party stb_vorbis compiled as C without -Werror (for snd_codec_test).
add_library(df3_test_stb_vorbis OBJECT
	"${CMAKE_SOURCE_DIR}/third_party/stb/stb_vorbis.c"
)
target_include_directories(df3_test_stb_vorbis PRIVATE "${CMAKE_SOURCE_DIR}/third_party")
if(NOT MSVC)
	target_compile_options(df3_test_stb_vorbis PRIVATE -O2 -w)
endif()

# ---------------------------------------------------------------------------
# All standalone C++ unit tests (previously compiled serially in local.sh)
# ---------------------------------------------------------------------------
df3_add_cxx_test(sky_projection_test     OPT          SOURCES sky_projection_test.cpp)
df3_add_cxx_test(sun_shadow_test         OPT          SOURCES sun_shadow_test.cpp)
df3_add_cxx_test(cluster_test            ASAN_O2      SOURCES cluster_test.cpp)

if(TARGET Vulkan::Headers)
	df3_add_cxx_test(rg_test ASAN_NOWERROR CXX_STD 20
		SOURCES
			render_graph_test.cpp
			"${CMAKE_SOURCE_DIR}/src/render/vulkan/rg_graph.cpp"
			"${CMAKE_SOURCE_DIR}/src/render/vulkan/rg_execute.cpp"
		INCLUDES
			"${CMAKE_SOURCE_DIR}/third_party/volk"
		LIBS Vulkan::Headers
	)
	df3_add_cxx_test(vk_device_pick_test ASAN_NOWERROR CXX_STD 20
		SOURCES
			vk_device_pick_test.cpp
		INCLUDES
			"${CMAKE_SOURCE_DIR}/third_party/volk"
		LIBS Vulkan::Headers
	)
	df3_add_cxx_test(vk_lut_test ASAN_NOWERROR CXX_STD 20
		SOURCES
			vk_lut_test.cpp
		INCLUDES
			"${CMAKE_SOURCE_DIR}/src"
	)
	df3_add_cxx_test(tr_thruster_mesh_test ASAN_NOWERROR CXX_STD 20
		SOURCES
			tr_thruster_mesh_test.cpp
		INCLUDES
			"${CMAKE_SOURCE_DIR}/src"
	)
	df3_add_cxx_test(vk_retire_queue_test ASAN_NOWERROR CXX_STD 20
		SOURCES
			vk_retire_queue_test.cpp
		INCLUDES
			"${CMAKE_SOURCE_DIR}/third_party/volk"
		LIBS Vulkan::Headers
	)
	df3_add_cxx_test(vk_hdr_analysis_test ASAN_NOWERROR CXX_STD 20
		SOURCES
			vk_hdr_analysis_test.cpp
		INCLUDES
			"${CMAKE_SOURCE_DIR}/src"
			"${CMAKE_SOURCE_DIR}/third_party/volk"
		LIBS Vulkan::Headers
	)
endif()

df3_add_cxx_test(vk_draw_state_test ASAN CXX_STD 20
	SOURCES
		vk_draw_state_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(vk_sampler_policy_test ASAN CXX_STD 20
	SOURCES
		vk_sampler_policy_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(vk_film_finish_test ASAN CXX_STD 20
	SOURCES
		vk_film_finish_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(tr_light_cookie_test ASAN CXX_STD 20
	SOURCES
		tr_light_cookie_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(tr_material_overlay_test ASAN CXX_STD 20
	SOURCES
		tr_material_overlay_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(tr_pbr_specialty_test ASAN CXX_STD 20
	SOURCES
		tr_pbr_specialty_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(surface_sprite_cards_test ASAN CXX_STD 20
	SOURCES
		surface_sprite_cards_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(vk_pipeline_key_test ASAN CXX_STD 20
	SOURCES
		vk_pipeline_key_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(reversed_z_test ASAN CXX_STD 20
	SOURCES
		reversed_z_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
)

df3_add_cxx_test(decal_pool_test ASAN CXX_STD 20
	SOURCES
		decal_pool_test.cpp
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
)

df3_add_cxx_test(shader_pak_test ASAN_NOWERROR CXX_STD 20
	SOURCES
		shader_pak_test.cpp
		"${CMAKE_SOURCE_DIR}/src/render/vulkan/vk_shader_pak.cpp"
)

df3_add_cxx_test(profile_test          OPT  SOURCES profile_test.cpp)
df3_add_cxx_test(wav_parse_test        ASAN CXX_STD 17 SOURCES wav_parse_test.cpp)
df3_add_cxx_test(snd_openal_test       ASAN CXX_STD 20
	SOURCES
		snd_openal_test.cpp
		"${CMAKE_SOURCE_DIR}/src/platform/openal/al_sound.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	LIBS OpenAL::OpenAL
	ARGS "--null"
)
add_test(NAME snd_openal_wave_pan_test
	COMMAND snd_openal_test "--wave-pan" "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME snd_openal_wave_music_test
	COMMAND snd_openal_test "--wave-music" "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME snd_openal_wave_efx_test
	COMMAND snd_openal_test "--wave-efx" "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME snd_openal_wave_dry_test
	COMMAND snd_openal_test "--wave-dry" "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME snd_openal_wave_raw_test
	COMMAND snd_openal_test "--wave-raw" "${CMAKE_CURRENT_BINARY_DIR}")
if(WIN32)
	add_custom_command(TARGET snd_openal_test POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"$<TARGET_FILE:OpenAL>" "$<TARGET_FILE_DIR:snd_openal_test>"
		COMMENT "OpenAL32.dll -> $<TARGET_FILE_DIR:snd_openal_test>")
endif()
df3_add_cxx_test(strip_ext_test        ASAN CXX_STD 17 SOURCES strip_ext_test.cpp)
df3_add_cxx_test(inside_quotes_test    ASAN CXX_STD 17 SOURCES inside_quotes_test.cpp)
df3_add_cxx_test(amb_parse_test        ASAN CXX_STD 17 SOURCES amb_parse_test.cpp)
df3_add_cxx_test(amb_sets_test         ASAN CXX_STD 17 SOURCES amb_sets_test.cpp)
df3_add_cxx_test(gpu_zones_test        ASAN CXX_STD 17 SOURCES gpu_zones_test.cpp)
df3_add_cxx_test(heightfield_test      ASAN CXX_STD 17 SOURCES heightfield_test.cpp)

df3_add_cxx_test(jobs_test ASAN CXX_STD 17
	SOURCES jobs_test.cpp "${CMAKE_SOURCE_DIR}/src/core/jobs.cpp"
	LIBS Threads::Threads
)
if(_df3_can_tsan)
	df3_add_cxx_test(jobs_test_tsan TSAN CXX_STD 17
		SOURCES jobs_test.cpp "${CMAKE_SOURCE_DIR}/src/core/jobs.cpp"
		LIBS Threads::Threads
	)
endif()

df3_add_cxx_test(decode_sink_test      ASAN CXX_STD 17 SOURCES decode_sink_test.cpp)
set(_rml_text_libs "")
set(_rml_text_defs "")
if(BuildRmlUi AND TARGET RmlUi::Core)
	list(APPEND _rml_text_libs RmlUi::Core)
	list(APPEND _rml_text_defs DF3_RMLUI RMLUI_STATIC_LIB)
endif()
df3_add_cxx_test(rml_text_test         ASAN CXX_STD 17
	SOURCES rml_text_test.cpp
	DEFINES ${_rml_text_defs}
	LIBS ${_rml_text_libs}
)
df3_add_cxx_test(vk_desc_pool_chain_test ASAN CXX_STD 20
	SOURCES vk_desc_pool_chain_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_CURRENT_BINARY_DIR}/vk_desc_pool_chain_tmp"
)
df3_add_cxx_test(save_rename_test      ASAN CXX_STD 17 SOURCES save_rename_test.cpp)
df3_add_cxx_test(terminate_handler_test ASAN CXX_STD 17 SOURCES terminate_handler_test.cpp)
df3_add_cxx_test(journal_tape_test     ASAN CXX_STD 17 SOURCES journal_tape_test.cpp)
df3_add_cxx_test(font_sdf_test         ASAN CXX_STD 17
	SOURCES font_sdf_test.cpp
	ARGS "${CMAKE_SOURCE_DIR}/assets/fonts"
)
df3_add_cxx_test(core_platform_test    ASAN CXX_STD 17
	SOURCES core_platform_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src/platform/sys"
	ARGS "${CMAKE_SOURCE_DIR}/packaging/windows/win_manifest.manifest"
)

df3_add_cxx_test(jpeg_handler_test ASAN CXX_STD 17
	SOURCES jpeg_handler_test.cpp
	INCLUDES ${JPEG_INCLUDE_DIR}
	LIBS ${JPEG_LIBRARIES}
)
df3_add_cxx_test(png_bounds_test ASAN CXX_STD 17
	SOURCES png_bounds_test.cpp
	INCLUDES ${PNG_INCLUDE_DIRS} ${ZLIB_INCLUDE_DIR}
	LIBS ${PNG_LIBRARIES} ${ZLIB_LIBRARIES}
)

df3_add_cxx_test(image_tga_test        ASAN CXX_STD 17
	SOURCES image_tga_test.cpp "${CMAKE_SOURCE_DIR}/src/render/vulkan/tr_image_tga_decode.cpp"
)
df3_add_cxx_test(image_header_test     ASAN CXX_STD 17
	SOURCES image_header_test.cpp "${CMAKE_SOURCE_DIR}/src/render/common/image_header.cpp"
)
# On WIN32 and APPLE, src/core/q_platform.h defines ARCH_STRING unconditionally;
# redefining it on the command line triggers MSVC warning/error C4005.
set(_df3_test_arch_def "")
if(NOT WIN32 AND NOT APPLE)
	set(_df3_test_arch_def "ARCH_STRING=\"${Architecture}\"")
endif()

df3_add_cxx_test(qstring_test          ASAN CXX_STD 17
	SOURCES qstring_test.cpp "${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	DEFINES ${_df3_test_arch_def}
)
df3_add_cxx_test(q_shared_parse_test   ASAN_NOWERROR CXX_STD 20
	SOURCES
		q_shared_parse_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/q_shared.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	DEFINES ${_df3_test_arch_def}
)
df3_add_cxx_test(zone_mem_test           ASAN_NOWERROR CXX_STD 20
	SOURCES
		zone_mem_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/z_memman_pc.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	DEFINES ${_df3_test_arch_def}
	LIBS Threads::Threads
)
if(_df3_can_tsan)
	df3_add_cxx_test(zone_mem_test_tsan  TSAN CXX_STD 20
		SOURCES
			zone_mem_test.cpp
			"${CMAKE_SOURCE_DIR}/src/core/z_memman_pc.cpp"
			"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
		INCLUDES "${CMAKE_SOURCE_DIR}/src"
		DEFINES ${_df3_test_arch_def}
		LIBS Threads::Threads
	)
	if(NOT MSVC)
		target_compile_options(zone_mem_test_tsan PRIVATE -Wno-error)
	endif()
endif()
df3_add_cxx_test(vec3_test             OPT_EXTRA CXX_STD 17 SOURCES vec3_test.cpp)
df3_add_cxx_test(campaign_test         ASAN CXX_STD 17
	SOURCES campaign_test.cpp "${CMAKE_SOURCE_DIR}/src/core/campaign.cpp"
)
df3_add_cxx_test(paths_test            ASAN CXX_STD 20
	SOURCES paths_test.cpp "${CMAKE_SOURCE_DIR}/src/core/df_paths.cpp"
	ARGS "${CMAKE_SOURCE_DIR}/games"
)
df3_add_cxx_test(game_desc_test        ASAN CXX_STD 20
	SOURCES
		game_desc_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/game_desc.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/campaign.cpp"
	ARGS "${CMAKE_SOURCE_DIR}/games"
)
df3_add_cxx_test(dfscript_code_test    ASAN CXX_STD 20
	SOURCES
		dfscript_code_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/dfscript_code.cpp"
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(dfscript_vm_test      ASAN CXX_STD 20
	SOURCES
		dfscript_vm_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/dfscript_code.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/script_vm.cpp"
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(text_def_test         ASAN CXX_STD 20
	SOURCES
		text_def_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/text_def.cpp"
	ARGS "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(rle_test              ASAN CXX_STD 17
	SOURCES rle_test.cpp "${CMAKE_SOURCE_DIR}/src/core/rle.cpp"
)
if(NOT WIN32)
	df3_add_cxx_test(migrate_test          ASAN CXX_STD 20
		SOURCES
			migrate_test.cpp
			"${CMAKE_SOURCE_DIR}/tools/migrate/bsp_level.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/ef2_model.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/patch_tess.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/migrate.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/image.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/material.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/model.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/gltf.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/game_def.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/ibi.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/text_def.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/dfscript_code.cpp"
			"${CMAKE_SOURCE_DIR}/tools/migrate/script_vm.cpp"
			"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
			"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
			"${CMAKE_SOURCE_DIR}/src/core/game_desc.cpp"
			"${CMAKE_SOURCE_DIR}/src/core/campaign.cpp"
			"${CMAKE_SOURCE_DIR}/src/core/text_def.cpp"
		INCLUDES
			"${CMAKE_SOURCE_DIR}"
			"${CMAKE_SOURCE_DIR}/src"
				${ZLIB_INCLUDE_DIR}
			${JPEG_INCLUDE_DIR}
		LIBS ${ZLIB_LIBRARIES} ${JPEG_LIBRARIES} df3_convert_lib
		ARGS "${CMAKE_CURRENT_BINARY_DIR}/migrate_test_tmp"
	)
endif()
df3_add_cxx_test(pk3_share_test        PLAIN CXX_STD 17
	SOURCES pk3_share_test.cpp $<TARGET_OBJECTS:df3_test_minizip>
	INCLUDES "${CMAKE_SOURCE_DIR}/third_party/minizip/include" ${ZLIB_INCLUDE_DIR}
	LIBS Threads::Threads ${ZLIB_LIBRARIES}
	ARGS "${CMAKE_CURRENT_BINARY_DIR}/pk3_share_test.pk3"
)
df3_add_cxx_test(snd_codec_test        OPT CXX_STD 20
	SOURCES
		snd_codec_test.cpp
		"${CMAKE_SOURCE_DIR}/src/audio/snd_codec.cpp"
		$<TARGET_OBJECTS:df3_test_stb_vorbis>
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/src/client"
		"${CMAKE_SOURCE_DIR}/third_party"
	DEFINES ${_df3_test_arch_def} DF3_ENGINE
	ARGS "${CMAKE_SOURCE_DIR}/tools/verify/fixtures"
)
df3_add_cxx_test(dfmusic_test          ASAN CXX_STD 20
	SOURCES
		dfmusic_test.cpp
		"${CMAKE_SOURCE_DIR}/src/audio/dfmusic.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		$<TARGET_OBJECTS:df3_test_stb_vorbis>
	INCLUDES
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/third_party"
	ARGS "${CMAKE_SOURCE_DIR}/tools/verify/fixtures/tone_stereo.ogg"
)
df3_add_cxx_test(dfw_test              ASAN CXX_STD 20
	SOURCES
		dfw_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfl.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(dfl_runtime_test      ASAN CXX_STD 20
	SOURCES
		dfl_runtime_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfl.cpp"
		"${CMAKE_SOURCE_DIR}/tools/bake/bake_core.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(dfm_test              ASAN CXX_STD 20
	SOURCES
		dfm_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfm.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfm_load.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(dfo_test              ASAN CXX_STD 20
	SOURCES
		dfo_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(dfo_anim_test         ASAN CXX_STD 20
	SOURCES
		dfo_anim_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(dfo_model_def_test    ASAN CXX_STD 20
	SOURCES
		dfo_model_def_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(hz_server_test        PLAIN CXX_STD 20
	SOURCES
		hz_server_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/cm_dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_math.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_color.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	DEFINES ${_df3_test_arch_def}
	LIBS hazard_server_host
)

df3_add_cxx_test(fgame_safeptr_test    PLAIN CXX_STD 20
	SOURCES
		fgame_safeptr_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/cm_dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_math.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_color.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/src/game/sim"
	DEFINES ${_df3_test_arch_def} HAZARD_SIM_MODULE HAZARD_SINGLEPLAYER=1
	LIBS hazard_server_host
)
if(NOT MSVC)
	target_compile_definitions(fgame_safeptr_test PRIVATE LINUX stricmp=strcasecmp strcmpi=strcasecmp strnicmp=strncasecmp _stricmp=strcasecmp _strnicmp=strncasecmp)
else()
	target_compile_definitions(fgame_safeptr_test PRIVATE MSVC_BUILD _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

df3_add_cxx_test(fgame_core_ub_test    PLAIN CXX_STD 20
	SOURCES
		fgame_core_ub_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/cm_dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_math.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_color.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/src/game/sim"
	DEFINES ${_df3_test_arch_def} HAZARD_SIM_MODULE HAZARD_SINGLEPLAYER=1
	LIBS hazard_server_host
)
if(NOT MSVC)
	target_compile_definitions(fgame_core_ub_test PRIVATE LINUX stricmp=strcasecmp strcmpi=strcasecmp strnicmp=strncasecmp _stricmp=strcasecmp _strnicmp=strncasecmp)
else()
	target_compile_definitions(fgame_core_ub_test PRIVATE MSVC_BUILD _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

df3_add_cxx_test(fgame_string_container_test    PLAIN CXX_STD 20
	SOURCES
		fgame_string_container_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/cm_dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_math.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_color.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/src/game/sim"
	DEFINES ${_df3_test_arch_def} HAZARD_SIM_MODULE HAZARD_SINGLEPLAYER=1
	LIBS hazard_server_host
)
if(NOT MSVC)
	target_compile_definitions(fgame_string_container_test PRIVATE LINUX stricmp=strcasecmp strcmpi=strcasecmp strnicmp=strncasecmp _stricmp=strcasecmp _strnicmp=strncasecmp)
else()
	target_compile_definitions(fgame_string_container_test PRIVATE MSVC_BUILD _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

df3_add_cxx_test(fgame_vm_archive_test    PLAIN CXX_STD 20
	SOURCES
		fgame_vm_archive_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/cm_dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_math.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_color.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/src/game/sim"
	DEFINES ${_df3_test_arch_def} HAZARD_SIM_MODULE HAZARD_SINGLEPLAYER=1
	LIBS hazard_server_host
)
if(NOT MSVC)
	target_compile_definitions(fgame_vm_archive_test PRIVATE LINUX stricmp=strcasecmp strcmpi=strcasecmp strnicmp=strncasecmp _stricmp=strcasecmp _strnicmp=strncasecmp)
else()
	target_compile_definitions(fgame_vm_archive_test PRIVATE MSVC_BUILD _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

df3_add_cxx_test(fgame_determinism_test    PLAIN CXX_STD 20
	SOURCES
		fgame_determinism_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/cm_dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_math.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_color.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/src/game/sim"
	DEFINES ${_df3_test_arch_def} HAZARD_SIM_MODULE HAZARD_SINGLEPLAYER=1
	LIBS hazard_server_host
)
if(NOT MSVC)
	target_compile_definitions(fgame_determinism_test PRIVATE LINUX stricmp=strcasecmp strcmpi=strcasecmp strnicmp=strncasecmp _stricmp=strcasecmp _strnicmp=strncasecmp)
else()
	target_compile_definitions(fgame_determinism_test PRIVATE MSVC_BUILD _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()
df3_add_cxx_test(ef1_icarus_test       ASAN CXX_STD 20
	SOURCES
		ef1_icarus_test.cpp
		"${CMAKE_SOURCE_DIR}/tools/migrate/ef1_icarus.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/ef1_entity_map.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(episodes_test         ASAN CXX_STD 20
	SOURCES
		episodes_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_SOURCE_DIR}/games"
)
df3_add_cxx_test(turbolift_test        ASAN CXX_STD 20
	SOURCES
		turbolift_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_SOURCE_DIR}/games"
)
df3_add_cxx_test(space_cin_test        ASAN CXX_STD 20
	SOURCES
		space_cin_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/space_cin.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(ef_stitch_test        ASAN CXX_STD 20
	SOURCES
		ef_stitch_test.cpp
		"${CMAKE_SOURCE_DIR}/tools/migrate/ef_stitch.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(dfo_runtime_test      ASAN CXX_STD 20
	SOURCES
		dfo_runtime_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_runtime.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/jobs.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	LIBS Threads::Threads
)
if(_df3_can_tsan)
	df3_add_cxx_test(dfo_runtime_test_tsan TSAN CXX_STD 20
		SOURCES
			dfo_runtime_test.cpp
			"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
			"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
			"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
			"${CMAKE_SOURCE_DIR}/src/asset/dfo_runtime.cpp"
			"${CMAKE_SOURCE_DIR}/src/core/jobs.cpp"
		INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
		LIBS Threads::Threads
	)
endif()
df3_add_cxx_test(dfo_vbo_pack_test     ASAN CXX_STD 20
	SOURCES
		dfo_vbo_pack_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(cl_options_test       ASAN_NOWERROR CXX_STD 20
	SOURCES
		cl_options_test.cpp
		"${CMAKE_SOURCE_DIR}/src/client/cl_options.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/core"
	DEFINES ${_df3_test_arch_def} DF3_ENGINE
)
df3_add_cxx_test(file_watcher_test     ASAN CXX_STD 20
	SOURCES
		file_watcher_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/file_watcher.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
	LIBS efsw Threads::Threads
	ARGS "${CMAKE_CURRENT_BINARY_DIR}/file_watcher_tmp"
)
df3_add_cxx_test(dfnav_test            ASAN CXX_STD 20
	SOURCES
		dfnav_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
	LIBS detour recast
)
set(_ktx2_includes "${CMAKE_SOURCE_DIR}")
set(_ktx2_libs "")
set(_ktx2_defs "")
if(DF3_HAVE_ZSTD)
	list(APPEND _ktx2_includes ${DF3_ZSTD_INCLUDE_DIR})
	list(APPEND _ktx2_libs ${DF3_ZSTD_LIBRARY})
	list(APPEND _ktx2_defs DF3_HAVE_ZSTD=1)
endif()
df3_add_cxx_test(ktx2_test             ASAN CXX_STD 20
	SOURCES
		ktx2_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/ktx2.cpp"
	INCLUDES ${_ktx2_includes}
	DEFINES ${_ktx2_defs}
	LIBS ${_ktx2_libs}
)
df3_add_cxx_test(nav_build_test        ASAN CXX_STD 20
	SOURCES
		nav_build_test.cpp
		"${CMAKE_SOURCE_DIR}/tools/convert/nav_build.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
	LIBS detour recast
)

set(_hub02_libs detour recast)
set(_hub02_defs "")
if(BuildBake)
	list(APPEND _hub02_libs df3_bake_lib)
	list(APPEND _hub02_defs HUB02_HAVE_BAKE=1)
endif()
df3_add_cxx_test(hub02_layout_test     ASAN CXX_STD 20
	SOURCES
		hub02_layout_test.cpp
		"${CMAKE_SOURCE_DIR}/tools/convert/nav_build.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
	DEFINES ${_hub02_defs}
	LIBS ${_hub02_libs}
	ARGS "${CMAKE_SOURCE_DIR}"
)
set(_hot_reload_libs "")
set(_hot_reload_defs "")
if(BuildRmlUi AND TARGET RmlUi::Core)
	list(APPEND _hot_reload_libs RmlUi::Core)
	list(APPEND _hot_reload_defs DF3_RMLUI RMLUI_STATIC_LIB)
endif()
df3_add_cxx_test(hot_reload_test       ASAN CXX_STD 20
	SOURCES
		hot_reload_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfm.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfm_load.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfl.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	DEFINES ${_hot_reload_defs}
	LIBS ${_hot_reload_libs}
	ARGS "${CMAKE_CURRENT_BINARY_DIR}/hot_reload_tmp"
)
if(BuildConvert)
	df3_add_cxx_test(patch_tess_test       ASAN CXX_STD 20
		SOURCES
			patch_tess_test.cpp
			"${CMAKE_SOURCE_DIR}/tools/migrate/patch_tess.cpp"
		INCLUDES "${CMAKE_SOURCE_DIR}"
		LIBS df3_convert_lib
		ARGS "${CMAKE_CURRENT_BINARY_DIR}/patch_tess_tmp"
	)
	df3_add_cxx_test(convert_test          ASAN CXX_STD 20
		SOURCES convert_test.cpp
		INCLUDES "${CMAKE_SOURCE_DIR}"
		LIBS df3_convert_lib
		ARGS "${CMAKE_CURRENT_BINARY_DIR}/convert_test_tmp"
	)
	df3_add_cxx_test(model_convert_test    ASAN CXX_STD 20
		SOURCES model_convert_test.cpp
		INCLUDES "${CMAKE_SOURCE_DIR}"
		LIBS df3_convert_lib
	)
	df3_add_cxx_test(texture_compile_test  ASAN CXX_STD 20
		SOURCES texture_compile_test.cpp
		INCLUDES "${CMAKE_SOURCE_DIR}"
		LIBS df3_convert_lib
		ARGS "${CMAKE_CURRENT_BINARY_DIR}/texture_compile_tmp"
	)
	df3_add_cxx_test(dfo_humanoid_rig_test ASAN CXX_STD 20
		SOURCES
			dfo_humanoid_rig_test.cpp
			"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
			"${CMAKE_SOURCE_DIR}/src/asset/dfo_runtime.cpp"
		INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
		LIBS df3_convert_lib
		ARGS "${CMAKE_SOURCE_DIR}/data/shared/model/players/df3_humanoid/model.dfo"
	)
	df3_add_cxx_test(dfo_morph_test        ASAN CXX_STD 20
		SOURCES
			dfo_morph_test.cpp
			"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
			"${CMAKE_SOURCE_DIR}/src/asset/dfo_runtime.cpp"
		INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
		LIBS df3_convert_lib
	)
	df3_add_cxx_test(cm_dfw_test           ASAN_NOWERROR CXX_STD 20
		SOURCES
			cm_dfw_test.cpp
			"${CMAKE_SOURCE_DIR}/src/core/cm_dfw.cpp"
		INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/core"
		DEFINES ${_df3_test_arch_def} DF3_ENGINE
		LIBS df3_convert_lib
	)
endif()
if(BuildBake)
	df3_add_cxx_test(bake_test             ASAN CXX_STD 20
		SOURCES bake_test.cpp
		INCLUDES "${CMAKE_SOURCE_DIR}"
		LIBS df3_bake_lib
	)
endif()


df3_add_cxx_test(dfw_vbo_pack_test     ASAN CXX_STD 20
	SOURCES
		dfw_vbo_pack_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(dfw_instancing_test   ASAN CXX_STD 20
	SOURCES
		dfw_instancing_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(liquid_waves_test     ASAN CXX_STD 20
	SOURCES
		liquid_waves_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(flare_math_test       ASAN CXX_STD 20
	SOURCES
		flare_math_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(dissolve_test         ASAN CXX_STD 20
	SOURCES
		dissolve_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(char_shadows_test     ASAN CXX_STD 20
	SOURCES
		char_shadows_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(underwater_test       ASAN CXX_STD 20
	SOURCES
		underwater_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfm.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(motion_blur_test      ASAN CXX_STD 20
	SOURCES
		motion_blur_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(smaa_lut_test         ASAN CXX_STD 20
	SOURCES
		smaa_lut_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(godrays_test          ASAN CXX_STD 20
	SOURCES
		godrays_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(sky_horizon_test      ASAN CXX_STD 20
	SOURCES
		sky_horizon_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(dffx_core_test        ASAN CXX_STD 20
	SOURCES
		dffx_core_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	LIBS dffx
)

df3_add_cxx_test(dffx_parser_test      ASAN CXX_STD 20
	SOURCES
		dffx_parser_test.cpp
		"${CMAKE_SOURCE_DIR}/tools/migrate/efx_convert.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	LIBS dffx
)

df3_add_cxx_test(dffx_pool_test        ASAN CXX_STD 20
	SOURCES
		dffx_pool_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	LIBS dffx
)

df3_add_cxx_test(dffx_tiki_migrate_test ASAN CXX_STD 20
	SOURCES
		dffx_tiki_migrate_test.cpp
		"${CMAKE_SOURCE_DIR}/tools/migrate/tiki_fx_convert.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/efx_convert.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	LIBS dffx
)

df3_add_cxx_test(fx_batch_test         ASAN CXX_STD 20
	SOURCES
		fx_batch_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)


df3_add_cxx_test(weather_roof_test     ASAN CXX_STD 20
	SOURCES
		weather_roof_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(cinematic_skip_test   ASAN CXX_STD 20
	SOURCES
		cinematic_skip_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)


# AUD-08: Format fuzzers (.dfw, .dfo, .dfm, .dfl, .dfscript) driven over
# seed corpora + deterministic mutations under ASan/UBSan.
df3_add_cxx_test(fuzz_dfw_test         ASAN CXX_STD 20
	SOURCES
		fuzz/fuzz_driver.cpp
		fuzz/fuzz_dfw.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/dfw" 256
)
df3_add_cxx_test(fuzz_dfo_test         ASAN CXX_STD 20
	SOURCES
		fuzz/fuzz_driver.cpp
		fuzz/fuzz_dfo.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/dfo" 256
)
df3_add_cxx_test(fuzz_dfm_test         ASAN CXX_STD 20
	SOURCES
		fuzz/fuzz_driver.cpp
		fuzz/fuzz_dfm.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfm.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfm_load.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/dfm" 256
)
df3_add_cxx_test(fuzz_dfl_test         ASAN CXX_STD 20
	SOURCES
		fuzz/fuzz_driver.cpp
		fuzz/fuzz_dfl.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfl.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/dfl" 256
)
df3_add_cxx_test(fuzz_dfscript_test    ASAN CXX_STD 20
	SOURCES
		fuzz/fuzz_driver.cpp
		fuzz/fuzz_dfscript.cpp
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/dfscript_code.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/dfscript" 256
)

df3_add_cxx_test(physics_world_test    ASAN CXX_STD 20
	SOURCES
		physics_world_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	LIBS hz_physics
)
df3_add_cxx_test(physics_colmesh_test  ASAN CXX_STD 20
	SOURCES
		physics_colmesh_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	LIBS hz_physics
)
df3_add_cxx_test(physics_debris_test   ASAN CXX_STD 20
	SOURCES
		physics_debris_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	LIBS hz_physics
)
df3_add_cxx_test(dfo_spring_test       ASAN CXX_STD 20
	SOURCES
		dfo_spring_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(physics_ragdoll_test  ASAN CXX_STD 20
	SOURCES
		physics_ragdoll_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	LIBS hz_physics
)
df3_add_cxx_test(physics_unified_test  ASAN CXX_STD 20
	SOURCES
		physics_unified_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	LIBS hz_physics
)
df3_add_cxx_test(dfls_test             ASAN CXX_STD 20
	SOURCES
		dfls_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfls.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(dfo_facial_test       ASAN CXX_STD 20
	SOURCES
		dfo_facial_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_runtime.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(dfo_anim_blend_test   ASAN CXX_STD 20
	SOURCES
		dfo_anim_blend_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/server/hz_anim_runtime.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(cg_camera_test        ASAN CXX_STD 20
	SOURCES
		cg_camera_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cam_spline.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cg_camera.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/recastnavigation/Detour/Include"
	DEFINES ${_df3_test_arch_def}
)

df3_add_cxx_test(cin_shot_solver_test  ASAN CXX_STD 20
	SOURCES
		cin_shot_solver_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cam_spline.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/game"
)

df3_add_cxx_test(gameplay_cam_test     ASAN CXX_STD 20
	SOURCES
		gameplay_cam_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src/game"
)

df3_add_cxx_test(utf8_encode_test      ASAN CXX_STD 20
	SOURCES
		utf8_encode_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
	DEFINES ${_df3_test_arch_def}
)
df3_add_cxx_test(cl_binds_test         ASAN_NOWERROR CXX_STD 20
	SOURCES
		cl_binds_test.cpp
		"${CMAKE_SOURCE_DIR}/src/client/cl_binds.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/q_string.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/core"
	DEFINES ${_df3_test_arch_def} DF3_ENGINE
)

df3_add_cxx_test(backdrop_blur_test    ASAN CXX_STD 20
	SOURCES backdrop_blur_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(hud_overlay_test      ASAN CXX_STD 20
	SOURCES hud_overlay_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)


df3_add_cxx_test(weapon_wheel_test     ASAN CXX_STD 20
	SOURCES weapon_wheel_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)

df3_add_cxx_test(dfmap_test            ASAN CXX_STD 20
	SOURCES
		dfmap_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/tools/convert/floorplan_build.cpp"
		"${CMAKE_SOURCE_DIR}/tools/convert/nav_build.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
	LIBS detour recast
)

df3_add_cxx_test(level_map_test        ASAN CXX_STD 20
	SOURCES level_map_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)

# BLD-01 + BENCH-02: Verify stack-protector abort, _FORTIFY_SOURCE (Release), and -ffile-prefix-map.
# Deliberately built without per-test ASAN so Release proves __stack_chk_fail directly.
df3_add_cxx_test(hardening_test        OPT_EXTRA CXX_STD 20
	SOURCES
		hardening_test.cpp
)
if(NOT MSVC)
	target_compile_options(hardening_test PRIVATE ${DF3_PREFIX_MAP_OPTIONS} ${DF3_HARDENING_COMPILE_OPTIONS})
	target_link_options(hardening_test PRIVATE ${DF3_HARDENING_LINK_OPTIONS})
endif()

# VFS-01 + VFS-02: 4096-aligned ZipPack (mmap + memory-backed + concurrent df3Jobs).
df3_add_cxx_test(zip_pack_test         ASAN CXX_STD 20
	SOURCES
		zip_pack_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/zip_pack.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/jobs.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" ${ZLIB_INCLUDE_DIR}
	LIBS ${ZLIB_LIBRARIES} Threads::Threads
)

# LOAD-08: Background next-map preload cache and nextmap parser.
df3_add_cxx_test(preload_cache_test    ASAN CXX_STD 20
	SOURCES
		preload_cache_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}"
)

# FRC-10 / FRC-11: RPG XP economy, force floor, in_combat gate, skill nodes, perks, NG+.

# PRF-01: anti-aliasing sample budget guard (prevent 32x SSAA+MSAA stack).
df3_add_cxx_test(aa_budget_test        ASAN CXX_STD 20
	SOURCES
		aa_budget_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(upscale_test          ASAN CXX_STD 20
	SOURCES
		upscale_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(sky_orbital_test      ASAN CXX_STD 20
	SOURCES
		sky_orbital_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(vk_vram_budget_test   ASAN CXX_STD 20
	SOURCES
		vk_vram_budget_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(save_migration_test   ASAN CXX_STD 20
	SOURCES
		save_migration_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(cin_timeline_test     ASAN CXX_STD 20
	SOURCES
		cin_timeline_test.cpp
		"${CMAKE_SOURCE_DIR}/src/asset/cin_timeline.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(frame_inspector_test  ASAN CXX_STD 20
	SOURCES
		frame_inspector_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(cin_storyboard_test   ASAN CXX_STD 20
	SOURCES
		cin_storyboard_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(dffx_profile_test     ASAN CXX_STD 20
	SOURCES
		dffx_profile_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/dffx/dffx_parser.cpp"
		"${CMAKE_SOURCE_DIR}/src/dffx/dffx_registry.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(cg_diegetic_test      ASAN CXX_STD 20
	SOURCES
		cg_diegetic_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(tr_air_particles_test ASAN CXX_STD 20
	SOURCES
		tr_air_particles_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(gtao_bent_normal_test ASAN CXX_STD 20
	SOURCES
		gtao_bent_normal_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(weapon_overheat_test  ASAN CXX_STD 20
	SOURCES
		weapon_overheat_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/sim/weapon_overheat.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/phaser_modes.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(borg_adapt_test       ASAN CXX_STD 20
	SOURCES
		borg_adapt_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/sim/borg_adapt.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/borg_alcove.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(zerog_eps_trans_test  ASAN CXX_STD 20
	SOURCES
		zerog_eps_trans_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/sim/zerog_system.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/hull_breach.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/eps_grid.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/ship_deck_graph.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/dmg_cascade.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/transporter_enhancer.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(squad_cloak_prog_test ASAN CXX_STD 20
	SOURCES
		squad_cloak_prog_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/sim/squad_command.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/cloak_system.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/progression_system.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/hub_schedule.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/hub_dialogue.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/holodeck_sim.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(dmg_cascade_test      ASAN CXX_STD 20
	SOURCES
		dmg_cascade_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/sim/dmg_cascade.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(ui_squad_hud_test     ASAN CXX_STD 20
	SOURCES
		ui_squad_hud_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	DEFINES ${_df3_test_arch_def}
)
df3_add_cxx_test(wave1_acceptance_test ASAN CXX_STD 20
	SOURCES
		wave1_acceptance_test.cpp
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/ef1_icarus.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/ef1_entity_map.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/ef_stitch.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfmap.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/tools/convert/nav_build.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/tiki_fx_convert.cpp"
		"${CMAKE_SOURCE_DIR}/tools/migrate/efx_convert.cpp"
	INCLUDES
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/third_party/recastnavigation/Detour/Include"
	LIBS detour recast dffx
	ARGS "${CMAKE_SOURCE_DIR}"
)
set(_hz_wave2a_sim_srcs
	"${CMAKE_SOURCE_DIR}/src/game/sim/ship_deck_graph.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/combat_hit_pipeline.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/focus_interactable.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/ai_unified.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/actor_acting.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/campaign_mechanics.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/hub_schedule.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/transporter_enhancer.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/borg_adapt.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/borg_alcove.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/squad_command.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/progression_system.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/cloak_system.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/dmg_cascade.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/zerog_system.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/hull_breach.cpp"
	"${CMAKE_SOURCE_DIR}/src/game/sim/eps_grid.cpp"
)
df3_add_cxx_test(arch02_pillars_test   ASAN CXX_STD 20
	SOURCES
		arch02_pillars_test.cpp
		${_hz_wave2a_sim_srcs}
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(ai02_unified_test     ASAN CXX_STD 20
	SOURCES
		ai02_unified_test.cpp
		${_hz_wave2a_sim_srcs}
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(zerog02_wallwalk_test ASAN CXX_STD 20
	SOURCES
		zerog02_wallwalk_test.cpp
		${_hz_wave2a_sim_srcs}
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cam_spline.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cg_camera.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/recastnavigation/Detour/Include"
	DEFINES ${_df3_test_arch_def}
)
df3_add_cxx_test(act01_acting_ik_test  ASAN CXX_STD 20
	SOURCES
		act01_acting_ik_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/sim/actor_acting.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_df3.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_anim.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfo_model_def.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/server/hz_anim_runtime.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(wave2b_camp_env_cam_test ASAN CXX_STD 20
	SOURCES
		wave2b_camp_env_cam_test.cpp
		${_hz_wave2a_sim_srcs}
		"${CMAKE_SOURCE_DIR}/src/core/ef_campaign_config.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/dfscript.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cam_spline.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cg_camera.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/recastnavigation/Detour/Include"
	DEFINES ${_df3_test_arch_def}
	ARGS "${CMAKE_SOURCE_DIR}"
)
df3_add_cxx_test(wave_a_audit_fixes_test ASAN CXX_STD 20
	SOURCES
		wave_a_audit_fixes_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cam_spline.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cg_camera.cpp"
		"${CMAKE_SOURCE_DIR}/src/server/hz_world_col.cpp"
		"${CMAKE_SOURCE_DIR}/src/core/cm_dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfw.cpp"
		"${CMAKE_SOURCE_DIR}/src/asset/dfnav.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/recastnavigation/Detour/Include"
	LIBS dffx detour
	DEFINES ${_df3_test_arch_def}
)
df3_add_cxx_test(anim04_fba_test       ASAN CXX_STD 20
	SOURCES
		anim04_fba_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(mov01_movement_test   ASAN CXX_STD 20
	SOURCES
		mov01_movement_test.cpp
		${_hz_wave2a_sim_srcs}
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cam_spline.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/cgame/cg_camera.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/recastnavigation/Detour/Include"
	DEFINES ${_df3_test_arch_def}
)
df3_add_cxx_test(comb01_tactical_combat_test ASAN CXX_STD 20
	SOURCES
		comb01_tactical_combat_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/sim/weapon_overheat.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/combat_hit_pipeline.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/borg_adapt.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/borg_alcove.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/cloak_system.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/ai_unified.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/dmg_cascade.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/ship_deck_graph.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/eps_grid.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/hull_breach.cpp"
		"${CMAKE_SOURCE_DIR}/src/game/sim/zerog_system.cpp"
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src/game/sim"
)
df3_add_cxx_test(int01_ship_interact_test ASAN CXX_STD 20
	SOURCES
		int01_ship_interact_test.cpp
		${_hz_wave2a_sim_srcs}
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(tact01_gadgets_combos_test ASAN CXX_STD 20
	SOURCES
		tact01_gadgets_combos_test.cpp
		${_hz_wave2a_sim_srcs}
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/game/sim"
)
df3_add_cxx_test(sim01_reality_wiring_test ASAN CXX_STD 20
	SOURCES
		sim01_reality_wiring_test.cpp
		"${CMAKE_SOURCE_DIR}/src/game/sim/weapon_overheat.cpp"
		${_hz_wave2a_sim_srcs}
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/game/sim"
)
df3_add_cxx_test(ux01_visual_controls_test ASAN CXX_STD 20
	SOURCES
		ux01_visual_controls_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
)
df3_add_cxx_test(arch04_perf_layering_test ASAN CXX_STD 20
	SOURCES
		arch04_perf_layering_test.cpp
	INCLUDES "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src"
	ARGS "${CMAKE_SOURCE_DIR}"
)

add_custom_target(df3_unit_tests DEPENDS ${DF3_UNIT_TEST_TARGETS})
