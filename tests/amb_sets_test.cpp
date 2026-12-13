/*
The ambient set GRAMMAR - one storey above the tokeniser - driven through its
real entry point with no engine, no sound system and no allocator.

WHY THIS EXISTS, and it is a defect and not tidiness. tests/amb_parse_test.cpp
gave the tokeniser 1358266 checks. The layer above it - which keyword belongs to
which kind of set, when a set ends, and WHERE THE CURSOR IS LEFT when it ends -
stayed in snd_ambient.cpp, out of reach.

It cost a defect the same day, and the rewrite below it introduced the defect.
sscanf reads a token WITHOUT CONSUMING IT, so when the keyword loop ended on the
name of the NEXT set, the scan resumed on that name and found it. A reader that
consumes does not: A FILE WITH TWO generalSet LINES GAVE ONE. Nothing in the
tree would have caught it.

THE CLAIM IS THE TOKENISER'S, ONE STOREY UP:

    one file, four forms of line ending, ONE ANSWER - the sets, and the list of
    sounds it asked for, IN ORDER

and on 40000 single-byte mutations the LF and CRLF forms of the mutated file
have to agree. That is exactly the property the shipped reader broke, checked on
what the game receives rather than on what the tokeniser returned.

AND "NO SET WAS CREATED" IS NOT A RESULT, because it has two causes: the
grammar refused the line, or the precache did not know the name. Three mutations
hid behind that. Every case here that expects nothing says WHICH of the two it
expects, by putting the name in the precache list and then checking the warning.

RECOVERED 1 September from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <set>
#include <string>
#include <vector>

#include "../src/audio/snd_ambient_parse.h"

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
THE ENGINE, in forty lines and no engine.

registerSound hands out increasing handles and remembers every name in order -
the order is half the claim, because the defect that started all of this
registered five keywords and two numbers as sounds and the COUNT alone would
have looked reasonable. A name with "missing" in it gets 0 back, which is what
the engine returns for a file that is not there.

die does not longjmp. It sets a flag and returns, and the header stops on that
flag - see DF3_AmbDie. A longjmp out of a sink whose user object owns
std::strings would be a leak at best, and the flag is the honest model of
Com_Error anyway: the parse gives up.
*/
struct Engine {
	std::set<std::string>		precached;
	std::vector<std::string>	sounds;
	std::vector<df3AmbSet_t>	sets;
	std::vector<std::string>	warnings;
	std::string					death;
	int							died;
	int							nextHandle;

	Engine() : died( 0 ), nextHandle( 0 ) {}
};

static int EngRegister( void *user, const char *name )
{
	Engine	*e = (Engine *)user;

	e->sounds.push_back( name );
	if ( strstr( name, "missing" ) != 0 ) {
		return 0;
	}
	return ++e->nextHandle;
}

static int EngPrecached( void *user, const char *setName )
{
	Engine	*e = (Engine *)user;

	return e->precached.count( setName ) ? 1 : 0;
}

static void EngAddSet( void *user, const df3AmbSet_t *set )
{
	Engine	*e = (Engine *)user;

	e->sets.push_back( *set );
}

static void EngWarn( void *user, const char *text )
{
	Engine	*e = (Engine *)user;

	e->warnings.push_back( text );
}

static void EngDie( void *user, const char *text )
{
	Engine	*e = (Engine *)user;

	e->died = 1;
	e->death = text;
}

/*
Every run over a block with NO TERMINATOR, malloc'd to exactly the file's
length, so data[length] is a fault rather than a value.
*/
static void Run( Engine &e, const std::string &text, int *setsOut = 0, int *linesOut = 0 )
{
	df3AmbSink_t	sink;
	char			*block = (char *)malloc( text.size() ? text.size() : 1 );
	int				lines = 0, sets;

	sink.user = &e;
	sink.registerSound = EngRegister;
	sink.isPrecached = EngPrecached;
	sink.addSet = EngAddSet;
	sink.warn = EngWarn;
	sink.die = EngDie;

	if ( text.size() ) memcpy( block, text.data(), text.size() );

	sets = DF3_AmbParseFile( block, (int)text.size(), &sink, &lines );

	free( block );

	if ( setsOut ) *setsOut = sets;
	if ( linesOut ) *linesOut = lines;
}

