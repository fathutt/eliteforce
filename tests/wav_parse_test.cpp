/*
The .wav header, and the two questions the shipped reader never asked: is the
next chunk header inside the file, and does the data chunk hold what it says.

WHAT WAS MEASURED, on the shipped reader copied out below verbatim with its two
engine calls stubbed, on files a few dozen bytes long, in heap regions of
exactly their size so asan is the judge:

    "RIFF" and nothing else, 4 bytes
        heap-buffer-overflow, READ of size 1, 0 bytes after a 4-byte region,
        in GetLittleLong from FindNextChunk. The guard is `data_p >= iff_end`
        and the next thing it does is read eight bytes.

    bits per sample = 0
        runtime error: division by zero

    a chunk length of 0x7fffffff
        runtime error: signed integer overflow, 2147483647 + 1, rounding the
        length up to an even boundary; the cursor then points BELOW the buffer

    a data chunk that claims more than the file holds
        no diagnostic at all - the count goes to the caller, which allocates
        for it and hands the file's tail to ResampleSfx. The bound was in the
        caller's hand and did not travel one line down.

The old reader is reproduced here rather than described, and every well-formed
file is put through BOTH: the new one has to agree with it field for field. A
reader that is merely safe and reads different numbers is a reader that breaks
every sound in the game.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "../code/qcommon/jkx_wav_parse.h"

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

/*
============================================================================
THE OLD READER, verbatim from code/client/snd_mem.cpp as it shipped, with
Com_Printf turned into nothing and Com_Error turned into a flag. It is run ONLY
on files this test knows are well formed - it walks off the end of anything else
and that is the point of replacing it.
============================================================================
*/
namespace old {

typedef struct {
	int format, rate, width, channels, samples, dataofs;
} wavinfo_t;

static unsigned char	*data_p;
static unsigned char	*iff_end;
static unsigned char	*last_chunk;
static unsigned char	*iff_data;
static int				iff_chunk_len;

static short GetLittleShort( void )
{
	short val = 0;
	val = *data_p;
	val = (short)( val + ( *(data_p+1) << 8 ) );
	data_p += 2;
	return val;
}

static int GetLittleLong( void )
{
	int val = 0;
	val = *data_p;
	val = val + ( *(data_p+1) << 8 );
	val = val + ( *(data_p+2) << 16 );
	val = val + ( *(data_p+3) << 24 );
	data_p += 4;
	return val;
}

static void FindNextChunk( const char *name )
{
	while ( 1 ) {
		data_p = last_chunk;

		if ( data_p >= iff_end ) {
			data_p = NULL;
			return;
		}

		data_p += 4;
		iff_chunk_len = GetLittleLong();
		if ( iff_chunk_len < 0 ) {
			data_p = NULL;
			return;
		}
		data_p -= 8;
		last_chunk = data_p + 8 + ( ( iff_chunk_len + 1 ) & ~1 );
		if ( !strncmp( (char *)data_p, name, 4 ) )
			return;
	}
}

static void FindChunk( const char *name )
{
	last_chunk = iff_data;
	FindNextChunk( name );
}

static wavinfo_t GetWavinfo( unsigned char *wav, int wavlength )
{
	wavinfo_t	info;
	int			samples;

	memset( &info, 0, sizeof( info ) );

	if ( !wav )
		return info;

	iff_data = wav;
	iff_end = wav + wavlength;

	FindChunk( "RIFF" );
	if ( !( data_p && !strncmp( (char *)data_p + 8, "WAVE", 4 ) ) )
		return info;

	iff_data = data_p + 12;

	FindChunk( "fmt " );
	if ( !data_p )
		return info;
	data_p += 8;
	info.format = GetLittleShort();
	info.channels = GetLittleShort();
	info.rate = GetLittleLong();
	data_p += 4 + 2;
	info.width = GetLittleShort() / 8;

	if ( info.format != 1 )
		return info;

	FindChunk( "data" );
	if ( !data_p )
		return info;

	data_p += 4;
	samples = GetLittleLong() / info.width;
	info.samples = samples;
	info.dataofs = (int)( data_p - wav );

	return info;
}

}	/* namespace old */

/*
============================================================================
BUILDING FILES
============================================================================
*/
typedef std::vector<unsigned char> Bytes;

static void PutId( Bytes &b, const char *id )
{
	for ( int i = 0; i < 4; i++ ) b.push_back( (unsigned char)id[i] );
}

