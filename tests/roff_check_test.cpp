/*
The .rof motion file's header, against the length of the file it came in.

WHAT WAS MEASURED on the shipped loader, copied out verbatim:

    four bytes, "ROFF" and nothing else
        READ of size 4 past a 4-byte region, INSIDE G_ValidRoff - the function
        whose job was to decide whether the file is valid

    a version 1 header claiming 100000 frames in a file holding one
        READ of size 12 past a 36-byte region

    the same claiming a thousand million
        0x59682f000 - twenty-four gigabytes - presented to the allocator

    version 2, one frame and a hundred note tracks with nothing behind them
        READ of size 1 past a 52-byte region

and the frame count of version 1 is a FLOAT out of the file, cast to int with
nothing asked first.

Both games carry a copy of this loader and both are changed the same way.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <vector>

#include "../code/qcommon/df3_roff_check.h"

static int checks = 0;
static int failures = 0;

#define CHECK( cond, ... ) do { \
	checks++; \
	if ( !(cond) ) { \
		failures++; \
		printf( "FAIL %s:%d: ", __FILE__, __LINE__ ); \
		printf( __VA_ARGS__ ); \
		printf( "\n" ); \
		if ( failures > 40 ) { printf( "too many failures\n" ); exit( 1 ); } \
	} \
} while ( 0 )

typedef std::vector<unsigned char> Bytes;

static void Put32( Bytes &b, int v )
{
	unsigned int u = (unsigned int)v;
	for ( int i = 0; i < 4; i++ ) b.push_back( (unsigned char)( ( u >> ( 8 * i ) ) & 0xff ) );
}

static void PutFloat( Bytes &b, float f )
{
	unsigned int u;
	memcpy( &u, &f, 4 );
	for ( int i = 0; i < 4; i++ ) b.push_back( (unsigned char)( ( u >> ( 8 * i ) ) & 0xff ) );
}

static void Set32( Bytes &b, size_t at, int v )
{
	unsigned int u = (unsigned int)v;
	for ( int i = 0; i < 4; i++ ) b[at + i] = (unsigned char)( ( u >> ( 8 * i ) ) & 0xff );
}

/* A version 1 file of n frames, with a declared count that may lie. */
static Bytes BuildV1( int frames, float declared )
{
	Bytes b;
	b.push_back( 'R' ); b.push_back( 'O' ); b.push_back( 'F' ); b.push_back( 'F' );
	Put32( b, 1 );
	PutFloat( b, declared );
	for ( int i = 0; i < frames * DF3_ROFF_REC1_SIZE; i++ ) b.push_back( (unsigned char)( i & 0xff ) );
	return b;
}

/* A version 2 file of n frames and a list of note strings. */
static Bytes BuildV2( int frames, int declaredFrames, int declaredNotes,
	const char * const *notes, int noteCount )
{
	Bytes b;
	b.push_back( 'R' ); b.push_back( 'O' ); b.push_back( 'F' ); b.push_back( 'F' );
	Put32( b, 2 );
	Put32( b, declaredFrames );
	Put32( b, 100 );					/* frame rate */
	Put32( b, declaredNotes );
	for ( int i = 0; i < frames * DF3_ROFF_REC2_SIZE; i++ ) b.push_back( (unsigned char)( i & 0xff ) );
	for ( int i = 0; i < noteCount; i++ ) {
		for ( const char *p = notes[i]; *p; p++ ) b.push_back( (unsigned char)*p );
		b.push_back( 0 );
	}
	return b;
}

