/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

/*
THE READER THAT LOAD-01 RESTS ON.

If DF3_ImageHeaderSize ever disagrees with the decoder, a texture is created at
one size and filled from another, silently. The engine checks it against every
decode the bench performs; this checks the cases the bench cannot produce -
truncated files, lies, and files that are not pictures at all.

Built without the renderer, which is the point of the reader living in its own
unit: every file here is written by the test.
*/

#include "../src/render/common/image_header.h"

#include <stdio.h>
#include <string.h>
#include <vector>

static int checks = 0;
static int failures = 0;

static void Check( const char *what, bool ok )
{
	checks++;
	if ( !ok ) {
		failures++;
		printf( "FAIL: %s\n", what );
	}
}

static void CheckSize( const char *what, const std::vector<unsigned char> &bytes,
	df3ImageHeaderFormat_t wantFormat, int wantW, int wantH )
{
	int	w = -1, h = -1;
	df3ImageHeaderFormat_t got =
		DF3_ImageHeaderSize( bytes.empty() ? NULL : &bytes[0], bytes.size(), &w, &h );

	checks++;
	if ( got != wantFormat ) {
		failures++;
		printf( "FAIL: %s: format %d, wanted %d\n", what, (int)got, (int)wantFormat );
		return;
	}

	if ( wantFormat == DF3_IMGHDR_NONE ) {
		// and it must not have touched the outputs
		if ( w != -1 || h != -1 ) {
			failures++;
			printf( "FAIL: %s: NONE but wrote %dx%d\n", what, w, h );
		}
		return;
	}

	if ( w != wantW || h != wantH ) {
		failures++;
		printf( "FAIL: %s: %dx%d, wanted %dx%d\n", what, w, h, wantW, wantH );
	}
}

static void Put16BE( std::vector<unsigned char> &v, unsigned int n )
{
	v.push_back( (unsigned char)( ( n >> 8 ) & 0xFF ) );
	v.push_back( (unsigned char)( n & 0xFF ) );
}

static void Put32BE( std::vector<unsigned char> &v, unsigned int n )
{
	v.push_back( (unsigned char)( ( n >> 24 ) & 0xFF ) );
	v.push_back( (unsigned char)( ( n >> 16 ) & 0xFF ) );
	v.push_back( (unsigned char)( ( n >> 8 ) & 0xFF ) );
	v.push_back( (unsigned char)( n & 0xFF ) );
}

static std::vector<unsigned char> MakePng( unsigned int w, unsigned int h )
{
	static const unsigned char sig[8] = {
		0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A
	};
	std::vector<unsigned char> v( sig, sig + 8 );

	Put32BE( v, 13 );					// IHDR length
	v.push_back( 'I' ); v.push_back( 'H' ); v.push_back( 'D' ); v.push_back( 'R' );
	Put32BE( v, w );
	Put32BE( v, h );
	v.push_back( 8 );					// bit depth
	v.push_back( 6 );					// colour type
	v.push_back( 0 ); v.push_back( 0 ); v.push_back( 0 );
	Put32BE( v, 0 );					// crc, not read
	return v;
}

// A JPEG with `before` bytes of application segments in front of the frame
// header, so that the marker walk is actually exercised rather than an offset.
static std::vector<unsigned char> MakeJpeg( unsigned int w, unsigned int h,
	unsigned int padding, unsigned char sofMarker )
{
	std::vector<unsigned char> v;

	v.push_back( 0xFF ); v.push_back( 0xD8 );		// SOI

	if ( padding > 0 ) {
		v.push_back( 0xFF ); v.push_back( 0xE0 );	// APP0
		Put16BE( v, padding + 2 );
		for ( unsigned int i = 0; i < padding; i++ ) {
			v.push_back( (unsigned char)( i & 0xFF ) );
		}
	}

	v.push_back( 0xFF ); v.push_back( sofMarker );
	Put16BE( v, 8 + 3 );				// length: 2 + 1 + 2 + 2 + 1 + one component
	v.push_back( 8 );					// precision
	Put16BE( v, h );
	Put16BE( v, w );
	v.push_back( 3 );					// components
	v.push_back( 1 ); v.push_back( 0x11 ); v.push_back( 0 );
	return v;
}

