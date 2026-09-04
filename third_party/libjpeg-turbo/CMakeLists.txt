#============================================================================
# Copyright (C) 2026 DF3 contributors
#
# This file is part of DF3.
#
# DF3 is free software; you can redistribute it and/or modify it under the terms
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
set(BUILD "df3")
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

# ON, AND IT IS WHY THIS LIBRARY IS HERE AT ALL - DEP-13.
#
# Measured on a 3070, Windows build, retail map: decoding pictures is 1859 ms of
# a 3759 ms load - half of it - and the Linux bench said 833, because on Linux
# the build links the SYSTEM libjpeg-turbo, which has its assembly, and the
# Windows build compiles THIS copy, which did not. So the platform everyone
# plays on was paying the price of libjpeg from 1998 for a library taken for its
# speed, and the bench could not see it.
#
# The assembly is the whole difference between turbo and libjpeg: upstream
# claims two to six times on decode, and the decoder's inner loops - the inverse
# DCT, the colour conversion, the upsampling - are all in it.
#
# The cost is a build tool. NASM has to be present, and NOT SILENTLY: a
# configuration that quietly falls back to jsimd_none.c would produce a build
# indistinguishable from this one except for being three times slower, which is
# exactly the failure this line is fixing.
set(WITH_SIMD 1)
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
# THE ASSEMBLY, AND THE ONE PLATFORM IT IS WRITTEN FOR.
#
# x86_64 only. Upstream ships arm, arm64, mips, powerpc and a 32-bit x86 port as
# well; none of them is vendored, because a file in the tree that nothing builds
# is a file nobody maintains. If this engine is ever built for something else,
# the answer is to vendor that directory then, from the same 2.1.5 tarball.
#
# NASM IS REQUIRED AND ITS ABSENCE IS AN ERROR. Upstream's own build quietly
# falls back to the portable C when it cannot find an assembler; ours does not.
# A build that silently loses the assembly is a build that is three times slower
# at the thing this library was chosen for, and it looks exactly like a correct
# one - see the note above WITH_SIMD for what that already cost.
set(JPEG_SIMD_SOURCES jsimd_none.c)