/*
THE INVARIANT, on every file this accepts: everything it says is there is
inside the file.
*/
static void Inv( const df3RoffInfo_t &i, int length, const char *where )
{
	CHECK( i.count >= 1, "%s: count %i", where, i.count );
	CHECK( i.recordSize == DF3_ROFF_REC1_SIZE || i.recordSize == DF3_ROFF_REC2_SIZE,
		"%s: record size %i", where, i.recordSize );
	CHECK( (long long)i.dataOffset + (long long)i.count * i.recordSize <= (long long)length,
		"%s: %i + %i frames of %i > %i", where, i.dataOffset, i.count, i.recordSize, length );
	CHECK( i.numNotes >= 0, "%s: %i note tracks", where, i.numNotes );
	if ( i.numNotes > 0 ) {
		CHECK( (long long)i.notesOffset + (long long)i.notesBytes <= (long long)length,
			"%s: notes at %i for %i > %i", where, i.notesOffset, i.notesBytes, length );
		CHECK( i.notesOffset == i.dataOffset + i.count * i.recordSize,
			"%s: the notes do not start after the frames", where );
	}
}

static df3RoffResult_t ParseExact( const Bytes &b, df3RoffInfo_t *out )
{
	unsigned char	*p = (unsigned char *)malloc( b.size() ? b.size() : 1 );
	df3RoffResult_t	r;

	if ( b.size() ) memcpy( p, &b[0], b.size() );
	r = DF3_RoffParse( p, (int)b.size(), out );
	free( p );
	return r;
}

static unsigned int rngState = 0x2468aceu;
static unsigned int Rnd( void )
{
	rngState = rngState * 1664525u + 1013904223u;
	return rngState;
}

