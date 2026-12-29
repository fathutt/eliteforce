/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-06: Red-to-green acceptance tests for str, Container<T>, and va().

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <utility>

#if !defined(_WIN32)
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "_pch_cpp.h"
#include "container.h"
#include "str.h"

namespace {

int gFailures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

void *StubMalloc( int size ) {
	return std::malloc( size > 0 ? static_cast<size_t>( size ) : 1u );
}

void StubFree( void *ptr ) {
	std::free( ptr );
}

void StubPrintf( const char * /*fmt*/, ... ) {}

void StubError( int /*level*/, const char *fmt, ... ) {
	va_list ap;
	char buf[ 512 ];
	va_start( ap, fmt );
	std::vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
}

void InitGameImportStubs() {
	gi.Malloc = StubMalloc;
	gi.Free = StubFree;
	gi.Printf = StubPrintf;
	gi.DPrintf = StubPrintf;
	gi.WPrintf = StubPrintf;
	gi.WDPrintf = StubPrintf;
	gi.DebugPrintf = StubPrintf;
	gi.Error = StubError;
}

#if !defined(_WIN32)
template <typename Fn>
bool RunIsolatedChild( Fn &&fn, const char *label ) {
	std::fflush( nullptr );
	const pid_t pid = fork();
	if ( pid < 0 ) {
		std::fprintf( stderr, "FAIL: fork() failed for %s\n", label );
		return false;
	}
	if ( pid == 0 ) {
		const bool ok = fn();
		_exit( ok ? 0 : 1 );
	}
	int status = 0;
	if ( waitpid( pid, &status, 0 ) < 0 ) {
		std::fprintf( stderr, "FAIL: waitpid() failed for %s\n", label );
		return false;
	}
	if ( WIFSIGNALED( status ) ) {
		std::fprintf( stderr, "FAIL: %s crashed with signal %d\n", label, WTERMSIG( status ) );
		return false;
	}
	return WIFEXITED( status ) && WEXITSTATUS( status ) == 0;
}
#endif

void TestStrFloatSelfAssignAndMove() {
	str big( 1e30f );
	Check( big.length() > 16 && big[ 0 ] == '1' && big.isNumeric(),
		"str(1e30f) formats cleanly without truncation or corruption" );

	str a( "voyager" );
	str &alias = a;
	a = alias;
	Check( a == "voyager" && a.length() == 7,
		"str self-assignment on short string preserves value" );

	str longStr( "uss_voyager_ncc_74656_intrepid_class" );
	str &longAlias = longStr;
	longStr = longAlias;
	Check( longStr == "uss_voyager_ncc_74656_intrepid_class" && longStr.length() == 36,
		"str self-assignment on heap string preserves value" );

	Check( std::is_nothrow_move_constructible_v<str>,
		"str is nothrow move constructible" );
	Check( std::is_nothrow_move_assignable_v<str>,
		"str is nothrow move assignable" );

	str src( "enterprise_ncc_1701_e" );
	str moved( std::move( src ) );
	Check( moved == "enterprise_ncc_1701_e",
		"str move construction preserves value" );

	str assigned( "defiant" );
	assigned = std::move( moved );
	Check( assigned == "enterprise_ncc_1701_e",
		"str move assignment preserves value" );
}

void TestStrSnprintfTruncation() {
	char buf[ 8 ];
	std::memset( buf, 'X', sizeof( buf ) );
	buf[ 7 ] = '\0';

	str::snprintf( buf, 5, "abcdef" );
	Check( buf[ 4 ] == '\0',
		"str::snprintf NUL-terminates truncated buffer at size - 1" );
	Check( buf[ 4 ] == '\0' && std::strcmp( buf, "abcd" ) == 0,
		"str::snprintf writes exact truncated prefix 'abcd'" );
}

bool RunContainerCopyAndMoveChecks() {
	Container<int> a;
	a.AddObject( 10 );
	a.AddObject( 20 );

	Container<int> b( a );
	if ( b.NumObjects() != 2 ) {
		return false;
	}
	if ( a.AddressOfObjectAt( 1 ) == b.AddressOfObjectAt( 1 ) ) {
		return false;
	}
	b.SetObjectAt( 1, 99 );
	if ( a.ObjectAt( 1 ) != 10 || b.ObjectAt( 1 ) != 99 ) {
		return false;
	}

	Container<int> c;
	c.AddObject( 1 );
	c = a;
	if ( c.NumObjects() != 2 || a.AddressOfObjectAt( 1 ) == c.AddressOfObjectAt( 1 ) ) {
		return false;
	}
	c.SetObjectAt( 2, 77 );
	if ( a.ObjectAt( 2 ) != 20 || c.ObjectAt( 2 ) != 77 ) {
		return false;
	}

	Container<str> sa;
	sa.AddObject( str( "alpha" ) );
	sa.AddObject( str( "beta" ) );
	Container<str> sb( std::move( sa ) );
	if ( sb.NumObjects() != 2 || sa.NumObjects() != 0 ) {
		return false;
	}
	if ( sb.ObjectAt( 1 ) != "alpha" || sb.ObjectAt( 2 ) != "beta" ) {
		return false;
	}

	Container<str> sc;
	sc.AddObject( str( "gamma" ) );
	sc = std::move( sb );
	if ( sc.NumObjects() != 2 || sb.NumObjects() != 0 ) {
		return false;
	}
	return sc.ObjectAt( 1 ) == "alpha" && sc.ObjectAt( 2 ) == "beta";
}

void TestContainerCopyMoveAndBounds() {
#if !defined(_WIN32)
	const bool copyMoveOk = RunIsolatedChild(
		[]() -> bool {
			return RunContainerCopyAndMoveChecks();
		},
		"Container<T> deep copy and move" );
	Check( copyMoveOk,
		"Container<int>/<str> copy/move isolates storage without double-free" );
#else
	Check( RunContainerCopyAndMoveChecks(),
		"Container<int>/<str> copy/move isolates storage without double-free" );
#endif

	Container<int> bounded;
	bounded.AddObject( 11 );
	bounded.AddObject( 22 );
	bounded.Resize( 2 );

	Check( bounded.AddressOfObjectAt( 0 ) == nullptr,
		"Container::AddressOfObjectAt(0) returns nullptr" );
	Check( bounded.AddressOfObjectAt( -1 ) == nullptr,
		"Container::AddressOfObjectAt(-1) returns nullptr" );
	Check( bounded.AddressOfObjectAt( bounded.NumObjects() + 1 ) == nullptr &&
		bounded.NumObjects() == 2,
		"Container::AddressOfObjectAt(size + 1) returns nullptr without mutating NumObjects" );

	Container<int> empty;
	Check( empty.AddressOfObjectAt( 1 ) == nullptr && empty.NumObjects() == 0,
		"Container::AddressOfObjectAt(1) on empty container returns nullptr" );
}

void TestNestedVa() {
	const char *p1 = va( "a%d", 1 );
	const char *p2 = va( "b%d", 2 );
	const char *p3 = va( "c%d", 3 );
	const char *p4 = va( "d%d", 4 );

	Check( p1 != p2 && p1 != p3 && p1 != p4 && p2 != p3 && p2 != p4 && p3 != p4,
		"4 nested va() calls return distinct buffers" );
	Check( std::strcmp( p1, "a1" ) == 0 &&
		std::strcmp( p2, "b2" ) == 0 &&
		std::strcmp( p3, "c3" ) == 0 &&
		std::strcmp( p4, "d4" ) == 0,
		"4 nested va() calls preserve all formatted strings simultaneously" );
}

} // namespace

int main() {
	InitGameImportStubs();
	TestStrFloatSelfAssignAndMove();
	TestStrSnprintfTruncation();
	TestContainerCopyMoveAndBounds();
	TestNestedVa();

	if ( gFailures > 0 ) {
		std::fprintf( stderr, "fgame_string_container_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "fgame_string_container_test: PASS\n" );
	return 0;
}
