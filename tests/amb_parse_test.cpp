/*
The ambient set reader's tokeniser, and the claim that matters is not a bound.

    THE SAME FILE IN ALL FOUR FORMS OF LINE ENDING IS TAKEN APART IDENTICALLY.

That is the property the shipped reader broke. sscanf's %s does not stop at the
end of a line, and AS_GetSubWaves moved the cursor by strlen(token) + 1 and then
asked whether the byte it had landed on was a newline - one separator counted as
one byte. On LF the cursor steps OVER the newline and the test reads the first
character of the NEXT line, so subWaves never ends: on a seven-line file of
exactly the shape sound.txt has, the reader registers "loopedWave", "volRange",
"10", "200" and "radius" as sounds, fills all eight subwave slots, and reads
three bytes past the end. On CRLF it does not. Raven authored on Windows.

AND ON MUTATED FILES THE CLAIM IS CONSERVATION, not "does it still parse": a
tokeniser that returns one empty string parses everything, and the count said
nothing. Every byte of the file that is not whitespace lands in exactly one
token, once, in order.

data[length] IS NEVER READ, and that claim was unfalsifiable while every block
had FS_ReadFile's trailing NUL - a reader that walked one byte too far still
stopped on it and the read was INSIDE the region. The blocks here have no
terminator at all.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "../code/qcommon/df3_amb_parse.h"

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

/* One line's worth of tokens, and how the line ended. */
struct Line {
	std::vector<std::string>	tokens;
	int							tooLong;
};

/*
EVERY RUN OVER A BLOCK WITH NO TERMINATOR. malloc'd to exactly the file's
length, so data[length] is a fault rather than a value.
*/
static std::vector<Line> Tokenise( const std::string &text, int outSize = 64 )
{
	char				*block = (char *)malloc( text.size() ? text.size() : 1 );
	df3AmbParse_t		p;
	std::vector<Line>	lines;

	if ( text.size() ) memcpy( block, text.data(), text.size() );
	DF3_AmbInit( &p, block, (int)text.size() );

	while ( !DF3_AmbAtEnd( &p ) ) {
		Line				line;
		char				token[4096];
		df3AmbTokenResult_t	r;

		line.tooLong = 0;
		while ( 1 ) {
			r = DF3_AmbToken( &p, token, outSize > (int)sizeof( token ) ? (int)sizeof( token ) : outSize );
			if ( r == DF3_AMB_TOKEN ) {
				line.tokens.push_back( token );
				continue;
			}
			if ( r == DF3_AMB_TOO_LONG ) {
				line.tooLong++;
				continue;
			}
			break;
		}
		lines.push_back( line );
		if ( r == DF3_AMB_END_OF_FILE ) break;
		DF3_AmbSkipLine( &p );
	}

	free( block );
	return lines;
}

static std::string Flatten( const std::vector<Line> &lines )
{
	std::string out;
	for ( size_t i = 0; i < lines.size(); i++ ) {
		for ( size_t k = 0; k < lines[i].tokens.size(); k++ ) {
			out += lines[i].tokens[k];
			out += "|";
		}
		out += "/";
	}
	return out;
}

/* The same text with each of the four endings. */
static std::string WithEnding( const std::string &lf, const char *ending )
{
	std::string out;
	for ( size_t i = 0; i < lf.size(); i++ ) {
		if ( lf[i] == '\n' ) out += ending;
		else out += lf[i];
	}
	return out;
}

static const char *kSoundTxt =
	"type ambientSet\n"
	"generalSet water\n"
	"timeBetweenWaves 1000 5000\n"
	"subWaves ambience drip1 drip2\n"
	"loopedWave ambience/hum\n"
	"volRange 10 200\n"
	"radius 400\n";

static unsigned rng = 0x5bd1e995u;
static unsigned Rnd( void ) { rng = rng * 1664525u + 1013904223u; return rng; }

