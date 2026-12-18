# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# This file is part of DF3.
#
# DF3 is free software; you can redistribute it and/or modify it under the terms
# of the GNU General Public License version 2 as published by the Free Software
# Foundation.
# ===========================================================================

# CIN-07: VP9 + WebM decoding stack (DF-Shared-AV-Spec section 1).
# libvpx v1.14.1 (BSD-3-Clause, VP9 profile 0 decoder only, x86_64 SIMD)
# + nestegg (ISC, streaming WebM/EBML demuxer). Audio uses bundled stb_vorbis.
# AV1/dav1d is intentionally not built (codec slot reserved in video_source.h).

set(DF3_LIBVPX_TAG "v1.14.1" CACHE STRING "libvpx release tag to build against")
set(DF3_NESTEGG_COMMIT "767aab25013acefbdcc6d68a2a7a2c9081303e3f" CACHE STRING "nestegg commit")

if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The VP9 decoder is configured for x86_64 only "
        "(third_party/libvpx_config); this target is ${CMAKE_SYSTEM_PROCESSOR}.")
endif()

find_program(DF3_NASM NAMES nasm)
if(NOT DF3_NASM AND WIN32)
    include(FetchContent)
    FetchContent_Declare(nasm_win64
        URL https://www.nasm.us/pub/nasm/releasebuilds/2.16.03/win64/nasm-2.16.03-win64.zip
        URL_HASH SHA256=3ee4782247bcb874378d02f7eab4e294a84d3d15f3f6ee2de2f47a46aa7226e6
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(nasm_win64)
    set(DF3_NASM "${nasm_win64_SOURCE_DIR}/nasm.exe" CACHE FILEPATH "" FORCE)
endif()
if(NOT DF3_NASM)
    message(FATAL_ERROR "nasm not found; the VP9 decoder SIMD requires it (apt install nasm).")
endif()
set(CMAKE_ASM_NASM_COMPILER "${DF3_NASM}")
if(WIN32)
    set(CMAKE_ASM_NASM_OBJECT_FORMAT win64)
endif()
enable_language(ASM_NASM)
message(STATUS "nasm (libvpx): ${DF3_NASM}")

include(FetchContent)
FetchContent_Declare(libvpx
    GIT_REPOSITORY https://github.com/webmproject/libvpx.git
    GIT_TAG ${DF3_LIBVPX_TAG}
    GIT_SHALLOW TRUE
    GIT_PROGRESS FALSE
    BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/libvpx-build"
    SOURCE_SUBDIR df3-no-cmake)
FetchContent_Declare(nestegg
    GIT_REPOSITORY https://github.com/mozilla/nestegg.git
    GIT_TAG ${DF3_NESTEGG_COMMIT}
    GIT_PROGRESS FALSE
    BINARY_DIR "${CMAKE_BINARY_DIR}/_deps/nestegg-build"
    SOURCE_SUBDIR df3-no-cmake)
FetchContent_MakeAvailable(libvpx nestegg)

if(NOT EXISTS "${libvpx_SOURCE_DIR}/vpx/vpx_decoder.h" OR NOT EXISTS "${nestegg_SOURCE_DIR}/src/nestegg.c")
    message(FATAL_ERROR "libvpx or nestegg missing in FETCHCONTENT_BASE_DIR; "
        "configure once with -DFETCHCONTENT_FULLY_DISCONNECTED=OFF.")
endif()

set(DF3_LIBVPX_CONFIG "${CMAKE_SOURCE_DIR}/third_party/libvpx_config/x86_64")
include("${DF3_LIBVPX_CONFIG}/sources.cmake")
list(TRANSFORM DF1_LIBVPX_C_SOURCES PREPEND "${libvpx_SOURCE_DIR}/")
list(TRANSFORM DF1_LIBVPX_ASM_SOURCES PREPEND "${libvpx_SOURCE_DIR}/")
set_source_files_properties(${DF1_LIBVPX_ASM_SOURCES} PROPERTIES LANGUAGE ASM_NASM)

get_directory_property(DF3_VPX_SAVED_COMPILE_OPTIONS COMPILE_OPTIONS)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "")

add_library(df3_video_deps STATIC
    ${DF1_LIBVPX_C_SOURCES}
    "${DF3_LIBVPX_CONFIG}/vpx_config.c"
    ${DF1_LIBVPX_ASM_SOURCES}
    "${nestegg_SOURCE_DIR}/src/nestegg.c")
set_target_properties(df3_video_deps PROPERTIES
    C_STANDARD 99
    C_EXTENSIONS ON
    POSITION_INDEPENDENT_CODE ON)
target_include_directories(df3_video_deps PRIVATE "${DF3_LIBVPX_CONFIG}" "${libvpx_SOURCE_DIR}")
target_include_directories(df3_video_deps SYSTEM PUBLIC
    "${libvpx_SOURCE_DIR}" "${nestegg_SOURCE_DIR}/include")
target_compile_options(df3_video_deps PRIVATE
    "$<$<COMPILE_LANGUAGE:ASM_NASM>:-I${DF3_LIBVPX_CONFIG}/>"
    "$<$<COMPILE_LANGUAGE:ASM_NASM>:-I${libvpx_SOURCE_DIR}/>")

if(MSVC)
    target_compile_options(df3_video_deps PRIVATE $<$<COMPILE_LANGUAGE:C>:/w> $<$<COMPILE_LANGUAGE:C>:/MP>)
    target_compile_definitions(df3_video_deps PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(df3_video_deps PRIVATE $<$<COMPILE_LANGUAGE:C>:-w>)
    foreach(src ${DF1_LIBVPX_C_SOURCES})
        if(src MATCHES "_sse2\\.c$")
            set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "-msse2")
        elseif(src MATCHES "_ssse3\\.c$")
            set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "-mssse3")
        elseif(src MATCHES "_sse4\\.c$")
            set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "-msse4.1")
        elseif(src MATCHES "_avx\\.c$")
            set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "-mavx")
        elseif(src MATCHES "_avx2\\.c$")
            set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "-mavx2")
        elseif(src MATCHES "_avx512\\.c$")
            set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS
                "-mavx512f;-mavx512cd;-mavx512bw;-mavx512dq;-mavx512vl")
        endif()
    endforeach()
endif()
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(df3_video_deps PUBLIC Threads::Threads)
endif()

set_directory_properties(PROPERTIES COMPILE_OPTIONS "${DF3_VPX_SAVED_COMPILE_OPTIONS}")