int main( void )
{
	df3RoffInfo_t	info;

	printf( "roff_check_test\n" );

	/* ---- the four measured faults ---- */
	{
		/* 1. "ROFF" and nothing else - the read inside the validity check */
		Bytes b;
		b.push_back( 'R' ); b.push_back( 'O' ); b.push_back( 'F' ); b.push_back( 'F' );
		CHECK( ParseExact( b, &info ) == DF3_ROFF_SHORT, "four bytes of ROFF was accepted" );

		/* every length below a whole header, both versions */
		for ( int n = 0; n < DF3_ROFF_HDR1_SIZE; n++ ) {
			Bytes t = BuildV1( 1, 1.0f );
			t.resize( n );
			CHECK( ParseExact( t, &info ) == DF3_ROFF_SHORT,
				"a %i byte file was not refused as short", n );
		}
		for ( int n = DF3_ROFF_HDR1_SIZE; n < DF3_ROFF_HDR2_SIZE; n++ ) {
			const char *notes[1] = { "a" };
			Bytes t = BuildV2( 1, 1, 0, notes, 0 );
			t.resize( n );
			CHECK( ParseExact( t, &info ) == DF3_ROFF_SHORT,
				"a %i byte version 2 file was not refused as short", n );
		}

		/* 2. a hundred thousand frames in a file holding one */
		{
			Bytes t = BuildV1( 1, 100000.0f );
			CHECK( ParseExact( t, &info ) == DF3_ROFF_SHORT_DATA,
				"100000 frames in a 36 byte file was accepted" );
		}

		/* 3. a thousand million frames - the twenty-four gigabytes */
		{
			Bytes t = BuildV1( 1, 1000000000.0f );
			CHECK( ParseExact( t, &info ) == DF3_ROFF_SHORT_DATA,
				"a thousand million frames was accepted" );
			CHECK( 1000000000LL * DF3_ROFF_REC1_SIZE == 24000000000LL,
				"the allocation this refuses is not twenty-four gigabytes" );
		}

		/* 4. a hundred note tracks with nothing behind them */
		{
			const char *none[1] = { "" };
			Bytes t = BuildV2( 1, 1, 100, none, 0 );
			CHECK( ParseExact( t, &info ) == DF3_ROFF_SHORT_NOTES,
				"a hundred note tracks with no note data was accepted" );
		}
	}

	/* ---- the float frame count, which was cast to int with nothing asked ---- */
	{
		static const struct { float f; const char *what; } kBad[] = {
			{ 0.0f, "nothing" },
			{ -1.0f, "negative" },
			{ 0.5f, "half a frame" },
			{ 1e30f, "1e30" },
			{ 3e9f, "past what an int holds" },
		};

		for ( unsigned i = 0; i < sizeof( kBad ) / sizeof( kBad[0] ); i++ ) {
			Bytes t = BuildV1( 1, kBad[i].f );
			CHECK( ParseExact( t, &info ) == DF3_ROFF_BAD_COUNT,
				"a frame count of %s was accepted", kBad[i].what );
		}

		/* NaN and both infinities, which the shipped cast left undefined */
		{
			Bytes t = BuildV1( 1, 1.0f );
			Set32( t, 8, 0x7fc00000 );			/* a quiet NaN */
			CHECK( ParseExact( t, &info ) == DF3_ROFF_BAD_COUNT, "a NaN frame count was accepted" );
			Set32( t, 8, 0x7f800000 );			/* +inf */
			CHECK( ParseExact( t, &info ) == DF3_ROFF_BAD_COUNT, "an infinite frame count was accepted" );
			Set32( t, 8, 0xff800000u );			/* -inf */
			CHECK( ParseExact( t, &info ) == DF3_ROFF_BAD_COUNT, "a negative infinite count was accepted" );
			Set32( t, 8, 0x7fffffff );			/* another NaN pattern */
			CHECK( ParseExact( t, &info ) == DF3_ROFF_BAD_COUNT, "a NaN frame count was accepted" );
		}
	}

	/* ---- the files that have to keep loading ---- */
	{
		for ( int frames = 1; frames <= 400; frames++ ) {
			Bytes t = BuildV1( frames, (float)frames );
			df3RoffResult_t r = ParseExact( t, &info );
			CHECK( r == DF3_ROFF_OK, "a good version 1 of %i frames was refused, %i", frames, (int)r );
			if ( r == DF3_ROFF_OK ) {
				Inv( info, (int)t.size(), "good v1" );
				CHECK( info.count == frames, "v1 %i frames read as %i", frames, info.count );
				CHECK( info.version == 1, "v1 read as version %i", info.version );
				CHECK( info.dataOffset == DF3_ROFF_HDR1_SIZE, "v1 data at %i", info.dataOffset );
			}

			/* and one frame too many is refused, every time */
			Bytes u = BuildV1( frames, (float)( frames + 1 ) );
			CHECK( ParseExact( u, &info ) == DF3_ROFF_SHORT_DATA,
				"v1 claiming %i frames in a file of %i was accepted", frames + 1, frames );
		}

		static const char *kNotes[] = { "door_open", "", "x", "a longer note track name" };
		for ( int frames = 1; frames <= 200; frames++ ) {
			for ( int notes = 0; notes <= 4; notes++ ) {
				Bytes t = BuildV2( frames, frames, notes, kNotes, notes );
				df3RoffResult_t r = ParseExact( t, &info );
				CHECK( r == DF3_ROFF_OK, "a good version 2 of %i frames and %i notes was refused, %i",
					frames, notes, (int)r );
				if ( r != DF3_ROFF_OK ) continue;

				Inv( info, (int)t.size(), "good v2" );
				CHECK( info.count == frames, "v2 %i frames read as %i", frames, info.count );
				CHECK( info.numNotes == notes, "v2 %i notes read as %i", notes, info.numNotes );
				CHECK( info.frameRate == 100, "v2 frame rate read as %i", info.frameRate );

				if ( notes > 0 ) {
					int want = 0;
					for ( int k = 0; k < notes; k++ ) want += (int)strlen( kNotes[k] ) + 1;
					CHECK( info.notesBytes == want, "v2 notes are %i bytes, wanted %i",
						info.notesBytes, want );
				}

				/* ONE NOTE MORE THAN THE FILE HOLDS. The loader walked with
				   strlen and no boundary; this has to refuse it. */
				Bytes u = BuildV2( frames, frames, notes + 1, kNotes, notes );
				CHECK( ParseExact( u, &info ) == DF3_ROFF_SHORT_NOTES,
					"v2 claiming %i notes with %i in the file was accepted", notes + 1, notes );
			}
		}
	}

	/* ---- a negative note count, and a version nobody wrote ---- */
	{
		const char *none[1] = { "" };
		Bytes t = BuildV2( 2, 2, -1, none, 0 );
		CHECK( ParseExact( t, &info ) == DF3_ROFF_BAD_NOTES, "a negative note count was accepted" );

		Bytes u = BuildV1( 2, 2.0f );
		Set32( u, 4, 3 );
		CHECK( ParseExact( u, &info ) == DF3_ROFF_BAD_VERSION, "version 3 was accepted" );
		Set32( u, 4, 0 );
		CHECK( ParseExact( u, &info ) == DF3_ROFF_BAD_VERSION, "version 0 was accepted" );
		Set32( u, 4, -1 );
		CHECK( ParseExact( u, &info ) == DF3_ROFF_BAD_VERSION, "version -1 was accepted" );

		Bytes v = BuildV1( 2, 2.0f );
		v[1] = 'X';
		CHECK( ParseExact( v, &info ) == DF3_ROFF_NOT_ROFF, "a file that is not a ROFF was accepted" );
	}

	/* ---- every truncation of a real file of each version ---- */
	{
		static const char *kNotes[] = { "one", "two" };
		Bytes			v1 = BuildV1( 12, 12.0f );
		Bytes			v2 = BuildV2( 12, 12, 2, kNotes, 2 );
		int				accepted = 0, refused = 0;

		for ( int which = 0; which < 2; which++ ) {
			const Bytes &whole = which ? v2 : v1;

			for ( size_t n = 0; n <= whole.size(); n++ ) {
				Bytes t( whole.begin(), whole.begin() + n );

				if ( ParseExact( t, &info ) == DF3_ROFF_OK ) {
					accepted++;
					Inv( info, (int)n, "truncation" );
				} else {
					refused++;
				}
			}
		}
		printf( "  truncations: %i accepted, %i refused\n", accepted, refused );
		CHECK( accepted > 0 && refused > 0, "truncation swept only one way" );
	}

	/* ---- forty thousand byte mutations of two seeds ---- */
	{
		static const char *kNotes[] = { "hatch", "stop" };
		Bytes	seed1 = BuildV1( 8, 8.0f );
		Bytes	seed2 = BuildV2( 8, 8, 2, kNotes, 2 );
		int		survived = 0;

		for ( int n = 0; n < 40000; n++ ) {
			Bytes	b = ( n & 1 ) ? seed2 : seed1;
			int		hits = 1 + (int)( Rnd() % 3 );

			for ( int h = 0; h < hits; h++ ) {
				b[ Rnd() % b.size() ] = (unsigned char)( Rnd() & 0xff );
			}

			if ( ParseExact( b, &info ) == DF3_ROFF_OK ) {
				survived++;
				Inv( info, (int)b.size(), "mutation" );
			}
		}
		printf( "  mutations: %i of 40000 still parse\n", survived );
		CHECK( survived > 1000, "almost nothing survived mutation" );
		CHECK( survived < 39000, "almost everything survived mutation" );
	}

	/* ---- every refusal has a reason, and no two share one ---- */
	{
		static const df3RoffResult_t kAll[] = {
			DF3_ROFF_OK, DF3_ROFF_SHORT, DF3_ROFF_NOT_ROFF, DF3_ROFF_BAD_VERSION,
			DF3_ROFF_BAD_COUNT, DF3_ROFF_SHORT_DATA, DF3_ROFF_BAD_NOTES,
			DF3_ROFF_SHORT_NOTES
		};
		const int n = (int)( sizeof( kAll ) / sizeof( kAll[0] ) );

		for ( int i = 0; i < n; i++ ) {
			const char *a = DF3_RoffReason( kAll[i] );
			CHECK( a != 0 && a[0] != 0, "result %i has no reason", (int)kAll[i] );
			for ( int j = i + 1; j < n; j++ ) {
				CHECK( strcmp( a, DF3_RoffReason( kAll[j] ) ) != 0,
					"results %i and %i share a reason", (int)kAll[i], (int)kAll[j] );
			}
		}
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
