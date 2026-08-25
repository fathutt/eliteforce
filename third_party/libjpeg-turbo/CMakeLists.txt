#============================================================================
# Copyright (C) 2026 JKX contributors
#
# This file is part of JKX.
#
# JKX is free software; you can redistribute it and/or modify it under the terms
# of the GNU General Public License version 2 as published by the Free Software
# Foundation.
#============================================================================

# libjpeg-turbo 2.1.5, in place of the Independent JPEG Group's jpeg-9a.
#
# WHY IT MATTERS HERE. This library reads texture data that did not come from
# us - every JPEG in a retail pk3, and every JPEG in any mod anybody installs -
# and the copy it replaces is dated 19 January 2014. Twelve years of fixes to a
# decoder in that position is not a comfort upgrade.
#
# It is also the copy the Windows build a player launches is actually made of.
# On Linux the system library is found instead, which is why the age of ours
# went unnoticed for so long; see the internallibs stage in tools/ci/local.sh.
#
# NO SIMD, DELIBERATELY. libjpeg-turbo's speed comes from hand-written assembly
# that needs NASM at build time - on the cross-build for Windows as well as
# here - and adding a build tool to get a faster map load is a separate decision
# from replacing a decoder that is twelve years behind. jsimd_none.c is the
# portable fallback the upstream build itself uses when WITH_SIMD is off, and it
# is a supported configuration rather than a hack. Turning it on later is one
# subdirectory and a tool dependency.
#
# The source is the pristine 2.1.5 tarball. The three generated headers are
# generated HERE, from upstream's own templates, so what is switched on is
# visible in this file rather than baked into a checked-in header nobody reads.
#
# Licence: the IJG licence plus a three-clause BSD licence plus the zlib
# licence, all three compatible with GPLv2. See LICENSE.md beside this file.

include_directories(${CMAKE_CURRENT_SOURCE_DIR})
include_directories(${CMAKE_CURRENT_BINARY_DIR})

if(MSVC)
	add_definitions(-D_CRT_SECURE_NO_WARNINGS)
endif()

# THE KNOBS, AND WHAT EACH ONE COSTS.
#
# JPEG_LIB_VERSION 62 is upstream's own default - the libjpeg v6b API, which is
# what everything in the world links against. The copy this replaces was the v9
# API; nothing in tr_image_jpg.cpp uses anything that is not in v6b, checked
# call by call.
set(JPEG_LIB_VERSION 62)
set(VERSION 2.1.5)
set(LIBJPEG_TURBO_VERSION_NUMBER 2001005)
set(BUILD "jkx")
set(CMAKE_PROJECT_NAME "libjpeg-turbo")

# 8-bit samples. 12 is legal in the standard and is a different library: it
# changes the size of every sample everywhere and nothing we read uses it.
set(BITS_IN_JSAMPLE 8)

# In-memory sources, which is not optional for us: tr_image_jpg.cpp calls
# jpeg_mem_src, because the engine hands the decoder a buffer out of a pk3 and
# there is no file to point at.
set(MEM_SRCDST_SUPPORTED 1)

# Arithmetic coding, encoder and decoder, matching upstream's defaults. Retail
# files are Huffman; this is here so that a file that is not does not become a
# failure to load.
set(C_ARITH_CODING_SUPPORTED 1)
set(D_ARITH_CODING_SUPPORTED 1)

# Off, and jsimd_none.c below is the consequence.
unset(WITH_SIMD)
unset(RIGHT_SHIFT_IS_UNSIGNED)

if(MSVC)
	set(INLINE "__forceinline")
	set(THREAD_LOCAL "__declspec(thread)")
else()
	set(INLINE "inline __attribute__((always_inline))")
	set(THREAD_LOCAL "__thread")
	# jdhuff.c takes a faster path when this is present, and every compiler we
	# build with has it. Asked rather than assumed, because the header it lands
	# in is the one that would silently take the slow path.
	include(CheckCSourceCompiles)
	check_c_source_compiles(
		"int main(void) { return __builtin_ctzl(1); }" HAVE_BUILTIN_CTZL)
endif()

# sizeof(size_t) in BYTES, which is what jconfigint.h calls SIZEOF_SIZE_T and
# then compares against 8 and 4. Not bits - a first version doubled it and the
# generated header would have claimed sixty-four byte pointers.
set(SIZE_T ${CMAKE_SIZEOF_VOID_P})

configure_file(jconfig.h.in    ${CMAKE_CURRENT_BINARY_DIR}/jconfig.h)
configure_file(jconfigint.h.in ${CMAKE_CURRENT_BINARY_DIR}/jconfigint.h)
configure_file(jversion.h.in   ${CMAKE_CURRENT_BINARY_DIR}/jversion.h)

# The static library. The list is upstream's JPEG_SOURCES, plus the three
# arithmetic-coding files the options above ask for, plus the portable stand-in
# for the assembly.
add_library(bundled_libjpeg STATIC
	jcapimin.c jcapistd.c jccoefct.c jccolor.c jcdctmgr.c jchuff.c
	jcicc.c jcinit.c jcmainct.c jcmarker.c jcmaster.c jcomapi.c jcparam.c
	jcphuff.c jcprepct.c jcsample.c jctrans.c jdapimin.c jdapistd.c jdatadst.c
	jdatasrc.c jdcoefct.c jdcolor.c jddctmgr.c jdhuff.c jdicc.c jdinput.c
	jdmainct.c jdmarker.c jdmaster.c jdmerge.c jdphuff.c jdpostct.c jdsample.c
	jdtrans.c jerror.c jfdctflt.c jfdctfst.c jfdctint.c jidctflt.c jidctfst.c
	jidctint.c jidctred.c jquant1.c jquant2.c jutils.c jmemmgr.c jmemnobs.c
	jaricom.c jcarith.c jdarith.c
	jsimd_none.c)

# The public headers are the three the rest of the tree includes, and jconfig.h
# is generated, so a consumer needs both directories.
set(JPEG_LIBRARIES bundled_libjpeg PARENT_SCOPE)
set(JPEG_INCLUDE_DIR
	${CMAKE_CURRENT_SOURCE_DIR}/include/
	${CMAKE_CURRENT_BINARY_DIR}/ PARENT_SCOPE)

mark_as_advanced(JPEG_LIBRARIES JPEG_INCLUDE_DIR)

# Linked into shared libraries - the game modules among them - so it has to be
# position independent.
set_property(TARGET bundled_libjpeg PROPERTY POSITION_INDEPENDENT_CODE True)