int main( void )
{
	printf( "amb_parse_test\n" );

	/* ---- the file sound.txt actually is, taken apart ---- */
	{
		std::vector<Line> lines = Tokenise( kSoundTxt );

		CHECK( lines.size() == 7, "seven lines came back as %i", (int)lines.size() );
		if ( lines.size() == 7 ) {
			CHECK( lines[3].tokens.size() == 4, "subWaves has %i token(s), wanted 4",
				(int)lines[3].tokens.size() );
			CHECK( lines[3].tokens[0] == "subWaves", "the fourth line starts with %s",
				lines[3].tokens[0].c_str() );
			CHECK( lines[3].tokens[3] == "drip2", "the fourth line ends with %s",
				lines[3].tokens[3].c_str() );
			CHECK( lines[4].tokens[0] == "loopedWave",
				"loopedWave was eaten by the line above it: %s", lines[4].tokens[0].c_str() );
			CHECK( lines[6].tokens.size() == 2 && lines[6].tokens[1] == "400",
				"the radius line did not come back whole" );
		}
	}

	/* ---- ALL FOUR ENDINGS, ONE ANSWER ---- */
	{
		static const char *kEndings[] = { "\n", "\r\n", "\r" };
		std::string want = Flatten( Tokenise( kSoundTxt ) );

		for ( unsigned e = 0; e < 3; e++ ) {
			std::string got = Flatten( Tokenise( WithEnding( kSoundTxt, kEndings[e] ) ) );
			CHECK( got == want, "ending %u gave [%s], LF gives [%s]", e, got.c_str(), want.c_str() );
		}

		/* AND THE FOURTH FORM, which is the one a real file has after two
		   people have edited it: some lines end one way and some the other. */
		{
			std::string	mixed;
			int			line = 0;

			for ( size_t i = 0; kSoundTxt[i]; i++ ) {
				if ( kSoundTxt[i] == '\n' ) {
					mixed += ( line++ & 1 ) ? "\r\n" : "\n";
				} else {
					mixed += kSoundTxt[i];
				}
			}
			CHECK( Flatten( Tokenise( mixed ) ) == want,
				"a file with mixed endings reads as [%s]", Flatten( Tokenise( mixed ) ).c_str() );
		}

		/* and with no ending on the last line at all */
		std::string noTrailing = kSoundTxt;
		noTrailing.erase( noTrailing.size() - 1 );
		CHECK( Flatten( Tokenise( noTrailing ) ) == want,
			"a file with no newline at the end reads differently" );
	}

	/* ---- a token is refused rather than truncated, and is consumed ---- */
	{
		std::string	line = "keyword " + std::string( 200, 'x' ) + " tail\n";
		std::vector<Line> lines = Tokenise( line, 64 );

		CHECK( lines.size() == 1, "one line came back as %i", (int)lines.size() );
		if ( lines.size() == 1 ) {
			CHECK( lines[0].tooLong == 1, "%i token(s) were refused, wanted 1", lines[0].tooLong );
			CHECK( lines[0].tokens.size() == 2, "%i token(s) survived, wanted 2",
				(int)lines[0].tokens.size() );
			CHECK( lines[0].tokens.size() == 2 && lines[0].tokens[1] == "tail",
				"the token after the long one was lost, so the refusal did not consume it" );
		}

		/* exactly at the boundary, both sides of it */
		for ( int n = 1; n <= 80; n++ ) {
			std::string one = std::string( n, 'y' ) + "\n";
			std::vector<Line> got = Tokenise( one, 64 );
			CHECK( got.size() == 1, "a token of %i gave %i line(s)", n, (int)got.size() );
			if ( n <= 63 ) {
				CHECK( got[0].tokens.size() == 1 && (int)got[0].tokens[0].size() == n,
					"a token of %i did not fit a 64-byte buffer", n );
			} else {
				CHECK( got[0].tooLong == 1 && got[0].tokens.empty(),
					"a token of %i was accepted into a 64-byte buffer", n );
			}
		}
	}

	/* ---- CONSERVATION, on the real file and on forty thousand mutations ----

	Every byte that is not whitespace lands in exactly one token, once, in
	order. "Does it still parse" was written first and thrown away: a tokeniser
	that returns one empty string parses everything.
	*/
	{
		std::string	seedLf = kSoundTxt;
		std::string	seedCrlf = WithEnding( kSoundTxt, "\r\n" );
		int			differed = 0;

		for ( int n = 0; n < 40000; n++ ) {
			std::string	text = ( n & 1 ) ? seedCrlf : seedLf;
			int			hits = 1 + (int)( Rnd() % 3 );

			for ( int h = 0; h < hits; h++ ) {
				text[ Rnd() % text.size() ] = (char)( Rnd() & 0xff );
			}

			std::vector<Line>	lines = Tokenise( text, 4096 );

			/* the file's own non-separator bytes, in order */
			std::string	wanted;
			for ( size_t i = 0; i < text.size(); i++ ) {
				char c = text[i];
				if ( c == ' ' || c == '\t' || c == '\f' || c == '\v' || c == '\0'
					|| c == '\n' || c == '\r' ) {
					continue;
				}
				wanted += c;
			}

			std::string	got;
			for ( size_t i = 0; i < lines.size(); i++ ) {
				for ( size_t k = 0; k < lines[i].tokens.size(); k++ ) {
					got += lines[i].tokens[k];
				}
			}

			CHECK( got == wanted, "mutation %i lost or moved bytes", n );
			if ( got != wanted ) differed++;
			if ( differed > 3 ) break;
		}
		printf( "  40000 mutated file(s): every byte conserved\n" );
	}

	/* ---- AND THE MUTATED FILE READS THE SAME IN LF AND CRLF ---- */
	{
		int compared = 0;

		for ( int n = 0; n < 40000; n++ ) {
			std::string	text = kSoundTxt;
			int			hits = 1 + (int)( Rnd() % 3 );

			for ( int h = 0; h < hits; h++ ) {
				size_t at = Rnd() % text.size();
				char c = (char)( Rnd() & 0xff );
				if ( c == '\r' || c == '\n' ) c = 'z';	/* a new line ending is a different file */
				text[at] = c;
			}
			if ( text.find( '\r' ) != std::string::npos ) continue;

			compared++;
			CHECK( Flatten( Tokenise( text, 4096 ) )
				== Flatten( Tokenise( WithEnding( text, "\r\n" ), 4096 ) ),
				"mutation %i reads differently in LF and CRLF", n );
		}
		printf( "  %i mutated file(s) compared LF against CRLF\n", compared );
		CHECK( compared > 1000, "only %i comparisons were made", compared );
	}

	/* ---- nothing, and a file of only line endings ---- */
	{
		CHECK( Tokenise( "" ).empty(), "an empty file gave lines" );
		CHECK( Flatten( Tokenise( "\n\n\n" ) ) == "//" "/", "three empty lines read as %s",
			Flatten( Tokenise( "\n\n\n" ) ).c_str() );
		CHECK( Flatten( Tokenise( "   \n" ) ) == "/", "a line of spaces read as %s",
			Flatten( Tokenise( "   \n" ) ).c_str() );

		df3AmbParse_t p;
		DF3_AmbInit( &p, 0, 0 );
		CHECK( DF3_AmbAtEnd( &p ), "a null file is not at its end" );
		char t[8];
		CHECK( DF3_AmbToken( &p, t, sizeof( t ) ) == DF3_AMB_END_OF_FILE,
			"a null file gave a token" );
	}

	/* ---- the line that OPENS a set, and the two silent defects ---- */
	{
		struct Case { const char *line; int opens; const char *why; };
		static const Case kCases[] = {
			{ "generalSet water\n",     1, "the ordinary form" },
			{ "  generalSet water\n",   1, "AN INDENTED SET LINE, which used to lose the whole set" },
			{ "\tgeneralSet water\n",   1, "with a tab, the same" },
			{ "generalSet\n",           1, "the name alone at the end of a line" },
			{ "generalSet",             1, "and at the end of the file" },
			{ "generalSetwater\n",      0, "GENERALSETWATER, which used to open a set called water" },
			{ "generalSetting water\n", 0, "a longer word that starts the same" },
			{ "; generalSet water\n",   0, "a comment" },
			{ "xgeneralSet water\n",    0, "a longer word that ends the same" },
			{ "generalse water\n",      0, "a shorter word" },
			{ "",                       0, "nothing at all" },
		};

		for ( unsigned i = 0; i < sizeof( kCases ) / sizeof( kCases[0] ); i++ ) {
			std::string		text = kCases[i].line;
			char			*block = (char *)malloc( text.size() ? text.size() : 1 );
			df3AmbParse_t	p;
			int				at;

			if ( text.size() ) memcpy( block, text.data(), text.size() );
			DF3_AmbInit( &p, block, (int)text.size() );
			at = DF3_AmbLineOpensSet( &p, "generalSet" );

			CHECK( ( at >= 0 ) == ( kCases[i].opens != 0 ),
				"[%s] (%s) answered %i", kCases[i].line, kCases[i].why, at );
			if ( at >= 0 ) {
				CHECK( at <= (int)text.size(), "[%s] pointed past the end", kCases[i].line );
			}
			free( block );
		}

		/* EVERY LENGTH OF TAIL, because the comparison used to read ten bytes
		   out of a line that might be shorter. */
		for ( int n = 0; n <= 14; n++ ) {
			std::string		text = std::string( "generalSet" ).substr( 0, n );
			char			*block = (char *)malloc( text.size() ? text.size() : 1 );
			df3AmbParse_t	p;

			if ( text.size() ) memcpy( block, text.data(), text.size() );
			DF3_AmbInit( &p, block, (int)text.size() );
			int at = DF3_AmbLineOpensSet( &p, "generalSet" );
			CHECK( ( at >= 0 ) == ( n >= 10 ), "a %i-byte line answered %i", n, at );
			free( block );
		}
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