static std::vector<unsigned char> MakeTga( unsigned int w, unsigned int h,
	unsigned char imageType, unsigned char bits )
{
	std::vector<unsigned char> v( 18, 0 );

	v[1] = 0;							// colour map type
	v[2] = imageType;
	v[12] = (unsigned char)( w & 0xFF );
	v[13] = (unsigned char)( ( w >> 8 ) & 0xFF );
	v[14] = (unsigned char)( h & 0xFF );
	v[15] = (unsigned char)( ( h >> 8 ) & 0xFF );
	v[16] = bits;
	return v;
}

int main( void )
{
	// ---- PNG ----
	CheckSize( "png 64x64", MakePng( 64, 64 ), DF3_IMGHDR_PNG, 64, 64 );
	CheckSize( "png 1x1", MakePng( 1, 1 ), DF3_IMGHDR_PNG, 1, 1 );
	CheckSize( "png 2048x512 is not square", MakePng( 2048, 512 ), DF3_IMGHDR_PNG, 2048, 512 );

	{
		// Truncated before the dimensions is NONE, not a partial answer.
		std::vector<unsigned char> v = MakePng( 64, 64 );
		for ( size_t keep = 8; keep < 24; keep++ ) {
			std::vector<unsigned char> cut( v.begin(), v.begin() + (long)keep );
			CheckSize( "png truncated before the size", cut, DF3_IMGHDR_NONE, 0, 0 );
		}
	}

	{
		// The signature is right and the first chunk is not IHDR: the format
		// requires it, so this is not a PNG we can answer for.
		std::vector<unsigned char> v = MakePng( 64, 64 );
		v[12] = 'I'; v[13] = 'D'; v[14] = 'A'; v[15] = 'T';
		CheckSize( "png whose first chunk is not IHDR", v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		// EVERY BYTE OF THE SIGNATURE. The eight are not decoration: the last
		// four exist to catch a transfer that translated line endings, which is
		// the classic way a PNG arrives broken. A reader that compared seven of
		// them passed every other test here.
		for ( size_t i = 0; i < 8; i++ ) {
			std::vector<unsigned char> v = MakePng( 64, 64 );
			v[i] ^= 0xFF;
			CheckSize( "png with one signature byte wrong", v, DF3_IMGHDR_NONE, 0, 0 );
		}
	}

	CheckSize( "png of zero width", MakePng( 0, 64 ), DF3_IMGHDR_NONE, 0, 0 );
	CheckSize( "png of zero height", MakePng( 64, 0 ), DF3_IMGHDR_NONE, 0, 0 );
	CheckSize( "png larger than any decoder here", MakePng( 100000, 64 ), DF3_IMGHDR_NONE, 0, 0 );

	// ---- JPEG ----
	CheckSize( "jpeg 128x64, baseline", MakeJpeg( 128, 64, 0, 0xC0 ), DF3_IMGHDR_JPG, 128, 64 );
	CheckSize( "jpeg 128x64, progressive", MakeJpeg( 128, 64, 0, 0xC2 ), DF3_IMGHDR_JPG, 128, 64 );
	CheckSize( "jpeg 128x64, arithmetic", MakeJpeg( 128, 64, 0, 0xC9 ), DF3_IMGHDR_JPG, 128, 64 );
	CheckSize( "jpeg behind a big app segment", MakeJpeg( 256, 256, 60000, 0xC0 ),
		DF3_IMGHDR_JPG, 256, 256 );

	{
		// 0xC4 in that range is a Huffman table and not a frame header. A
		// reader that took it for one would answer with table bytes.
		std::vector<unsigned char> v = MakeJpeg( 128, 64, 0, 0xC4 );
		CheckSize( "jpeg whose only C-range marker is a huffman table",
			v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		// THE BOUNDARY, pinned rather than assumed. The dimensions of this file
		// end at byte eleven - SOI, the marker, the length, the precision, the
		// height and the width - so every cut before that is NONE and every cut
		// from there on is the right answer, even though the file is ruined and
		// no decoder would touch it. That is the contract: the reader answers
		// for the HEADER, and a file whose pixels are missing fails later in
		// the loader, where it already did.
		const size_t sizeEndsAt = 11;
		std::vector<unsigned char> v = MakeJpeg( 128, 64, 0, 0xC0 );

		for ( size_t keep = 0; keep < sizeEndsAt; keep++ ) {
			std::vector<unsigned char> cut( v.begin(), v.begin() + (long)keep );
			CheckSize( "jpeg cut before its size is complete",
				cut, DF3_IMGHDR_NONE, 0, 0 );
		}

		for ( size_t keep = sizeEndsAt; keep <= v.size(); keep++ ) {
			std::vector<unsigned char> cut( v.begin(), v.begin() + (long)keep );
			CheckSize( "jpeg cut after its size is complete",
				cut, DF3_IMGHDR_JPG, 128, 64 );
		}
	}

	{
		// A segment whose length runs past the end of the file.
		std::vector<unsigned char> v;
		v.push_back( 0xFF ); v.push_back( 0xD8 );
		v.push_back( 0xFF ); v.push_back( 0xE0 );
		Put16BE( v, 60000 );
		v.push_back( 0 );
		CheckSize( "jpeg with a segment past the end", v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		// A length that cannot even include itself.
		std::vector<unsigned char> v;
		v.push_back( 0xFF ); v.push_back( 0xD8 );
		v.push_back( 0xFF ); v.push_back( 0xE0 );
		Put16BE( v, 1 );
		v.push_back( 0 ); v.push_back( 0 );
		CheckSize( "jpeg with a length below two", v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		// AND THE SAME SHAPE, ONE STEP FURTHER, which is where a claim of mine
		// turned out to be wrong and is written down rather than quietly fixed.
		//
		// The thought was that a length below two lets the walk step onto a
		// planted frame header. It cannot: a length of one leaves the walk on
		// the length's own low byte, which is 0x01 by construction, and a length
		// of zero leaves it on the high byte, which is 0x00. Neither is 0xFF, so
		// the walk stops either way and the segment < 2 check changes no answer
		// that exists. It stays as a guard on intent, not as the thing that
		// refuses the file.
		//
		// The case is kept because it is a malformed file that must not be read,
		// however that comes about.
		std::vector<unsigned char> v;
		v.push_back( 0xFF ); v.push_back( 0xD8 );
		v.push_back( 0xFF ); v.push_back( 0xE0 );
		Put16BE( v, 1 );				// impossible: a segment includes its length
		v.push_back( 0xFF ); v.push_back( 0xC0 );
		Put16BE( v, 11 );
		v.push_back( 8 );
		Put16BE( v, 4096 );
		Put16BE( v, 4096 );
		v.push_back( 3 );
		v.push_back( 1 ); v.push_back( 0x11 ); v.push_back( 0 );
		CheckSize( "jpeg whose bad length would step onto a planted frame header",
			v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		// Fill bytes before a marker are legal and must not stop the walk.
		std::vector<unsigned char> v;
		v.push_back( 0xFF ); v.push_back( 0xD8 );
		v.push_back( 0xFF ); v.push_back( 0xFF ); v.push_back( 0xFF );
		v.push_back( 0xC0 );
		Put16BE( v, 11 );
		v.push_back( 8 );
		Put16BE( v, 32 );
		Put16BE( v, 96 );
		v.push_back( 3 );
		v.push_back( 1 ); v.push_back( 0x11 ); v.push_back( 0 );
		CheckSize( "jpeg with fill bytes before the marker", v, DF3_IMGHDR_JPG, 96, 32 );
	}

	CheckSize( "jpeg of zero width", MakeJpeg( 0, 64, 0, 0xC0 ), DF3_IMGHDR_NONE, 0, 0 );

	{
		// THE START-OF-IMAGE IS WHAT KEEPS THE MARKER WALK OFF OTHER FILES.
		//
		// This file begins with 0xFF but is not a JPEG - the second byte is not
		// D8 - and two bytes later it carries what looks like a frame header
		// saying 4096x4096. Any file at all can contain those bytes; a Targa's
		// pixels certainly can. With the start-of-image test the walk never
		// begins and the answer is NONE, which sends the caller to the decoder.
		// Without it the answer is a size out of the middle of somebody else's
		// file.
		std::vector<unsigned char> v;
		v.push_back( 0xFF ); v.push_back( 0x00 );
		v.push_back( 0xFF ); v.push_back( 0xC0 );
		Put16BE( v, 11 );
		v.push_back( 8 );
		Put16BE( v, 4096 );
		Put16BE( v, 4096 );
		v.push_back( 3 );
		v.push_back( 1 ); v.push_back( 0x11 ); v.push_back( 0 );
		CheckSize( "a file beginning with 0xFF but no start-of-image",
			v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		// THE STANDALONE MARKERS CARRY NO LENGTH, and a walk that reads one
		// anyway reads the next marker's two bytes as a size. Here that would be
		// 0xFFC0 - sixty-five thousand - which runs off the end and loses a file
		// that is perfectly good.
		std::vector<unsigned char> v;
		v.push_back( 0xFF ); v.push_back( 0xD8 );	// SOI
		v.push_back( 0xFF ); v.push_back( 0xD0 );	// RST0: standalone
		v.push_back( 0xFF ); v.push_back( 0x01 );	// TEM: standalone
		v.push_back( 0xFF ); v.push_back( 0xC0 );
		Put16BE( v, 11 );
		v.push_back( 8 );
		Put16BE( v, 64 );
		Put16BE( v, 128 );
		v.push_back( 3 );
		v.push_back( 1 ); v.push_back( 0x11 ); v.push_back( 0 );
		CheckSize( "jpeg with standalone markers before the frame header",
			v, DF3_IMGHDR_JPG, 128, 64 );
	}

	// ---- TARGA ----
	CheckSize( "tga 256x256 uncompressed", MakeTga( 256, 256, 2, 32 ),
		DF3_IMGHDR_TGA, 256, 256 );
	CheckSize( "tga run-length coded", MakeTga( 64, 128, 10, 24 ),
		DF3_IMGHDR_TGA, 64, 128 );
	CheckSize( "tga greyscale", MakeTga( 8, 8, 3, 8 ), DF3_IMGHDR_TGA, 8, 8 );

	CheckSize( "tga with an image type nothing uses", MakeTga( 64, 64, 7, 32 ),
		DF3_IMGHDR_NONE, 0, 0 );
	CheckSize( "tga with a depth nothing uses", MakeTga( 64, 64, 2, 12 ),
		DF3_IMGHDR_NONE, 0, 0 );
	CheckSize( "tga of zero size", MakeTga( 0, 0, 2, 32 ), DF3_IMGHDR_NONE, 0, 0 );

	{
		std::vector<unsigned char> v = MakeTga( 64, 64, 2, 32 );
		v[1] = 5;						// colour map type that does not exist
		CheckSize( "tga with an impossible colour map type", v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		std::vector<unsigned char> v = MakeTga( 64, 64, 2, 32 );
		v.resize( 17 );
		CheckSize( "tga one byte short of a header", v, DF3_IMGHDR_NONE, 0, 0 );
	}

	// ---- NOT PICTURES ----
	{
		std::vector<unsigned char> v;
		CheckSize( "nothing at all", v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		const char *text = "// a shader file, which is what a picture name often finds";
		std::vector<unsigned char> v( text, text + strlen( text ) );
		CheckSize( "a text file", v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		// A pk3 - the one thing a picture lookup is guaranteed to be sitting
		// next to.
		std::vector<unsigned char> v;
		v.push_back( 'P' ); v.push_back( 'K' ); v.push_back( 3 ); v.push_back( 4 );
		v.resize( 64, 0 );
		CheckSize( "a zip archive", v, DF3_IMGHDR_NONE, 0, 0 );
	}

	{
		// THE ONE THAT MATTERS MOST: a Targa is eighteen bytes of fields with no
		// magic, so anything can look like one. This is a PNG, and it must not
		// be read as a Targa - which is why the signatures are tried first.
		std::vector<unsigned char> v = MakePng( 64, 64 );
		int w = 0, h = 0;
		Check( "a png is not read as a targa",
			DF3_ImageHeaderSize( &v[0], v.size(), &w, &h ) == DF3_IMGHDR_PNG );
	}

	{
		std::vector<unsigned char> v = MakeJpeg( 64, 64, 0, 0xC0 );
		int w = 0, h = 0;
		Check( "a jpeg is not read as a targa",
			DF3_ImageHeaderSize( &v[0], v.size(), &w, &h ) == DF3_IMGHDR_JPG );
	}

	// AST-35: KTX2 v2.0 2D header recognition (magic + vkFormat + dimensions).
	{
		auto MakeKtx2 = []( unsigned int vkFmt, unsigned int w, unsigned int h, unsigned int faces, unsigned int depth ) {
			static const unsigned char sig[12] = {
				0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'
			};
			std::vector<unsigned char> v( 80, 0 );
			memcpy( &v[0], sig, 12 );
			auto put32 = [&]( size_t off, unsigned int val ) {
				v[off + 0] = (unsigned char)( val & 0xFF );
				v[off + 1] = (unsigned char)( ( val >> 8 ) & 0xFF );
				v[off + 2] = (unsigned char)( ( val >> 16 ) & 0xFF );
				v[off + 3] = (unsigned char)( ( val >> 24 ) & 0xFF );
			};
			put32( 12, vkFmt );
			put32( 16, 1 );     // typeSize
			put32( 20, w );     // pixelWidth
			put32( 24, h );     // pixelHeight
			put32( 28, depth ); // pixelDepth
			put32( 32, 0 );     // layerCount
			put32( 36, faces ); // faceCount
			put32( 40, 1 );     // levelCount
			return v;
		};

		CheckSize( "ktx2 bc7 srgb 512x256", MakeKtx2( 146, 512, 256, 1, 0 ), DF3_IMGHDR_KTX2, 512, 256 );
		CheckSize( "ktx2 bc5 unorm 1024x1024", MakeKtx2( 141, 1024, 1024, 1, 0 ), DF3_IMGHDR_KTX2, 1024, 1024 );
		CheckSize( "ktx2 bc4 unorm 128x128", MakeKtx2( 139, 128, 128, 1, 0 ), DF3_IMGHDR_KTX2, 128, 128 );
		CheckSize( "ktx2 undefined format rejected", MakeKtx2( 0, 64, 64, 1, 0 ), DF3_IMGHDR_NONE, 0, 0 );
		CheckSize( "ktx2 cubemap rejected for 2d", MakeKtx2( 146, 64, 64, 6, 0 ), DF3_IMGHDR_NONE, 0, 0 );
		CheckSize( "ktx2 3d depth rejected", MakeKtx2( 146, 64, 64, 1, 4 ), DF3_IMGHDR_NONE, 0, 0 );
		CheckSize( "ktx2 zero dim rejected", MakeKtx2( 146, 0, 64, 1, 0 ), DF3_IMGHDR_NONE, 0, 0 );
		{
			std::vector<unsigned char> trunc = MakeKtx2( 146, 256, 256, 1, 0 );
			trunc.resize( 60 );
			CheckSize( "ktx2 truncated header", trunc, DF3_IMGHDR_NONE, 0, 0 );
		}
	}

	// A NULL buffer, a zero length, and NULL outputs are all answers rather
	// than crashes: this runs on whatever the filesystem handed back.
	{
		int	w = 0, h = 0;
		Check( "null data", DF3_ImageHeaderSize( NULL, 16, &w, &h ) == DF3_IMGHDR_NONE );
		Check( "zero length", DF3_ImageHeaderSize( (const unsigned char *)"x", 0, &w, &h )
			== DF3_IMGHDR_NONE );
	}
	{
		std::vector<unsigned char> v = MakePng( 64, 64 );
		int	w = 0;
		Check( "null width out", DF3_ImageHeaderSize( &v[0], v.size(), NULL, NULL )
			== DF3_IMGHDR_NONE );
		Check( "null height out", DF3_ImageHeaderSize( &v[0], v.size(), &w, NULL )
			== DF3_IMGHDR_NONE );
	}

	printf( "image header: %d check(s), %d failure(s)\n", checks, failures );
	return failures == 0 ? 0 : 1;
}
