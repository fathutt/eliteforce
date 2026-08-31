/*
The reader of .sp files, which had no test and could not have one.

The .sp files of a retail install are the only copy of Outcast's English text
anybody has, and a mod can put its own beside them, so every byte this sees came
from outside. It was a static function inside a file that includes server.h.

TWO KINDS OF CHECK, and the second is why the first is not enough. "The reader
agrees with itself" is not a claim: a reader that threw every escape away would
round-trip its own output perfectly. So the format is asserted case by case -
indentation, CRLF, the four escapes, a newline inside quotes, trailing space
trimmed off an unquoted value and NOT off a quoted one - and then forty thousand
mutations go through it under the sanitizers.

EVERY BUFFER IS ALLOCATED TO EXACTLY ITS SIZE ON THE HEAP. That is not tidiness:
the mutation that writes the terminator one byte past the end came back GREEN
when the harness handed it &std::string[0], because a std::string of size n owns
n+1 bytes for its own terminator and the overrun landed inside the string. A
sanitizer that cannot see the fault it is switched on for is worse than none -
the run is green either way.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "../code/qcommon/jkx_sp_parse.h"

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

struct Line {
	std::string	word;
	std::string	rest;
};

/*
The whole file, read line by line, WITH EVERY BUFFER EXACTLY ITS OWN SIZE on the
heap. See the note at the top: this is what makes an off-by-one a fault.
*/
static std::vector<Line> ReadAll( const std::string &text,
	size_t wordSize = 64, size_t restSize = 8192 )
{
	char				*file = (char *)malloc( text.size() ? text.size() : 1 );
	char				*word = (char *)malloc( wordSize );
	char				*rest = (char *)malloc( restSize );
	const char			*pos, *end;
	std::vector<Line>	lines;

	if ( text.size() ) memcpy( file, text.data(), text.size() );
	pos = file;
	end = file + text.size();

	while ( JKX_SpReadLine( pos, end, word, wordSize, rest, restSize ) ) {
		Line l;
		l.word = word;
		l.rest = rest;
		lines.push_back( l );
	}

	free( rest );
	free( word );
	free( file );
	return lines;
}

static unsigned rng = 0x7f4a7c15u;
static unsigned Rnd( void ) { rng = rng * 1664525u + 1013904223u; return rng; }

