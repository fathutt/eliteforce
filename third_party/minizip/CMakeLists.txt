#============================================================================
# Copyright (C) 2013 - 2018, OpenJK contributors
#
# This file is part of the OpenJK source code.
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

# Build our bundled minizip.
#
# It is built as a static relocatable library, and linked into any target that
# requires it.  Other targets in OpenJK that consume need to add
# MINZIP_INCLUDE_DIRS and MINIZIP_LIBRARIES to their lists of include
# directories and target link libraries.
#
# The bundled copy is produced by taking the files ioapi.{c,h} and unzip.{c,h}
# from the contrib/minizip directory of the zlib release tarball.  The only
# changes applied are the macro ALLOC in unzip.c and a macro TRYFREE beside it.
#
# TRYFREE used to be upstream's; 1.3 dropped it and calls free() directly, which
# would hand buffers taken out of the engine's zone back to libc. All ten calls
# are replaced, and every one of them frees memory ALLOC gave out.
#
# The compatibility definition of OF in include/minizip/ioapi.h is GONE, and did
# not need carrying: 1.3 removed the K&R declarations that needed it.
#
# Since minizip is expected to be reference by user code as
#
#     #include <minizip/unzip.h>
#
# the public header files are split into the include/minizip subdirectory.
#
# The current bundled copy comes from the zlib 1.3 release (18 August 2023),
# which brought four fixes to this file alone: an empty zip file can be opened,
# the disk-number-start field of a zip64 archive is read correctly, a logic error
# in argument handling is gone, and the central directory is read in blocks
# rather than a byte at a time.
#
# Unlike zlib and libpng, THIS copy is compiled on every platform - the note at
# the top of the root CMakeLists.txt says why - so it is the piece of this family
# that has always been ours, and it is the piece that opens somebody else's pk3.

# These settings only apply to this directory.
include_directories(${ZLIB_INCLUDE_DIR})
include_directories(include/minizip)

if(MSVC)
	add_definitions(-D_CRT_SECURE_NO_WARNINGS)
endif(MSVC)

add_library(bundled_minizip STATIC ioapi.c unzip.c)

# Let consumers get at our bundled copy in the standard CMake way.  These
# variables are not set in the cache, but instead shadow the variables in the
# cache.
set(MINIZIP_LIBRARIES bundled_minizip PARENT_SCOPE)
set(MINIZIP_INCLUDE_DIRS ${CMAKE_SOURCE_DIR}/third_party/minizip/include/ PARENT_SCOPE)

mark_as_advanced(MINIZIP_LIBRARIES MINIZIP_INCLUDE_DIRS)

# minizip is a zip reader on top of zlib's inflate, and has the same ordering
# problem as libpng - see the note there.
# Only when zlib is the bundled copy. On a system where zlib is found rather
# than built, bundled_zlib is not a target and naming it here becomes a literal
# -lbundled_zlib on the link line - which is how this went red on Linux the
# first time, while the cross-build it was written for was green.
if(TARGET bundled_zlib)
    target_link_libraries(bundled_minizip PUBLIC bundled_zlib)
endif()

# We need to build it as position-independent code, because it might get linked
# into dynamic libraries.
set_property(TARGET bundled_minizip PROPERTY POSITION_INDEPENDENT_CODE True)
