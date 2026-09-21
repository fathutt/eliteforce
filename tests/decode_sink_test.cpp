/*
What a picture decoder says when it is not allowed to speak - LOAD-01.

WHAT THIS FILE IS FOR. The decoders are moving onto worker threads, and a worker
must not touch the console: Com_Printf writes into one shared buffer with no
lock, and a malformed .png on two threads at once is a corruption nobody will
ever reproduce on purpose. So a decode off the main thread writes its complaints
into a buffer of its own and the main thread replays them.

That buffer is where the subtlety is, and all of it is in the encoding:

  THE LEVEL IS STORED PLUS ONE, because PRINT_ALL is nought and a nought byte is
  what ends the buffer. Stored as it comes, the commonest level in the engine
  would terminate the buffer in front of its own message, and everything after
  it would be silently gone - a diagnostic that loses exactly the messages that
  matter most and says nothing about it.

  A RECORD THAT DOES NOT FIT IS DROPPED WHOLE, and counted. Half a message is
  worse than no message: it reads as a complete sentence about something else.

  THE READER STOPS AT THE END, not at the size, and the end is the nought byte
  the writer leaves. So a buffer that was never written to has no records in it
  rather than one made of whatever was on the stack.

None of this needs the engine, so none of it is here: the header under test
includes string.h and nothing else, which is the whole reason it is a separate
header rather than three static functions inside tr_image_decode.cpp.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/render/vulkan/df3_decode_sink.h"

// The engine's levels, by value, so that this test is about the same numbers
// the renderer passes in. PRINT_ALL being nought is the point of the exercise.
#define	T_PRINT_ALL			0
#define	T_PRINT_DEVELOPER	1
#define	T_PRINT_WARNING		2
#define	T_PRINT_ERROR		3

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

// Reads everything back out, so that the checks are about what a reader sees
// rather than about the bytes.
#define	MAX_READ	16

typedef struct {
	int			count;
	int			level[MAX_READ];
	const char	*text[MAX_READ];
} readback_t;

static void readAll( const char *buf, readback_t *out )
{
	const char	*next;
	int			level = -999;
	const char	*text;

	out->count = 0;

	for ( text = DF3_SinkFirst( buf, &level, &next );
		  text != NULL && out->count < MAX_READ;
		  text = DF3_SinkFirst( next, &level, &next ) ) {
		out->level[out->count] = level;
		out->text[out->count] = text;
		out->count++;
	}
}

int main( void )
{
	char			buf[256];
	df3DecodeSink_t	s;
	readback_t		r;
	int				i;

	// AN EMPTY SINK READS AS NOTHING. Not as one record of rubbish: the buffer
	// is deliberately filled with something that is not nought first, because
	// that is the state a stack buffer arrives in.
	memset( buf, 'x', sizeof( buf ) );
	DF3_SinkBegin( &s, buf, (int)sizeof( buf ) );
	CHECK( DF3_SinkDropped( &s ) == 0, "an empty sink dropped something" );
	// Read WITHOUT anything closing it: the buffer has to be legible the moment
	// Begin returns, because the thread that owns it can die between here and
	// the end of the decode and the main thread will still read it.
	readAll( buf, &r );
	CHECK( r.count == 0, "an empty sink read back %d record(s)", r.count );
	CHECK( buf[0] == '\0', "Begin left the buffer unterminated" );

	// ONE RECORD AT EVERY LEVEL, INCLUDING NOUGHT. The level that comes back is
	// the level that went in - this is the whole reason for the plus one.
	{
		const int levels[4] = { T_PRINT_ALL, T_PRINT_DEVELOPER,
								T_PRINT_WARNING, T_PRINT_ERROR };

		for ( i = 0; i < 4; i++ ) {
			memset( buf, 'x', sizeof( buf ) );
			DF3_SinkBegin( &s, buf, (int)sizeof( buf ) );
			CHECK( DF3_SinkAdd( &s, levels[i], "a message\n" ) == 1,
				"level %d was not stored", levels[i] );
			DF3_SinkDropped( &s );

			readAll( buf, &r );
			CHECK( r.count == 1, "level %d read back %d record(s)", levels[i], r.count );
			if ( r.count == 1 ) {
				CHECK( r.level[0] == levels[i],
					"level %d came back as %d", levels[i], r.level[0] );
				CHECK( strcmp( r.text[0], "a message\n" ) == 0,
					"level %d came back as \"%s\"", levels[i], r.text[0] );
			}
		}
	}

	// THE MUTATION THIS TEST EXISTS FOR. If the level were stored as it comes,
	// a PRINT_ALL record would end the buffer and everything after it would be
	// lost. Three records, the first at nought, all three must come back - and
	// in order, because the order is what makes a decoder's complaints readable.
	memset( buf, 'x', sizeof( buf ) );
	DF3_SinkBegin( &s, buf, (int)sizeof( buf ) );
	CHECK( DF3_SinkAdd( &s, T_PRINT_ALL, "first\n" ) == 1, "first not stored" );
	CHECK( DF3_SinkAdd( &s, T_PRINT_ERROR, "second\n" ) == 1, "second not stored" );
	CHECK( DF3_SinkAdd( &s, T_PRINT_ALL, "third\n" ) == 1, "third not stored" );
	DF3_SinkDropped( &s );

	readAll( buf, &r );
	CHECK( r.count == 3, "three records read back as %d", r.count );
	if ( r.count == 3 ) {
		CHECK( strcmp( r.text[0], "first\n" ) == 0, "record 0 is \"%s\"", r.text[0] );
		CHECK( strcmp( r.text[1], "second\n" ) == 0, "record 1 is \"%s\"", r.text[1] );
		CHECK( strcmp( r.text[2], "third\n" ) == 0, "record 2 is \"%s\"", r.text[2] );
		CHECK( r.level[0] == T_PRINT_ALL, "record 0 level %d", r.level[0] );
		CHECK( r.level[1] == T_PRINT_ERROR, "record 1 level %d", r.level[1] );
		CHECK( r.level[2] == T_PRINT_ALL, "record 2 level %d", r.level[2] );
	}

	// A RECORD THAT DOES NOT FIT IS REFUSED WHOLE, and what was already stored
	// is still readable. The sink is sized so that the first fits and the
	// second cannot.
	{
		char	small[16];

		memset( small, 'x', sizeof( small ) );
		DF3_SinkBegin( &s, small, (int)sizeof( small ) );
		CHECK( DF3_SinkAdd( &s, T_PRINT_ALL, "12345678\n" ) == 1,
			"nine bytes did not fit in sixteen" );
		CHECK( DF3_SinkAdd( &s, T_PRINT_ALL, "another message\n" ) == 0,
			"a message that cannot fit was accepted" );
		CHECK( DF3_SinkDropped( &s ) == 1, "the drop was not counted" );

		readAll( small, &r );
		CHECK( r.count == 1, "after a drop, %d record(s) read back", r.count );
		if ( r.count == 1 ) {
			CHECK( strcmp( r.text[0], "12345678\n" ) == 0,
				"the surviving record is \"%s\"", r.text[0] );
		}
	}

	// EXACTLY FULL IS NOT OVERFULL, and one byte more is. The boundary is
	// checked by construction rather than by eye: a record costs one byte of
	// level, the text, and its terminator, and the buffer must also hold the
	// terminator of the record that would follow.
	{
		char	tight[8];
		int		stored;

		// 1 + 5 + 1 + 1 = 8, into 8. Exactly full, and the last of those bytes
		// is the terminator of the record that would come next - so the buffer
		// is legible with no room left in it.
		DF3_SinkBegin( &s, tight, (int)sizeof( tight ) );
		stored = DF3_SinkAdd( &s, T_PRINT_ALL, "abcde" );
		CHECK( stored == 1, "five characters did not fit in eight bytes" );
		DF3_SinkDropped( &s );
		readAll( tight, &r );
		CHECK( r.count == 1 && strcmp( r.text[0], "abcde" ) == 0,
			"an exactly full sink is not legible: %d record(s)", r.count );

		// 1 + 6 + 1 + 1 = 9, into 8 - one too many.
		DF3_SinkBegin( &s, tight, (int)sizeof( tight ) );
		stored = DF3_SinkAdd( &s, T_PRINT_ALL, "abcdef" );
		CHECK( stored == 0, "six characters fitted in eight bytes and should not" );
	}

	// A SINK WITH NO BUFFER SWALLOWS EVERYTHING AND SAYS SO. That is the state
	// of the sink on the main thread, where the caller prints directly instead.
	DF3_SinkBegin( &s, NULL, 0 );
	CHECK( DF3_SinkAdd( &s, T_PRINT_ALL, "nowhere to go\n" ) == 0,
		"a sink with no buffer accepted a record" );
	CHECK( DF3_SinkDropped( &s ) == 1, "a sink with no buffer lost the count" );

	// AND A LEVEL THAT WOULD NOT SURVIVE THE ROUND TRIP IS REFUSED rather than
	// truncated into somebody else's level.
	DF3_SinkBegin( &s, buf, (int)sizeof( buf ) );
	CHECK( DF3_SinkAdd( &s, -1, "negative\n" ) == 0, "level -1 was accepted" );
	CHECK( DF3_SinkAdd( &s, 255, "too big\n" ) == 0, "level 255 was accepted" );
	CHECK( DF3_SinkAdd( &s, 254, "the last one that fits\n" ) == 1,
		"level 254 was refused" );
	DF3_SinkDropped( &s );
	readAll( buf, &r );
	CHECK( r.count == 1 && r.level[0] == 254,
		"the highest usable level did not survive: %d record(s)", r.count );

	// THE READER STOPS AT THE END, and the end is the writer's nought byte, not
	// the size of the buffer. Everything past it is left over from before.
	memset( buf, 'z', sizeof( buf ) );
	DF3_SinkBegin( &s, buf, (int)sizeof( buf ) );
	DF3_SinkAdd( &s, T_PRINT_WARNING, "only this one\n" );
	DF3_SinkDropped( &s );
	// scribble past the terminator, the way a reused buffer would be dirty
	memset( buf + s.used + 1, 'z', sizeof( buf ) - (size_t)s.used - 1 );
	readAll( buf, &r );
	CHECK( r.count == 1, "the reader ran past the end: %d record(s)", r.count );

	printf( "decode sink: %d check(s), %d failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