int main( void )
{
	printf( "sp_parse_test\n" );

	/* ---- a .sp file of the shape a retail one has ---- */
	{
		std::string text =
			"VERSION 1\n"
			"CONFIG W:\\STRINGED\\CONFIG.SPC\n"
			"FILENOTES \"\"\n"
			"REFERENCE INGAME_TEXT\n"
			"NOTES \"\"\n"
			"LANG_ENGLISH \"Some text\"\n"
			"ENDMARKER\n";
		std::vector<Line> lines = ReadAll( text );

		CHECK( lines.size() == 7, "seven lines came back as %i", (int)lines.size() );
		if ( lines.size() == 7 ) {
			CHECK( lines[0].word == "VERSION" && lines[0].rest == "1",
				"[%s][%s]", lines[0].word.c_str(), lines[0].rest.c_str() );
			CHECK( lines[2].word == "FILENOTES" && lines[2].rest == "",
				"an empty quoted value came back as [%s]", lines[2].rest.c_str() );
			CHECK( lines[5].word == "LANG_ENGLISH" && lines[5].rest == "Some text",
				"a quoted value came back as [%s]", lines[5].rest.c_str() );
			CHECK( lines[6].word == "ENDMARKER" && lines[6].rest == "",
				"the end marker came back as [%s][%s]",
				lines[6].word.c_str(), lines[6].rest.c_str() );
		}
	}

	/* ---- INDENTATION, which every retail entry has ----

	A reader that kept the leading tab would file every line under a key that
	starts with one.
	*/
	{
		std::vector<Line> lines = ReadAll( "\tREFERENCE INGAME_TEXT\n    NOTES \"x\"\n" );

		CHECK( lines.size() == 2, "two indented lines came back as %i", (int)lines.size() );
		if ( lines.size() == 2 ) {
			CHECK( lines[0].word == "REFERENCE", "a tab stayed on the word: [%s]",
				lines[0].word.c_str() );
			CHECK( lines[1].word == "NOTES" && lines[1].rest == "x",
				"spaces stayed on the word: [%s]", lines[1].word.c_str() );
		}
	}

	/* ---- CRLF ---- */
	{
		std::string lf = "A 1\nB \"two\"\nC 3\n";
		std::string crlf = "A 1\r\nB \"two\"\r\nC 3\r\n";
		std::vector<Line> a = ReadAll( lf ), b = ReadAll( crlf );

		CHECK( a.size() == b.size(), "LF gave %i lines, CRLF gave %i",
			(int)a.size(), (int)b.size() );
		for ( size_t i = 0; i < a.size() && i < b.size(); i++ ) {
			CHECK( a[i].word == b[i].word && a[i].rest == b[i].rest,
				"line %i differs: [%s][%s] against [%s][%s]", (int)i,
				a[i].word.c_str(), a[i].rest.c_str(),
				b[i].word.c_str(), b[i].rest.c_str() );
		}
	}

	/* ---- the escapes ---- */
	{
		std::vector<Line> lines = ReadAll(
			"A \"a\\nb\"\n"
			"B \"a\\tb\"\n"
			"C \"a\\\"b\"\n"
			"D \"a\\\\b\"\n" );

		CHECK( lines.size() == 4, "four escaped lines came back as %i", (int)lines.size() );
		if ( lines.size() == 4 ) {
			CHECK( lines[0].rest == "a\nb", "\\n came back as [%s]", lines[0].rest.c_str() );
			CHECK( lines[1].rest == "a\tb", "\\t came back as [%s]", lines[1].rest.c_str() );
			CHECK( lines[2].rest == "a\"b", "an escaped quote came back as [%s]",
				lines[2].rest.c_str() );
			CHECK( lines[3].rest == "a\\b", "an escaped backslash came back as [%s]",
				lines[3].rest.c_str() );
		}
	}

	/* ---- a newline INSIDE the quotes, which the English text has ---- */
	{
		std::vector<Line> lines = ReadAll( "A \"one\ntwo\"\nB 2\n" );

		CHECK( lines.size() == 2, "a value across two lines came back as %i lines",
			(int)lines.size() );
		if ( lines.size() == 2 ) {
			CHECK( lines[0].rest == "one\ntwo", "it came back as [%s]", lines[0].rest.c_str() );
			CHECK( lines[1].word == "B", "the line after it is [%s]", lines[1].word.c_str() );
		}
	}

	/* ---- trailing space, off an unquoted value and NOT off a quoted one ---- */
	{
		std::vector<Line> lines = ReadAll( "COUNT 47   \nA \"x   \"\n" );

		CHECK( lines.size() == 2, "two lines came back as %i", (int)lines.size() );
		if ( lines.size() == 2 ) {
			CHECK( lines[0].rest == "47", "an unquoted value kept its space: [%s]",
				lines[0].rest.c_str() );
			CHECK( lines[1].rest == "x   ", "a quoted value lost its space: [%s]",
				lines[1].rest.c_str() );
		}
	}

	/* ---- and the broken files ---- */
	{
		CHECK( ReadAll( "" ).empty(), "an empty file gave lines" );
		CHECK( ReadAll( "\n\n\n" ).empty(), "a file of newlines gave lines" );
		CHECK( ReadAll( "   \t  " ).empty(), "a file of whitespace gave lines" );

		/* an unclosed quote runs to the end and stops there */
		std::vector<Line> unclosed = ReadAll( "A \"never closed\n" );
		CHECK( unclosed.size() == 1, "an unclosed quote gave %i lines",
			(int)unclosed.size() );

		/* a backslash as the last byte of the file */
		std::vector<Line> trailing = ReadAll( "A \"x\\" );
		CHECK( trailing.size() == 1, "a trailing backslash gave %i lines",
			(int)trailing.size() );

		/* a word and then nothing */
		std::vector<Line> bare = ReadAll( "ENDMARKER" );
		CHECK( bare.size() == 1 && bare[0].word == "ENDMARKER" && bare[0].rest == "",
			"a bare word at the end of the file came back wrong" );
	}

	/* ---- THE BUFFER BOUNDARY, and the number written down first was wrong ----

	Eight bytes of buffer hold SEVEN characters and a terminator, because the
	reader's test is `n < wordSize - 1`. This was written as eight before the
	run and the test said otherwise.
	*/
	{
		/* From one and not from nothing: a line that begins with a space has
		   its first token AFTER it, so a word of length nought is not a thing a
		   file can contain. Written as nought first, and the test said so. */
		for ( size_t wordSize = 2; wordSize <= 16; wordSize++ ) {
			for ( int n = 1; n <= 20; n++ ) {
				std::string			name( n, 'w' );
				std::vector<Line>	lines = ReadAll( name + " 1\n", wordSize );

				CHECK( lines.size() == 1, "a word of %i gave %i lines", n, (int)lines.size() );
				if ( lines.empty() ) continue;

				size_t want = (size_t)n < wordSize - 1 ? (size_t)n : wordSize - 1;
				CHECK( lines[0].word.size() == want,
					"a word of %i in a %i-byte buffer came back as %i, wanted %i",
					n, (int)wordSize, (int)lines[0].word.size(), (int)want );
			}
		}

		/* the same for the value */
		for ( size_t restSize = 2; restSize <= 16; restSize++ ) {
			for ( int n = 0; n <= 20; n++ ) {
				std::string			value( n, 'v' );
				std::vector<Line>	lines = ReadAll( "A \"" + value + "\"\n", 64, restSize );

				CHECK( lines.size() == 1, "a value of %i gave %i lines", n, (int)lines.size() );
				if ( lines.empty() ) continue;

				size_t want = (size_t)n < restSize - 1 ? (size_t)n : restSize - 1;
				CHECK( lines[0].rest.size() == want,
					"a value of %i in a %i-byte buffer came back as %i, wanted %i",
					n, (int)restSize, (int)lines[0].rest.size(), (int)want );
			}
		}
	}

	/* ---- forty thousand mutations of a package ---- */
	{
		std::string seed =
			"VERSION 1\n"
			"CONFIG W:\\STRINGED\\CONFIG.SPC\n"
			"FILENOTES \"\"\n"
			"REFERENCE FIRST\n"
			"LANG_ENGLISH \"The first line of text\"\n"
			"REFERENCE SECOND\n"
			"LANG_ENGLISH \"A second, with an \\\"escape\\\" in it\"\n"
			"ENDMARKER\n";
		int lines = 0;

		for ( int n = 0; n < 40000; n++ ) {
			std::string	text = seed;
			int			hits = 1 + (int)( Rnd() % 3 );

			for ( int k = 0; k < hits; k++ ) {
				text[ Rnd() % text.size() ] = (char)( Rnd() & 0xff );
			}
			lines += (int)ReadAll( text, 8, 32 ).size();
		}
		printf( "  40000 mutated package(s): %i line(s) read, none outside a buffer\n", lines );
		CHECK( lines > 40000, "only %i lines came out of 40000 files", lines );
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