/* Everything the game would receive, as one string, so two runs can be equal. */
static std::string Answer( const Engine &e, int sets, int setLines )
{
	char		buf[512];
	std::string	out;

	snprintf( buf, sizeof( buf ), "sets=%d lines=%d died=%d warnings=%d\n",
		sets, setLines, e.died, (int)e.warnings.size() );
	out += buf;

	for ( size_t i = 0; i < e.sets.size(); i++ ) {
		const df3AmbSet_t &s = e.sets[i];

		snprintf( buf, sizeof( buf ),
			"  set %s kind=%d time=%d..%d vol=%d..%d radius=%d looped=%d subs=%d",
			s.name, (int)s.kind, s.time_start, s.time_end,
			s.volRange_start, s.volRange_end, s.radius, s.loopedWave, s.numSubWaves );
		out += buf;
		for ( int k = 0; k < s.numSubWaves; k++ ) {
			snprintf( buf, sizeof( buf ), " %d", s.subWaves[k] );
			out += buf;
		}
		out += "\n";
	}

	for ( size_t i = 0; i < e.sounds.size(); i++ ) {
		out += "  sound " + e.sounds[i] + "\n";
	}
	return out;
}

static std::string WithEnding( const std::string &lf, const char *ending )
{
	std::string out;
	for ( size_t i = 0; i < lf.size(); i++ ) {
		if ( lf[i] == '\n' ) out += ending;
		else out += lf[i];
	}
	return out;
}

/* One run, one string, with water precached. */
static std::string AnswerFor( const std::string &text, const char *const *names, int numNames )
{
	Engine	e;
	int		sets = 0, lines = 0;

	for ( int i = 0; i < numNames; i++ ) e.precached.insert( names[i] );
	Run( e, text, &sets, &lines );
	return Answer( e, sets, lines );
}

static const char *kWater[] = { "water" };
static const char *kWaterFire[] = { "water", "fire" };

static const char *kSoundTxt =
	"type ambientSet\n"
	"generalSet water\n"
	"timeBetweenWaves 1000 5000\n"
	"subWaves ambience drip1 drip2\n"
	"loopedWave ambience/hum\n"
	"volRange 10 200\n"
	"radius 400\n";

static unsigned rng = 0x9e3779b9u;
static unsigned Rnd( void ) { rng = rng * 1664525u + 1013904223u; return rng; }