if(WITH_SIMD)
	if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
		message(FATAL_ERROR
			"libjpeg-turbo's assembly is vendored for x86_64 only and this is "
			"${CMAKE_SYSTEM_PROCESSOR}. Vendor simd/<arch> from the 2.1.5 "
			"tarball, or set WITH_SIMD off in this file and accept the C fallback.")
	endif()

	# Named rather than probed, so the message says what to install.
	find_program(DF3_NASM NAMES nasm)
	if(NOT DF3_NASM)
		message(FATAL_ERROR
			"NASM is needed to assemble libjpeg-turbo's SIMD and was not found. "
			"apt install nasm (or the equivalent). It is a BUILD tool - nothing "
			"is linked from it and nothing ships.")
	endif()

	set(CMAKE_ASM_NASM_COMPILER "${DF3_NASM}")

	# The object format the assembler writes, which is a property of the TARGET
	# and not of the machine doing the building - the Windows cross-build runs
	# the same nasm and has to be told win64.
	#
	# THE DEFINES GO WITH THE FORMAT, and they are not decoration: jsimdext.inc
	# is one long %ifdef over WIN64 / MACHO / ELF that decides how a section is
	# declared and how a symbol is named, and __x86_64__ is what switches on the
	# sixty-four bit calling convention - the macro collect_args among it. Without
	# it nasm reads "collect_args 5" as a LABEL and every function in the file
	# collapses into it:
	#
	#   jccolext-sse2.asm:49: error: label `collect_args' inconsistently redefined
	#
	# PIC is the last one. This library is linked into shared objects - the game
	# modules - so the target is built position independent, and the assembly has
	# to agree; the ELF path in jsimdext.inc reaches the GOT only when PIC is
	# defined. Windows has no such thing and upstream does not pass it there.
	if(WIN32)
		set(CMAKE_ASM_NASM_OBJECT_FORMAT win64)
		set(DF3_NASM_DEFINES -DWIN64 -D__x86_64__)
	elseif(APPLE)
		set(CMAKE_ASM_NASM_OBJECT_FORMAT macho64)
		set(DF3_NASM_DEFINES -DMACHO -D__x86_64__ -DPIC)
	else()
		set(CMAKE_ASM_NASM_OBJECT_FORMAT elf64)
		set(DF3_NASM_DEFINES -DELF -D__x86_64__ -DPIC)
	endif()
	string(REPLACE ";" " " DF3_NASM_DEFINES "${DF3_NASM_DEFINES}")

	enable_language(ASM_NASM)

	# THE RULE IS WRITTEN OUT, AND <FLAGS> IS NOT IN IT.
	#
	# CMake expands <FLAGS> to the target's compile options, and this project
	# sets a page of them for C and C++ - the first build with the assembly in
	# it died on
	#
	#   nasm: fatal: unrecognised output format `input-charset=UTF-8'
	#
	# because -finput-charset=UTF-8 reads to nasm as -f followed by a format
	# name. An assembler is not a C compiler and must not be handed a C
	# compiler's flags.
	#
	# The include paths END IN A SEPARATOR on purpose: nasm's -I is a PREFIX,
	# not a directory, so without the slash it looks for "nasmjsimdcfg.inc".
	set(CMAKE_ASM_NASM_COMPILE_OBJECT
		"<CMAKE_ASM_NASM_COMPILER> -I${CMAKE_CURRENT_SOURCE_DIR}/simd/nasm/ -I${CMAKE_CURRENT_SOURCE_DIR}/simd/x86_64/ -f${CMAKE_ASM_NASM_OBJECT_FORMAT} ${DF3_NASM_DEFINES} -o <OBJECT> <SOURCE>")

	file(GLOB JPEG_SIMD_ASM_ALL ${CMAKE_CURRENT_SOURCE_DIR}/simd/x86_64/*.asm)

	# GLOB and not a list, deliberately, and this is the one place in this tree
	# where that is the right answer: the set is upstream's, it is thirty-five
	# files, and a list would be thirty-five lines nobody reads that go stale the
	# next time the tarball moves. What must not be missed is a file DISAPPEARING,
	# and the count below is what says so.
	list(LENGTH JPEG_SIMD_ASM_ALL JPEG_SIMD_ASM_ALL_COUNT)
	if(JPEG_SIMD_ASM_ALL_COUNT LESS 30)
		message(FATAL_ERROR
			"only ${JPEG_SIMD_ASM_ALL_COUNT} assembly file(s) under simd/x86_64 - "
			"the 2.1.5 tarball has thirty-five. Something is missing from the "
			"vendoring and the library would build slower with no other sign.")
	endif()

	# NOT EVERY .asm IS A TRANSLATION UNIT, AND ASSEMBLING THE WRONG ONES FAILS.
	#
	# Eight of the thirty-five are TEMPLATES. jccolext-sse2.asm and its seven
	# siblings are %include'd SEVEN TIMES EACH by jccolor-sse2.asm and friends,
	# once per pixel layout, with RGB_RED / RGB_GREEN / RGB_BLUE / RGB_PIXELSIZE
	# redefined around each inclusion; that is how one body becomes the RGB, BGR,
	# RGBX, BGRX, XBGR, XRGB and RGB565 converters. Handed to nasm on their own
	# they die on
	#
	#   jcolsamp.inc:15: error: symbol `RGB_RED' not defined before use
	#
	# because nothing has defined the layout they are supposed to be compiled for.
	#
	# So the set is derived rather than named: a file that another file in the set
	# %include's is a template, and everything else is an object. That reads the
	# same sources the assembler does, so it cannot fall out of step with a new
	# tarball the way a hand-written exclusion list would - and it holds whatever
	# upstream renames these to next.
	set(JPEG_SIMD_ASM_INCLUDED "")
	foreach(asm ${JPEG_SIMD_ASM_ALL})
		file(STRINGS ${asm} lines REGEX "^%include[ \t]+\"[^\"]+\\.asm\"")
		foreach(line ${lines})
			string(REGEX REPLACE "^%include[ \t]+\"([^\"]+)\".*" "\\1" inc "${line}")
			list(APPEND JPEG_SIMD_ASM_INCLUDED ${inc})
		endforeach()
	endforeach()
	list(REMOVE_DUPLICATES JPEG_SIMD_ASM_INCLUDED)

	set(JPEG_SIMD_ASM "")
	foreach(asm ${JPEG_SIMD_ASM_ALL})
		get_filename_component(asm_name ${asm} NAME)
		list(FIND JPEG_SIMD_ASM_INCLUDED ${asm_name} asm_is_template)
		if(asm_is_template EQUAL -1)
			list(APPEND JPEG_SIMD_ASM ${asm})
		endif()
	endforeach()

	# A parse that stopped finding the %include lines would put the templates back
	# among the objects and the build would fail loudly, which is fine. The danger
	# is the other direction - a parse that swallows too much and quietly drops a
	# real converter - so the objects are counted too.
	list(LENGTH JPEG_SIMD_ASM JPEG_SIMD_ASM_COUNT)
	list(LENGTH JPEG_SIMD_ASM_INCLUDED JPEG_SIMD_TEMPLATE_COUNT)
	if(JPEG_SIMD_ASM_COUNT LESS 25)
		message(FATAL_ERROR
			"only ${JPEG_SIMD_ASM_COUNT} of ${JPEG_SIMD_ASM_ALL_COUNT} assembly "
			"file(s) were taken as objects, with ${JPEG_SIMD_TEMPLATE_COUNT} read "
			"as %include templates - 2.1.5 has twenty-seven objects and eight "
			"templates. The template detection has gone wrong.")
	endif()

	set(JPEG_SIMD_SOURCES simd/x86_64/jsimd.c ${JPEG_SIMD_ASM})

	message(STATUS
		"libjpeg-turbo: assembling ${JPEG_SIMD_ASM_COUNT} SIMD file(s) with "
		"${DF3_NASM} (${JPEG_SIMD_TEMPLATE_COUNT} template(s) left to their "
		"includers)")
endif()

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
	${JPEG_SIMD_SOURCES})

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
