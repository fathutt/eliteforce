/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// BLD-01 + BENCH-02: Verify ELF hardening flags (-fstack-protector-strong,
// _FORTIFY_SOURCE in Release) and -ffile-prefix-map stripping of __FILE__.

#include <cstdio>
#include <cstring>

#if defined(__linux__)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace
{

int g_checks = 0;
int g_failures = 0;

#define CHECK( cond )                                                                 \
	do {                                                                              \
		++g_checks;                                                                   \
		if ( !( cond ) ) {                                                            \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );    \
			++g_failures;                                                             \
		}                                                                             \
	} while ( 0 )

#if defined(__linux__)
// Deliberately smash a local stack buffer inside a forked child to prove
// -fstack-protector-strong aborts instead of returning cleanly.
#if defined(__GNUC__) || defined(__clang__)
__attribute__(( noinline ))
#endif
static void TriggerStackOverflow( size_t n )
{
	volatile size_t limit = n;
	volatile char buf[16];
	for ( size_t i = 0; i < limit; ++i ) {
		buf[i] = static_cast<char>( 0x41 + ( i & 15 ) );
	}
	(void)buf[0];
}
#endif

} // namespace

int main()
{
#if defined(__linux__)
	// BENCH-02: __FILE__ must be remapped to a relative path (no leading '/').
	const char *filePath = __FILE__;
	CHECK( filePath[0] != '/' );
	CHECK( std::strstr( filePath, "hardening_test.cpp" ) != nullptr );

	// BLD-01: Stack protector macro must be active on Linux builds.
#if defined(__SSP_STRONG__) || defined(__SSP__) || defined(__SSP_ALL__)
	CHECK( true );
#else
	CHECK( false );
#endif

	// BLD-01: _FORTIFY_SOURCE must be >= 2 on optimized non-ASan builds.
#if defined(__OPTIMIZE__) && !defined(__SANITIZE_ADDRESS__)
#if defined(_FORTIFY_SOURCE) && _FORTIFY_SOURCE >= 2
	CHECK( true );
#else
	CHECK( false );
#endif
#endif

	// BLD-01 mutation proof: smashing a local stack buffer must kill the child
	// (SIGABRT from __stack_chk_fail) rather than returning exit code 0.
	std::fflush( stdout );
	std::fflush( stderr );
	const pid_t pid = fork();
	CHECK( pid >= 0 );
	if ( pid == 0 ) {
		// Suppress stderr noise from glibc "*** stack smashing detected ***".
		if ( freopen( "/dev/null", "w", stderr ) == nullptr ) {
			// Best effort only.
		}
		TriggerStackOverflow( 48 );
		_exit( 0 );
	} else if ( pid > 0 ) {
		int status = 0;
		const pid_t got = waitpid( pid, &status, 0 );
		CHECK( got == pid );
		const bool killedBySignal = WIFSIGNALED( status );
		const bool exitedCleanly = WIFEXITED( status ) && WEXITSTATUS( status ) == 0;
		CHECK( !exitedCleanly );
		CHECK( killedBySignal || ( WIFEXITED( status ) && WEXITSTATUS( status ) != 0 ) );
	}
#else
	// On non-Linux (Windows MSVC), verify test compiles and runs cleanly.
	CHECK( std::strstr( __FILE__, "hardening_test.cpp" ) != nullptr );
#endif

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "hardening_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "hardening_test: %d check(s) passed\n", g_checks );
	return 0;
}