int main( void )
{
	printf( "amb_sets_test\n" );

	/* ---- the file sound.txt actually is ---- */
	{
		Engine	e;
		int		sets = 0, lines = 0;

		e.precached.insert( "water" );
		Run( e, kSoundTxt, &sets, &lines );

		CHECK( sets == 1, "%d set(s), wanted 1", sets );
		CHECK( lines == 1, "%d set line(s) found, wanted 1", lines );
		CHECK( e.sounds.size() == 3, "%d sound(s) registered, wanted 3", (int)e.sounds.size() );

		if ( e.sounds.size() == 3 ) {
			CHECK( e.sounds[0] == "sound/ambience/drip1.wav", "first sound is %s", e.sounds[0].c_str() );
			CHECK( e.sounds[1] == "sound/ambience/drip2.wav", "second sound is %s", e.sounds[1].c_str() );
			/* THE ONE THE SHIPPED READER NEVER GOT TO. On LF it had already
			   eaten this line as two more subwaves. */
			CHECK( e.sounds[2] == "sound/ambience/hum.wav", "third sound is %s", e.sounds[2].c_str() );
		}

		if ( sets == 1 ) {
			const df3AmbSet_t &s = e.sets[0];

			CHECK( std::string( s.name ) == "water", "the set is called %s", s.name );
			CHECK( s.time_start == 1000 && s.time_end == 5000, "time is %d..%d",
				s.time_start, s.time_end );
			CHECK( s.numSubWaves == 2, "%d subwave(s), wanted 2", s.numSubWaves );
			CHECK( s.volRange_start == 10 && s.volRange_end == 200, "volume is %d..%d",
				s.volRange_start, s.volRange_end );
			/* radius is NOT allowed in a general set - it never was - so the
			   keyword ends the set and the default stands. */
			CHECK( s.radius == DF3_AMB_DEFAULT_RADIUS, "radius is %d, wanted the default %d",
				s.radius, DF3_AMB_DEFAULT_RADIUS );
		}
	}

	/* ---- ALL FOUR ENDINGS, ONE ANSWER ---- */
	{
		static const char *kEndings[] = { "\n", "\r\n", "\r" };
		std::string want = AnswerFor( kSoundTxt, kWater, 1 );

		for ( unsigned i = 0; i < 3; i++ ) {
			std::string got = AnswerFor( WithEnding( kSoundTxt, kEndings[i] ), kWater, 1 );
			CHECK( got == want, "ending %u gave\n%s\nand LF gives\n%s", i, got.c_str(), want.c_str() );
		}

		/* mixed, which is what a file looks like after two people have edited it */
		{
			std::string	mixed;
			int			line = 0;

			for ( size_t i = 0; kSoundTxt[i]; i++ ) {
				if ( kSoundTxt[i] == '\n' ) mixed += ( line++ & 1 ) ? "\r\n" : "\n";
				else mixed += kSoundTxt[i];
			}
			CHECK( AnswerFor( mixed, kWater, 1 ) == want, "mixed endings gave\n%s",
				AnswerFor( mixed, kWater, 1 ).c_str() );
		}

		/* and with no ending on the last line at all */
		{
			std::string noTrailing = kSoundTxt;
			noTrailing.erase( noTrailing.size() - 1 );
			CHECK( AnswerFor( noTrailing, kWater, 1 ) == want,
				"no newline at the end gave\n%s", AnswerFor( noTrailing, kWater, 1 ).c_str() );
		}
	}

	/* ---- TWO SETS IN ONE FILE, which is the defect this file exists for ----

	The keyword loop ends on the name of the NEXT set. The cursor has to be back
	in front of that name when it returns, or the scan resumes past it and the
	second set is never found.
	*/
	{
		static const char *kTwo =
			"type ambientSet\n"
			"generalSet water\n"
			"timeBetweenWaves 1000 5000\n"
			"subWaves ambience drip1\n"
			"generalSet fire\n"
			"subWaves ambience crackle\n";
		Engine	e;
		int		sets = 0, lines = 0;

		e.precached.insert( "water" );
		e.precached.insert( "fire" );
		Run( e, kTwo, &sets, &lines );

		CHECK( sets == 2, "two sets, got %d", sets );
		CHECK( lines == 2, "two set lines, got %d", lines );
		if ( sets == 2 ) {
			CHECK( std::string( e.sets[0].name ) == "water", "the first set is %s", e.sets[0].name );
			CHECK( std::string( e.sets[1].name ) == "fire", "the second set is %s", e.sets[1].name );
			CHECK( e.sets[1].numSubWaves == 1, "the second set has %d subwave(s)",
				e.sets[1].numSubWaves );
		}

		/* and in every ending, because that is where it was first seen */
		std::string want = AnswerFor( kTwo, kWaterFire, 2 );
		CHECK( AnswerFor( WithEnding( kTwo, "\r\n" ), kWaterFire, 2 ) == want,
			"two sets read differently in CRLF" );
		CHECK( AnswerFor( WithEnding( kTwo, "\r" ), kWaterFire, 2 ) == want,
			"two sets read differently in CR" );
	}

	/* ---- an indented set line, which used to lose the whole set in silence ---- */
	{
		Engine	e;
		int		sets = 0, lines = 0;

		e.precached.insert( "water" );
		Run( e, "type ambientSet\n  generalSet water\n  subWaves ambience drip1\n",
			&sets, &lines );

		CHECK( sets == 1, "an indented set line gave %d set(s)", sets );
		CHECK( lines == 1, "an indented set line was found %d time(s)", lines );
		if ( sets == 1 ) {
			CHECK( e.sets[0].numSubWaves == 1, "the indented set has %d subwave(s)",
				e.sets[0].numSubWaves );
		}
	}

	/* ---- generalSetwater is NOT a set called water ----

	AND THE PRECACHE MUST NOT BE THE THING THAT REFUSES IT, which is the trap
	this file warns about at the top: "generalSetting water" is refused by the
	precache, because the leftover is "ting" and nobody precached that, so a
	mutation that removes the end-of-name test stays green on it. "water" IS
	precached, so only the test itself can refuse this one.
	*/
	{
		Engine	e;
		int		sets = 0, lines = 0;

		e.precached.insert( "water" );
		Run( e, "type ambientSet\ngeneralSetwater\nsubWaves ambience drip1\n", &sets, &lines );

		CHECK( sets == 0, "generalSetwater opened %d set(s)", sets );
		CHECK( lines == 0, "generalSetwater was counted as %d set line(s)", lines );
		CHECK( e.sounds.empty(), "generalSetwater registered %d sound(s)", (int)e.sounds.size() );
	}

	/* ---- a set line with no name after it: refused, AND IT SAYS SO ----

	The mutation that creates the set anyway was green, because the precache
	rejects "" just as surely - so the only thing that separates the two is the
	warning, and the warning is what is checked.
	*/
	{
		Engine	e;
		int		sets = 0, lines = 0;

		e.precached.insert( "water" );
		Run( e, "type ambientSet\ngeneralSet\nsubWaves ambience drip1\n", &sets, &lines );

		CHECK( sets == 0, "a nameless set line made %d set(s)", sets );
		CHECK( lines == 1, "a nameless set line was found %d time(s), wanted 1", lines );
		CHECK( e.warnings.size() == 1, "%d warning(s) about a nameless set, wanted 1",
			(int)e.warnings.size() );
		if ( e.warnings.size() == 1 ) {
			CHECK( e.warnings[0].find( "no name" ) != std::string::npos,
				"the warning was [%s]", e.warnings[0].c_str() );
		}
	}

	/* ---- MORE SUBWAVES THAN THE ARRAY HOLDS ----

	No fixture had more than two against an array of eight, so taking the
	ceiling out changed nothing. Twelve.
	*/
	{
		Engine		e;
		std::string	text = "type ambientSet\ngeneralSet water\nsubWaves ambience";
		int			sets = 0;

		for ( int i = 0; i < 12; i++ ) {
			char	name[32];
			snprintf( name, sizeof( name ), " drip%d", i );
			text += name;
		}
		text += "\n";

		e.precached.insert( "water" );
		Run( e, text, &sets, 0 );

		CHECK( sets == 1, "%d set(s)", sets );
		if ( sets == 1 ) {
			CHECK( e.sets[0].numSubWaves == DF3_AMB_MAX_WAVES, "%d subwave(s), wanted %d",
				e.sets[0].numSubWaves, DF3_AMB_MAX_WAVES );
		}
		CHECK( e.sounds.size() == DF3_AMB_MAX_WAVES, "%d sound(s) registered, wanted %d",
			(int)e.sounds.size(), DF3_AMB_MAX_WAVES );
		CHECK( e.warnings.size() == 4, "%d warning(s) about too many subwaves, wanted 4",
			(int)e.warnings.size() );
	}

	/* ---- THE DEFAULTS ARE NOT WRITTEN OVER when the numbers are not there ---- */
	{
		Engine	e;
		int		sets = 0;

		e.precached.insert( "water" );
		Run( e, "type ambientSet\ngeneralSet water\ntimeBetweenWaves\nvolRange\n", &sets, 0 );

		CHECK( sets == 1, "%d set(s)", sets );
		if ( sets == 1 ) {
			CHECK( e.sets[0].time_start == DF3_AMB_DEFAULT_TIME_START
				&& e.sets[0].time_end == DF3_AMB_DEFAULT_TIME_END,
				"time is %d..%d, wanted the defaults %d..%d",
				e.sets[0].time_start, e.sets[0].time_end,
				DF3_AMB_DEFAULT_TIME_START, DF3_AMB_DEFAULT_TIME_END );
			CHECK( e.sets[0].volRange_start == DF3_AMB_DEFAULT_VOLUME
				&& e.sets[0].volRange_end == DF3_AMB_DEFAULT_VOLUME,
				"volume is %d..%d, wanted the defaults",
				e.sets[0].volRange_start, e.sets[0].volRange_end );
		}
		CHECK( e.warnings.size() == 2, "%d warning(s), wanted 2 - one per keyword",
			(int)e.warnings.size() );
	}

	/* ---- swapped numbers are corrected, and said out loud ---- */
	{
		Engine	e;
		int		sets = 0;

		e.precached.insert( "water" );
		Run( e, "type ambientSet\ngeneralSet water\ntimeBetweenWaves 5000 1000\nvolRange 200 10\n",
			&sets, 0 );

		CHECK( sets == 1, "%d set(s)", sets );
		if ( sets == 1 ) {
			CHECK( e.sets[0].time_start == 1000 && e.sets[0].time_end == 5000,
				"time is %d..%d", e.sets[0].time_start, e.sets[0].time_end );
			CHECK( e.sets[0].volRange_start == 10 && e.sets[0].volRange_end == 200,
				"volume is %d..%d", e.sets[0].volRange_start, e.sets[0].volRange_end );
		}
		CHECK( e.warnings.size() == 2, "%d warning(s) about swapped ranges, wanted 2",
			(int)e.warnings.size() );
	}

	/* ---- a comment ends the set, and now it says so ---- */
	{
		Engine	e;
		int		sets = 0;

		e.precached.insert( "water" );
		Run( e, "type ambientSet\ngeneralSet water\nsubWaves ambience drip1\n; note\n"
			"loopedWave ambience/hum\n", &sets, 0 );

		CHECK( sets == 1, "%d set(s)", sets );
		if ( sets == 1 ) {
			CHECK( e.sets[0].loopedWave == 0,
				"the keyword after the comment was read; loopedWave is %d",
				e.sets[0].loopedWave );
		}
		CHECK( e.warnings.size() == 1, "%d warning(s) about the comment, wanted 1",
			(int)e.warnings.size() );
		if ( e.warnings.size() == 1 ) {
			CHECK( e.warnings[0].find( "comment" ) != std::string::npos,
				"the warning was [%s]", e.warnings[0].c_str() );
		}
	}

	/* ---- a sound that is not there is reported, and still takes a slot ---- */
	{
		Engine	e;
		int		sets = 0;

		e.precached.insert( "water" );
		Run( e, "type ambientSet\ngeneralSet water\nsubWaves ambience missing1\n"
			"loopedWave ambience/missing2\n", &sets, 0 );

		CHECK( sets == 1, "%d set(s)", sets );
		if ( sets == 1 ) {
			CHECK( e.sets[0].numSubWaves == 1, "%d subwave(s)", e.sets[0].numSubWaves );
			CHECK( e.sets[0].subWaves[0] == 0, "a missing sound stored handle %d",
				e.sets[0].subWaves[0] );
			CHECK( e.sets[0].loopedWave == 0, "a missing loop stored handle %d",
				e.sets[0].loopedWave );
		}
		CHECK( e.warnings.size() == 2, "%d warning(s) about missing sounds, wanted 2",
			(int)e.warnings.size() );
	}

	/* ---- the three kinds of set take three different keyword sets ---- */
	{
		Engine	e;
		int		sets = 0;

		e.precached.insert( "water" );
		Run( e, "type ambientSet\nlocalSet water\nradius 400\n", &sets, 0 );
		CHECK( sets == 1 && e.sets.size() == 1 && e.sets[0].radius == 400,
			"radius on a localSet did not take" );

		Engine	e2;
		int		sets2 = 0;
		e2.precached.insert( "water" );
		Run( e2, "type ambientSet\nbmodelSet water\nradius 400\nsubWaves ambience drip1\n",
			&sets2, 0 );
		CHECK( sets2 == 1, "%d bmodel set(s)", sets2 );
		if ( sets2 == 1 ) {
			/* radius is not a bmodel keyword, so it ENDS the set and the
			   subWaves line below it belongs to nothing. */
			CHECK( e2.sets[0].radius == DF3_AMB_DEFAULT_RADIUS,
				"radius on a bmodelSet took: %d", e2.sets[0].radius );
			CHECK( e2.sets[0].numSubWaves == 0,
				"the line after the refused keyword was read: %d subwave(s)",
				e2.sets[0].numSubWaves );
		}
	}

	/* ---- the header, and the only two things that are fatal ---- */
	{
		Engine	e;
		int		sets = 0;

		e.precached.insert( "water" );
		Run( e, "type notASet\ngeneralSet water\n", &sets, 0 );
		CHECK( e.died == 1, "a bad set type did not stop the load" );
		CHECK( sets == 0, "%d set(s) were parsed after the load gave up", sets );

		Engine	e2;
		int		sets2 = 0;
		e2.precached.insert( "water" );
		Run( e2, "type\ngeneralSet water\n", &sets2, 0 );
		CHECK( e2.died == 1, "\"type\" with nothing after it did not stop the load" );
		CHECK( sets2 == 0, "%d set(s) were parsed after the load gave up", sets2 );

		/* and a file with no type line at all is not fatal - it never was */
		Engine	e3;
		int		sets3 = 0;
		e3.precached.insert( "water" );
		Run( e3, "generalSet water\nsubWaves ambience drip1\n", &sets3, 0 );
		CHECK( e3.died == 0, "a file with no type line died" );
		CHECK( sets3 == 1, "a file with no type line gave %d set(s)", sets3 );
	}

	/* ---- a name longer than the buffer is refused, not cut ---- */
	{
		Engine		e;
		std::string	text = "type ambientSet\ngeneralSet water\nsubWaves ambience "
			+ std::string( 400, 'x' ) + "\n";
		int			sets = 0;

		e.precached.insert( "water" );
		Run( e, text, &sets, 0 );

		CHECK( sets == 1, "%d set(s)", sets );
		CHECK( e.sounds.empty(), "a 400-byte name was registered as [%s]",
			e.sounds.empty() ? "" : e.sounds[0].c_str() );
		CHECK( e.warnings.size() == 1, "%d warning(s) about the long name, wanted 1",
			(int)e.warnings.size() );
	}

	/* ---- nothing at all ---- */
	{
		Engine	e;
		int		sets = 0, lines = 0;

		Run( e, "", &sets, &lines );
		CHECK( sets == 0 && lines == 0 && e.died == 0, "an empty file gave %d set(s)", sets );

		df3AmbSink_t	sink;
		sink.user = &e;
		sink.registerSound = EngRegister;
		sink.isPrecached = EngPrecached;
		sink.addSet = EngAddSet;
		sink.warn = EngWarn;
		sink.die = EngDie;
		CHECK( DF3_AmbParseFile( 0, 0, &sink, 0 ) == 0, "a null file gave sets" );
	}

	/* ---- OPTIONAL EFX REVERB PRESET KEYWORD ON GENERAL SETS (SND-11) ---- */
	{
		const char *reverbFile =
			"generalSet cave_zone\n"
			"reverb cave\n"
			"loopedWave sound/ambience/cave.wav\n";
		const char *want[] = { "cave_zone" };
		Engine e;
		df3AmbSink_t sink;
		e.precached.insert( want[0] );
		sink.user = &e;
		sink.registerSound = EngRegister;
		sink.isPrecached = EngPrecached;
		sink.addSet = EngAddSet;
		sink.warn = EngWarn;
		sink.die = EngDie;
		CHECK( DF3_AmbParseFile( reverbFile, (int)strlen( reverbFile ), &sink, 0 ) == 1, "reverb set not parsed" );
		CHECK( e.sets.size() == 1 && strcmp( e.sets[0].reverbPreset, "cave" ) == 0,
			"expected reverbPreset=\"cave\", got \"%s\"", e.sets.empty() ? "" : e.sets[0].reverbPreset );
		CHECK( e.warnings.empty(), "unexpected warning on valid reverb keyword" );
	}

	/* ---- AND THE MUTATED FILE READS THE SAME IN LF AND CRLF ----

	40000 single-byte mutations. A mutation that introduces a line ending makes
	a different file, so those are steered away, and a file that already has a
	\r in it is skipped rather than converted.
	*/
	{
		int	compared = 0;

		for ( int n = 0; n < 40000; n++ ) {
			std::string	text = kSoundTxt;
			int			hits = 1 + (int)( Rnd() % 3 );

			for ( int h = 0; h < hits; h++ ) {
				size_t	at = Rnd() % text.size();
				char	c = (char)( Rnd() & 0xff );

				if ( c == '\r' || c == '\n' ) c = 'z';
				text[at] = c;
			}
			if ( text.find( '\r' ) != std::string::npos ) continue;

			compared++;
			{
				std::string lf = AnswerFor( text, kWaterFire, 2 );
				std::string crlf = AnswerFor( WithEnding( text, "\r\n" ), kWaterFire, 2 );

				CHECK( lf == crlf, "mutation %d reads differently:\nLF\n%s\nCRLF\n%s",
					n, lf.c_str(), crlf.c_str() );
			}
		}
		printf( "  %d mutated file(s) compared LF against CRLF\n", compared );
		CHECK( compared > 1000, "only %d comparisons were made", compared );
	}

	printf( "%d check(s), %d failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
