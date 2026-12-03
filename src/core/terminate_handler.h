/*
===========================================================================
Copyright (C) 2026, DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#ifndef DF3_TERMINATE_HANDLER_H
#define DF3_TERMINATE_HANDLER_H

#include <cstdio>
#include <cstdlib>
#include <exception>

// Non-allocating description of the currently active C++ exception (safe under
// std::bad_alloc). Returns a static string or e.what().
inline const char *DF3_DescribeCurrentException() noexcept {
	std::exception_ptr ep = std::current_exception();
	if ( !ep ) {
		return "no active exception";
	}
	try {
		std::rethrow_exception( ep );
	} catch ( const std::exception &e ) {
		const char *msg = e.what();
		return ( msg && msg[0] ) ? msg : "std::exception (empty what())";
	} catch ( ... ) {
		return "unknown non-std exception";
	}
}

[[noreturn]] inline void DF3_TerminateHandler() noexcept {
	const char *desc = DF3_DescribeCurrentException();
	std::fprintf( stderr, "FATAL: unhandled exception / std::terminate: %s\n", desc );
	std::fflush( stderr );
	std::abort();
}

inline void DF3_InstallTerminateHandler() noexcept {
	std::set_terminate( DF3_TerminateHandler );
}

#endif // DF3_TERMINATE_HANDLER_H
