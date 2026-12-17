/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit test for Q_UTF8Encode shared between engine and game modules (FIX-56).

#include <cstdint>
#include <cstdio>
#include <cstring>

// Minimal declaration matching src/core/q_shared.h.
int Q_UTF8Encode( char *out, uint32_t cp );

namespace {

int g_failures = 0;

void ExpectBytes( uint32_t cp, const uint8_t *expected, int expectedLen, const char *label )
{
	char out[5] = { 0x5A, 0x5A, 0x5A, 0x5A, 0x5A };
	const int n = Q_UTF8Encode( out, cp );
	if ( n != expectedLen ) {
		std::fprintf( stderr, "FAIL [%s] U+%04X: len=%d expected=%d\n", label, cp, n, expectedLen );
		g_failures++;
		return;
	}
	if ( out[n] != '\0' ) {
		std::fprintf( stderr, "FAIL [%s] U+%04X: missing NUL terminator\n", label, cp );
		g_failures++;
		return;
	}
	for ( int i = 0; i < n; ++i ) {
		if ( (uint8_t)out[i] != expected[i] ) {
			std::fprintf( stderr, "FAIL [%s] U+%04X: byte[%d]=0x%02X expected=0x%02X\n",
				label, cp, i, (uint8_t)out[i], expected[i] );
			g_failures++;
			return;
		}
	}
}

} // namespace

int main()
{
	// 1-byte ASCII
	{ const uint8_t e[] = { 'A' }; ExpectBytes( 'A', e, 1, "ascii" ); }
	{ const uint8_t e[] = { 0x7F }; ExpectBytes( 0x7F, e, 1, "ascii_max" ); }

	// 2-byte Latin-1 (U+0080..U+00FF) -- previously emitted as 1 raw byte!
	{ const uint8_t e[] = { 0xC2, 0x80 }; ExpectBytes( 0x0080, e, 2, "latin1_min" ); }
	{ const uint8_t e[] = { 0xC3, 0xA9 }; ExpectBytes( 0x00E9, e, 2, "e_acute" ); }
	{ const uint8_t e[] = { 0xC3, 0xBC }; ExpectBytes( 0x00FC, e, 2, "u_umlaut" ); }

	// 2-byte Cyrillic & Polish (U+0100..U+07FF) -- previously emitted as raw big-endian uint16!
	{ const uint8_t e[] = { 0xC5, 0x82 }; ExpectBytes( 0x0142, e, 2, "polish_l" ); }
	{ const uint8_t e[] = { 0xD0, 0xAF }; ExpectBytes( 0x042F, e, 2, "cyrillic_ya" ); }
	{ const uint8_t e[] = { 0xDF, 0xBF }; ExpectBytes( 0x07FF, e, 2, "2byte_max" ); }

	// 3-byte BMP (U+0800..U+FFFF)
	{ const uint8_t e[] = { 0xE2, 0x80, 0x94 }; ExpectBytes( 0x2014, e, 3, "em_dash" ); }
	{ const uint8_t e[] = { 0xEF, 0xBF, 0xBF }; ExpectBytes( 0xFFFF, e, 3, "3byte_max" ); }

	// 4-byte supplementary plane (U+10000..U+10FFFF)
	{ const uint8_t e[] = { 0xF0, 0x9F, 0x98, 0x80 }; ExpectBytes( 0x1F600, e, 4, "emoji" ); }
	{ const uint8_t e[] = { 0xF4, 0x8F, 0xBF, 0xBF }; ExpectBytes( 0x10FFFF, e, 4, "unicode_max" ); }

	// Out-of-range fallback -> '?'
	{ const uint8_t e[] = { '?' }; ExpectBytes( 0x110000, e, 1, "invalid_fallback" ); }

	if ( g_failures ) {
		std::fprintf( stderr, "utf8_encode_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "utf8_encode_test: OK (13 cases)\n" );
	return 0;
}
