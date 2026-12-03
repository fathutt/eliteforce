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

// ENG-08: std::set_terminate handler must log a diagnostic message without
// allocating memory before aborting.

#include <cstdio>
#include <cstring>
#include <new>
#include <stdexcept>
#include <string>

#if !defined(_WIN32)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../src/core/terminate_handler.h"

static int checks = 0;
static int failures = 0;

#define CHECK( cond, msg ) do { \
	checks++; \
	if ( !(cond) ) { \
		failures++; \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg ); \
	} \
} while ( 0 )

int main() {
	// 1. No active exception.
	CHECK( std::strcmp( DF3_DescribeCurrentException(), "no active exception" ) == 0,
		"no active exception description" );

	// 2. std::length_error preserves what().
	try {
		throw std::length_error( "ENG-08 length_error" );
	} catch ( ... ) {
		CHECK( std::strcmp( DF3_DescribeCurrentException(), "ENG-08 length_error" ) == 0,
			"length_error description" );
	}

	// 3. std::bad_alloc returns a non-empty description without allocating.
	try {
		throw std::bad_alloc();
	} catch ( ... ) {
		const char *desc = DF3_DescribeCurrentException();
		CHECK( desc != nullptr && desc[0] != '\0', "bad_alloc description non-empty" );
	}

	// 4. Non-std::exception reports unknown non-std exception.
	try {
		throw 42;
	} catch ( ... ) {
		CHECK( std::strcmp( DF3_DescribeCurrentException(), "unknown non-std exception" ) == 0,
			"non-std exception description" );
	}

#if !defined(_WIN32)
	// 5. Forked child invokes std::terminate() with an active exception and must
	//    write the diagnostic line to stderr before SIGABRT.
	{
		int fds[2];
		CHECK( pipe( fds ) == 0, "pipe()" );
		pid_t pid = fork();
		if ( pid == 0 ) {
			close( fds[0] );
			dup2( fds[1], STDERR_FILENO );
			close( fds[1] );
			DF3_InstallTerminateHandler();
			try {
				throw std::length_error( "ENG-08 child terminate" );
			} catch ( ... ) {
				std::terminate();
			}
		}
		close( fds[1] );
		std::string captured;
		char buf[256];
		for ( ;; ) {
			ssize_t n = read( fds[0], buf, sizeof( buf ) );
			if ( n <= 0 ) {
				break;
			}
			captured.append( buf, static_cast<size_t>( n ) );
		}
		close( fds[0] );
		int status = 0;
		waitpid( pid, &status, 0 );
		CHECK( WIFSIGNALED( status ) && WTERMSIG( status ) == SIGABRT,
			"child terminated with SIGABRT" );
		CHECK( captured.find( "FATAL: unhandled exception / std::terminate: ENG-08 child terminate" ) != std::string::npos,
			"terminate handler logged exception message to stderr" );
	}
#endif

	std::printf( "terminate_handler_test: %d checks, %d failures\n", checks, failures );
	return failures ? 1 : 0;
}
