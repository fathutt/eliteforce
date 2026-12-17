/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for FND-55/54/56/67 in src/core/q_shared.cpp:
// - COM_ParseExt unclosed quote must not read past NUL (ASan exact-size heap buffer)
// - COM_ParseString EOF detection ((*s)[0] == 0, not s[0] == 0)
// - COM_ParseInit resetting leaked parse sessions
// - va() ring buffer rotation

#include "core/q_shared.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static int g_checks = 0;
static int g_failures = 0;
static int g_printfCalls = 0;

void QDECL Com_Printf( const char *fmt, ... )
{
	(void)fmt;
	++g_printfCalls;
}

void NORETURN QDECL Com_Error( int code, const char *fmt, ... )
{
	(void)code;
	(void)fmt;
	std::abort();
}

namespace
{

void Check( bool cond, const char *msg )
{
	++g_checks;
	if ( !cond )
	{
		++g_failures;
		std::fprintf( stderr, "FAIL: %s\n", msg );
	}
}

void TestUnclosedQuoteNoOob()
{
	// Exact-size heap allocation with an unclosed quote: under ASan, stepping
	// past the NUL terminator on the second COM_ParseExt triggers heap-buffer-overflow.
	char *buf = static_cast<char *>( std::malloc( 5 ) );
	std::memcpy( buf, "\"abc", 5 ); // ", a, b, c, \0

	COM_ParseInit();
	COM_BeginParseSession();

	const char *p = buf;
	const char *tok1 = COM_ParseExt( &p, qtrue );
	Check( std::strcmp( tok1, "abc" ) == 0, "unclosed quote returns parsed body" );
	Check( p == NULL, "unclosed quote sets cursor to NULL at EOF instead of past NUL" );

	const char *tok2 = COM_ParseExt( &p, qtrue );
	Check( tok2[0] == '\0' && p == NULL, "subsequent COM_ParseExt at NULL returns empty token cleanly" );

	COM_EndParseSession();
	std::free( buf );
}

void TestParseStringEofAndToken()
{
	COM_ParseInit();
	COM_BeginParseSession();

	const char *src = "hello";
	const char *p = src;
	const char *out = nullptr;

	Check( COM_ParseString( &p, &out ) == qfalse, "COM_ParseString succeeds on token" );
	Check( out && std::strcmp( out, "hello" ) == 0, "COM_ParseString reads expected token" );

	// At EOF, COM_ParseString must return qtrue (unexpected EOF).
	const int prevPrints = g_printfCalls;
	Check( COM_ParseString( &p, &out ) == qtrue, "COM_ParseString returns qtrue on EOF" );
	Check( g_printfCalls > prevPrints, "COM_ParseString logs unexpected EOF" );

	// Newline before next token when allowLineBreaks=qfalse also returns EOF (qtrue).
	const char *nl = "\nnext";
	p = nl;
	Check( COM_ParseString( &p, &out ) == qtrue, "COM_ParseString stops at newline" );

	COM_EndParseSession();
}

void TestParseInitResetsLeakedSessions()
{
	// Repeatedly leak 3 sessions and reset via COM_ParseInit: without reset
	// the small MAX_PARSE_DATA stack overflows on the second round.
	for ( int round = 0; round < 6; ++round )
	{
		COM_ParseInit();
		for ( int i = 0; i < 3; ++i )
			COM_BeginParseSession();
	}
	COM_ParseInit();

	COM_BeginParseSession();
	const char *p = "ok";
	const char *tok = COM_ParseExt( &p, qtrue );
	Check( std::strcmp( tok, "ok" ) == 0, "COM_ParseInit resets leaked sessions cleanly" );
	COM_EndParseSession();
}

void TestVaRingWrap()
{
	char *a = va( "one_%d", 1 );
	char *b = va( "two_%d", 2 );
	char *c = va( "three_%d", 3 );
	char *d = va( "four_%d", 4 );
	Check( std::strcmp( a, "one_1" ) == 0 && std::strcmp( b, "two_2" ) == 0 &&
		   std::strcmp( c, "three_3" ) == 0 && std::strcmp( d, "four_4" ) == 0,
		   "va() keeps 4 distinct ring slots alive" );
}

} // namespace

int main()
{
	TestUnclosedQuoteNoOob();
	TestParseStringEofAndToken();
	TestParseInitResetsLeakedSessions();
	TestVaRingWrap();

	std::printf( "q_shared_parse: %d check(s), %d failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
