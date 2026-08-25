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
# 3.5, not 3.1, and not for the sake of a newer feature.
#
# CMake 4 removed compatibility with anything below 3.5, so a bare 3.1 here is
# not a low bar - it is a hard error, and this directory stopped configuring on
# any CMake from 4.0 onwards. The root CMakeLists is fine because it names a
# RANGE, 3.1...3.31, and the upper end of a range is what sets the policy
# version; this file names one number, and that number is the policy version.
#
# Measured on CMake 4.4.2: the root configures, this does not.
cmake_minimum_required(VERSION 3.5)

# And a project(), which this never had.
#
# A top-level CMakeLists with no project() call makes CMake pretend there is one
# - it says so, at author-warning level, which is a level nobody was reading
# because nothing ever configured this directory on its own until the stage that
# now does. The languages are named so the pretended one cannot guess wrong.
project(JkxWinSymbol LANGUAGES CXX)

add_executable(GetExeSymbolDir get_exe_dir.cpp)
target_link_libraries(GetExeSymbolDir Dbghelp)

add_executable(GetPdbSymbolDir get_pdb_dir.cpp)
target_link_libraries(GetPdbSymbolDir Dbghelp)