static void Put16( Bytes &b, int v )
{
	b.push_back( (unsigned char)( v & 0xff ) );
	b.push_back( (unsigned char)( ( v >> 8 ) & 0xff ) );
}

static void Put32( Bytes &b, long long v )
{
	unsigned long long u = (unsigned long long)v;
	for ( int i = 0; i < 4; i++ ) b.push_back( (unsigned char)( ( u >> ( 8 * i ) ) & 0xff ) );
}

static void Set32( Bytes &b, size_t at, long long v )
{
	unsigned long long u = (unsigned long long)v;
	for ( int i = 0; i < 4; i++ ) b[at + i] = (unsigned char)( ( u >> ( 8 * i ) ) & 0xff );
}

struct WavSpec {
	const char	*name;
	int			bits;
	int			channels;
	int			rate;
	int			frames;
	int			extraFmtBytes;		/* a WAVEFORMATEX cbSize tail */
	int			junkBefore;			/* a chunk before "fmt " */
	int			junkOdd;			/* that chunk has an odd length, so it pads */
	int			junkBetween;		/* a chunk between "fmt " and "data" */
};

/* Returns the file, and where the data payload starts. */
static Bytes BuildWav( const WavSpec &s, size_t *dataofsOut, int *dataBytesOut )
{
	Bytes		b;
	size_t		riffLenAt;
	int			width = s.bits / 8;
	int			dataBytes = s.frames * s.channels * ( width < 1 ? 1 : width );

	PutId( b, "RIFF" );
	riffLenAt = b.size();
	Put32( b, 0 );
	PutId( b, "WAVE" );

	if ( s.junkBefore ) {
		int len = s.junkOdd ? 5 : 6;
		PutId( b, "LIST" );
		Put32( b, len );
		for ( int i = 0; i < len; i++ ) b.push_back( (unsigned char)( 'a' + i ) );
		if ( len & 1 ) b.push_back( 0 );		/* the pad byte, which the walk has to step over */
	}

	PutId( b, "fmt " );
	Put32( b, 16 + s.extraFmtBytes );
	Put16( b, 1 );										/* PCM */
	Put16( b, s.channels );
	Put32( b, s.rate );
	Put32( b, s.rate * s.channels * width );			/* average bytes per second */
	Put16( b, s.channels * width );						/* block align */
	Put16( b, s.bits );
	for ( int i = 0; i < s.extraFmtBytes; i++ ) b.push_back( 0 );

	if ( s.junkBetween ) {
		PutId( b, "fact" );
		Put32( b, 4 );
		Put32( b, s.frames );
	}

	PutId( b, "data" );
	Put32( b, dataBytes );
	*dataofsOut = b.size();
	for ( int i = 0; i < dataBytes; i++ ) b.push_back( (unsigned char)( i * 7 + 3 ) );

	Set32( b, riffLenAt, (long long)b.size() - 8 );

	*dataBytesOut = dataBytes;
	return b;
}

/*
THE INVARIANT. Asserted on every single file this test accepts, from any source
- built, truncated or mutated. It is the whole promise of the header.
*/
static void Inv( const jkxWavInfo_t &info, int length, const char *where )
{
	CHECK( info.width == 1 || info.width == 2, "%s: width %i", where, info.width );
	CHECK( info.dataofs >= 0, "%s: dataofs %i", where, info.dataofs );
	CHECK( info.samples >= 1, "%s: samples %i", where, info.samples );
	CHECK( (long long)info.dataofs + (long long)info.samples * info.width <= (long long)length,
		"%s: dataofs %i + %i samples of %i > length %i",
		where, info.dataofs, info.samples, info.width, length );
	CHECK( info.rate > 0, "%s: rate %i", where, info.rate );
	CHECK( info.channels >= 1, "%s: channels %i", where, info.channels );
}

/*
A copy in a heap region of EXACTLY the file's size, so that a read one byte past
the end is a fault and not a value somebody never notices.
*/
static jkxWavResult_t ParseExact( const Bytes &b, jkxWavInfo_t *out )
{
	unsigned char	*p = (unsigned char *)malloc( b.size() ? b.size() : 1 );
	jkxWavResult_t	r;

	if ( b.size() ) memcpy( p, &b[0], b.size() );
	r = JKX_WavParse( p, (int)b.size(), out );
	free( p );
	return r;
}

/*
============================================================================
*/
static unsigned int rngState = 0x13579bdfu;

static unsigned int Rnd( void )
{
	rngState = rngState * 1664525u + 1013904223u;
	return rngState;
}

int main( void )
{
	static const WavSpec kGood[] = {
		/* name                bits ch  rate    frames extra junkB odd junkM */
		{ "16 bit mono 22k",     16, 1, 22050,   64,    0,    0,   0,   0 },
		{ "8 bit mono 11k",       8, 1, 11025,   40,    0,    0,   0,   0 },
		{ "16 bit stereo 44k",   16, 2, 44100,   32,    0,    0,   0,   0 },
		{ "fmt with a cbSize",   16, 1, 22050,   16,    2,    0,   0,   0 },
		{ "a LIST before fmt",   16, 1, 22050,   16,    0,    1,   0,   0 },
		{ "an ODD LIST before",  16, 1, 22050,   16,    0,    1,   1,   0 },
		{ "a fact between",       8, 1,  8000,   24,    0,    0,   0,   1 },
		{ "one single sample",   16, 1, 22050,    1,    0,    0,   0,   0 },
	};
	const int nGood = (int)( sizeof( kGood ) / sizeof( kGood[0] ) );

	printf( "wav_parse_test\n" );

	/* ---- the well formed files, and agreement with the shipped reader ---- */
	for ( int i = 0; i < nGood; i++ ) {
		size_t			dataofs;
		int				dataBytes;
		Bytes			b = BuildWav( kGood[i], &dataofs, &dataBytes );
		jkxWavInfo_t	info;
		jkxWavResult_t	r = ParseExact( b, &info );

		CHECK( r == JKX_WAV_OK, "%s: refused, %i", kGood[i].name, (int)r );
		if ( r != JKX_WAV_OK ) continue;

		Inv( info, (int)b.size(), kGood[i].name );
		CHECK( info.rate == kGood[i].rate, "%s: rate %i", kGood[i].name, info.rate );
		CHECK( info.channels == kGood[i].channels, "%s: channels %i", kGood[i].name, info.channels );
		CHECK( info.width == kGood[i].bits / 8, "%s: width %i", kGood[i].name, info.width );
		CHECK( info.dataofs == (int)dataofs, "%s: dataofs %i, wanted %i",
			kGood[i].name, info.dataofs, (int)dataofs );
		CHECK( info.samples == dataBytes / ( kGood[i].bits / 8 ),
			"%s: samples %i", kGood[i].name, info.samples );

		/* AND THE SHIPPED READER AGREES, field for field. */
		Bytes			copy = b;
		old::wavinfo_t	o = old::GetWavinfo( &copy[0], (int)copy.size() );
		CHECK( o.format == info.format, "%s: old format %i vs %i", kGood[i].name, o.format, info.format );
		CHECK( o.rate == info.rate, "%s: old rate %i vs %i", kGood[i].name, o.rate, info.rate );
		CHECK( o.width == info.width, "%s: old width %i vs %i", kGood[i].name, o.width, info.width );
		CHECK( o.channels == info.channels, "%s: old channels %i vs %i", kGood[i].name, o.channels, info.channels );
		CHECK( o.samples == info.samples, "%s: old samples %i vs %i", kGood[i].name, o.samples, info.samples );
		CHECK( o.dataofs == info.dataofs, "%s: old dataofs %i vs %i", kGood[i].name, o.dataofs, info.dataofs );
	}

	/* ---- the four that were measured as faults ---- */
	{
		jkxWavInfo_t	info;
		Bytes			b;

		/* 1. "RIFF" and nothing else. READ of size 1, 0 bytes after a 4-byte
		      region, inside the walk. */
		PutId( b, "RIFF" );
		CHECK( ParseExact( b, &info ) == JKX_WAV_NO_RIFF, "four bytes of RIFF was accepted" );

		/* Every length below a whole RIFF header, for the same reason. */
		for ( int n = 0; n <= 12; n++ ) {
			Bytes		t;
			for ( int k = 0; k < n; k++ ) t.push_back( (unsigned char)"RIFF\0\0\0\0WAVE"[k] );
			jkxWavResult_t r = ParseExact( t, &info );
			if ( n < 12 ) {
				CHECK( r == JKX_WAV_NO_RIFF, "a %i byte file was not refused as NO_RIFF", n );
			} else {
				CHECK( r == JKX_WAV_NO_FMT, "a bare RIFF/WAVE was not refused as NO_FMT" );
			}
		}

		/* 2. bits per sample zero - the division. */
		{
			WavSpec	s = { "zero bits", 16, 1, 22050, 8, 0, 0, 0, 0 };
			size_t	dataofs; int dataBytes;
			Bytes	z = BuildWav( s, &dataofs, &dataBytes );
			/* the bits field is the last two bytes of the 16-byte fmt payload */
			size_t	fmtPayload = 20;
			z[fmtPayload + 14] = 0;
			z[fmtPayload + 15] = 0;
			CHECK( ParseExact( z, &info ) == JKX_WAV_BAD_WIDTH, "zero bits per sample was accepted" );
		}

		/* 3. a chunk length of 0x7fffffff - the signed overflow in the round up
		      to an even boundary, and a cursor that ends up below the buffer. */
		{
			WavSpec	s = { "huge chunk", 16, 1, 22050, 8, 0, 1, 0, 0 };
			size_t	dataofs; int dataBytes;
			Bytes	z = BuildWav( s, &dataofs, &dataBytes );
			Set32( z, 16, 0x7fffffff );		/* the LIST chunk's length */
			jkxWavResult_t r = ParseExact( z, &info );
			CHECK( r == JKX_WAV_NO_FMT, "a chunk claiming 2GB did not end the walk, %i", (int)r );
		}

		/* and the unsigned end of the same thing */
		{
			WavSpec	s = { "0xffffffff chunk", 16, 1, 22050, 8, 0, 1, 0, 0 };
			size_t	dataofs; int dataBytes;
			Bytes	z = BuildWav( s, &dataofs, &dataBytes );
			Set32( z, 16, 0xffffffffLL );
			CHECK( ParseExact( z, &info ) == JKX_WAV_NO_FMT, "a chunk claiming 4GB did not end the walk" );
		}

		/* 4. a data chunk that claims more than the file holds. The old reader
		      passed the claim straight to the caller; this one may accept the
		      file but the invariant has to hold. */
		for ( int over = 1; over <= 200; over += 1 ) {
			WavSpec	s = { "dishonest data", 16, 1, 22050, 8, 0, 0, 0, 0 };
			size_t	dataofs; int dataBytes;
			Bytes	z = BuildWav( s, &dataofs, &dataBytes );
			Set32( z, dataofs - 4, dataBytes + over );
			jkxWavResult_t r = ParseExact( z, &info );
			CHECK( r == JKX_WAV_OK, "a short data chunk was refused outright, over %i", over );
			if ( r == JKX_WAV_OK ) {
				Inv( info, (int)z.size(), "dishonest data" );
				CHECK( info.samples == dataBytes / 2, "clamped to %i samples, wanted %i",
					info.samples, dataBytes / 2 );
			}
		}
	}

	/* ---- a data chunk with nothing behind it at all ---- */
	{
		WavSpec			s = { "empty data", 16, 1, 22050, 0, 0, 0, 0, 0 };
		size_t			dataofs; int dataBytes;
		Bytes			z = BuildWav( s, &dataofs, &dataBytes );
		jkxWavInfo_t	info;
		CHECK( ParseExact( z, &info ) == JKX_WAV_EMPTY, "a data chunk of no samples was accepted" );
	}

	/* ---- the form type is asked about ---- */
	{
		WavSpec			s = { "not WAVE", 16, 1, 22050, 8, 0, 0, 0, 0 };
		size_t			dataofs; int dataBytes;
		Bytes			z = BuildWav( s, &dataofs, &dataBytes );
		jkxWavInfo_t	info;
		z[8] = 'A'; z[9] = 'V'; z[10] = 'I'; z[11] = ' ';
		CHECK( ParseExact( z, &info ) == JKX_WAV_NOT_WAVE, "an AVI RIFF was read as a sound" );
	}

	/* ---- not PCM, and a rate of nothing ---- */
	{
		WavSpec			s = { "adpcm", 16, 1, 22050, 8, 0, 0, 0, 0 };
		size_t			dataofs; int dataBytes;
		Bytes			z = BuildWav( s, &dataofs, &dataBytes );
		jkxWavInfo_t	info;
		z[20] = 2; z[21] = 0;
		CHECK( ParseExact( z, &info ) == JKX_WAV_NOT_PCM, "an ADPCM file was read as PCM" );

		Bytes			y = BuildWav( s, &dataofs, &dataBytes );
		Set32( y, 24, 0 );
		CHECK( ParseExact( y, &info ) == JKX_WAV_BAD_RATE, "a rate of zero was accepted" );

		Bytes			x = BuildWav( s, &dataofs, &dataBytes );
		x[22] = 0; x[23] = 0;
		CHECK( ParseExact( x, &info ) == JKX_WAV_BAD_CHANNELS, "a file of no channels was accepted" );

		/* a fmt chunk that does not hold its own sixteen bytes */
		Bytes			w = BuildWav( s, &dataofs, &dataBytes );
		Set32( w, 16, 12 );
		CHECK( ParseExact( w, &info ) == JKX_WAV_SHORT_FMT, "a twelve byte fmt chunk was read as sixteen" );
	}

	/* ---- every truncation of every good file ---- */
	{
		int accepted = 0, refused = 0;

		for ( int i = 0; i < nGood; i++ ) {
			size_t	dataofs; int dataBytes;
			Bytes	b = BuildWav( kGood[i], &dataofs, &dataBytes );

			for ( size_t n = 0; n <= b.size(); n++ ) {
				Bytes			t( b.begin(), b.begin() + n );
				jkxWavInfo_t	info;
				jkxWavResult_t	r = ParseExact( t, &info );

				if ( r == JKX_WAV_OK ) {
					accepted++;
					Inv( info, (int)n, "truncation" );
					/* a truncated sound is SHORTER, never longer */
					CHECK( info.samples <= dataBytes / info.width,
						"truncation to %i gave %i samples, whole file has %i",
						(int)n, info.samples, dataBytes / info.width );
				} else {
					refused++;
				}
			}
		}
		printf( "  truncations: %i accepted, %i refused\n", accepted, refused );
		CHECK( accepted > 0 && refused > 0, "truncation swept only one way" );
	}

	/* ---- forty thousand byte mutations, under asan and ubsan ---- */
	{
		size_t	dataofs; int dataBytes;
		Bytes	seedA = BuildWav( kGood[0], &dataofs, &dataBytes );
		Bytes	seedB = BuildWav( kGood[5], &dataofs, &dataBytes );
		int		survived = 0;

		for ( int n = 0; n < 40000; n++ ) {
			Bytes	b = ( n & 1 ) ? seedB : seedA;
			int		hits = 1 + (int)( Rnd() % 3 );

			for ( int h = 0; h < hits; h++ ) {
				b[ Rnd() % b.size() ] = (unsigned char)( Rnd() & 0xff );
			}

			jkxWavInfo_t	info;
			if ( ParseExact( b, &info ) == JKX_WAV_OK ) {
				survived++;
				Inv( info, (int)b.size(), "mutation" );
			}
		}
		printf( "  mutations: %i of 40000 still parse\n", survived );
		CHECK( survived > 1000, "almost nothing survived mutation - the reader is refusing everything" );
		CHECK( survived < 39000, "almost everything survived mutation - the reader is refusing nothing" );
	}

	/* ---- every refusal has a reason, and no two share one ---- */
	{
		static const jkxWavResult_t kAll[] = {
			JKX_WAV_OK, JKX_WAV_NO_RIFF, JKX_WAV_NOT_WAVE, JKX_WAV_NO_FMT,
			JKX_WAV_SHORT_FMT, JKX_WAV_NOT_PCM, JKX_WAV_BAD_WIDTH,
			JKX_WAV_BAD_RATE, JKX_WAV_BAD_CHANNELS, JKX_WAV_NO_DATA,
			JKX_WAV_EMPTY
		};
		const int n = (int)( sizeof( kAll ) / sizeof( kAll[0] ) );

		for ( int i = 0; i < n; i++ ) {
			const char *a = JKX_WavReason( kAll[i] );
			CHECK( a != 0 && a[0] != 0, "result %i has no reason", (int)kAll[i] );
			for ( int j = i + 1; j < n; j++ ) {
				CHECK( strcmp( a, JKX_WavReason( kAll[j] ) ) != 0,
					"results %i and %i share a reason: %s", (int)kAll[i], (int)kAll[j], a );
			}
		}
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
