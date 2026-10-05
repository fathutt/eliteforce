/*
The mixer's sample arithmetic (src/audio/snd_dsp.h, SND-10): the load-time rate
conversion and the output limiter, asked what a listener would ask.

THE LIMITER: below the knee nothing changes by a bit; above it the curve only
rises, never passes full scale, and is the same on both sides of zero.

THE CONVERSION: a constant stays that constant at every quality and every
ratio, ends included; a ratio of one is a copy; eight-bit sound lands where
Raven put it; a tone well under both Nyquists comes through close to the ideal
tone; and a tone the lower rate cannot hold is TAKEN OUT going down at quality
2 rather than folded into what is left - the point of the change, and what the
averaging of quality 0 does much less of. The numbers are measured, then
bounded with room.
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>

#include "../src/audio/snd_dsp.h"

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

static const double PI = 3.14159265358979323846;

static std::vector<unsigned char> Pcm16( const std::vector<int> &s )
{
	std::vector<unsigned char> b( s.size() * 2 );
	for ( size_t i = 0; i < s.size(); i++ )
	{
		b[i * 2] = (unsigned char)( s[i] & 0xff );
		b[i * 2 + 1] = (unsigned char)( ( s[i] >> 8 ) & 0xff );
	}
	return b;
}

static std::vector<int> Tone( int n, double hz, double rate, double amp )
{
	std::vector<int> s( n );
	for ( int i = 0; i < n; i++ )
		s[i] = (int)lrint( amp * sin( 2.0 * PI * hz * i / rate ) );
	return s;
}

static std::vector<short> Run( const std::vector<unsigned char> &b, int width, int inCount, double step, int q )
{
	std::vector<short> out( snd_dsp::ResampledLength( inCount, step ) );
	snd_dsp::Resample( b.data(), width, inCount, step, q, out.data(), (int)out.size() );
	return out;
}

static double Rms( const std::vector<short> &s, size_t from, size_t to )
{
	double sum = 0.0;
	for ( size_t i = from; i < to; i++ )
		sum += (double)s[i] * s[i];
	return sqrt( sum / (double)( to - from ) );
}

static void TestLimiter( void )
{
	using snd_dsp::LimitSample;
	for ( int v = -snd_dsp::LIMITER_THRESHOLD; v <= snd_dsp::LIMITER_THRESHOLD; v++ )
		CHECK( LimitSample( v ) == v, "below the knee %d became %d", v, LimitSample( v ) );

	int prev = LimitSample( -( 1 << 23 ) );
	for ( int v = -( 1 << 23 ); v <= ( 1 << 23 ); v += 7 )
	{
		const int l = LimitSample( v );
		CHECK( l >= prev, "not rising at %d: %d after %d", v, l, prev );
		CHECK( l <= 32767 && l >= -32767, "past full scale at %d: %d", v, l );
		CHECK( LimitSample( -v ) == -l, "not symmetric at %d", v );
		prev = l;
	}
	// the knee is continuous: one past it moves by at most one
	CHECK( LimitSample( snd_dsp::LIMITER_THRESHOLD + 1 ) - snd_dsp::LIMITER_THRESHOLD <= 1, "a step at the knee" );
	// and a peak twice full scale still reads loud
	CHECK( LimitSample( 65534 ) > 32000, "65534 limited to %d", LimitSample( 65534 ) );
}

static void TestConstant( void )
{
	const double steps[] = { 0.25, 0.5, 11025.0 / 44100.0 * 3.0, 1.0, 2.0, 4.0, 22050.0 / 48000.0 };
	for ( int q = 0; q <= 2; q++ )
		for ( double step : steps )
			for ( int value : { 12345, -20000, 0, 32767, -32768 } )
			{
				const std::vector<int> s( 300, value );
				const std::vector<short> out = Run( Pcm16( s ), 2, 300, step, q );
				CHECK( (int)out.size() == (int)( 300 / step ), "q%d step %g: length %d", q, step, (int)out.size() );
				int worst = 0;
				for ( short o : out )
					worst = abs( o - value ) > worst ? abs( o - value ) : worst;
				CHECK( worst <= 2, "q%d step %g value %d: off by %d", q, step, value, worst );
			}
}

static void TestCopyAndEightBit( void )
{
	std::vector<int> s = Tone( 1000, 3000.0, 22050.0, 30000.0 );
	for ( int q = 0; q <= 2; q++ )
	{
		const std::vector<short> out = Run( Pcm16( s ), 2, 1000, 1.0, q );
		bool same = out.size() == s.size();
		for ( size_t i = 0; same && i < s.size(); i++ )
			same = out[i] == s[i];
		CHECK( same, "q%d: a ratio of one is not a copy", q );
	}
	const std::vector<unsigned char> b8 = { 0, 128, 255, 64 };
	const std::vector<short> out = Run( b8, 1, 4, 1.0, 2 );
	CHECK( out[0] == -32768 && out[1] == 0 && out[2] == 32512 && out[3] == -16384,
		"eight-bit: %d %d %d %d", out[0], out[1], out[2], out[3] );
	// one source sample and none
	const std::vector<short> one = Run( Pcm16( { 777 } ), 2, 1, 0.5, 2 );
	CHECK( one.size() == 2 && one[0] == 777 && one[1] == 777, "one sample" );
	short untouched = 99;
	snd_dsp::Resample( nullptr, 2, 0, 0.5, 2, &untouched, 1 );
	CHECK( untouched == 99, "no samples wrote something" );
}

static double g_measured[3][3];

static void TestTones( void )
{
	// UP: a 1 kHz tone at 22050 to 44100, against the ideal tone, ends left out
	const int n = 4410;
	const std::vector<unsigned char> up = Pcm16( Tone( n, 1000.0, 22050.0, 10000.0 ) );
	for ( int q = 0; q <= 2; q++ )
	{
		const std::vector<short> out = Run( up, 2, n, 0.5, q );
		int worst = 0;
		for ( size_t i = 64; i + 64 < out.size(); i++ )
		{
			const int ideal = (int)lrint( 10000.0 * sin( 2.0 * PI * 1000.0 * i / 44100.0 ) );
			worst = abs( out[i] - ideal ) > worst ? abs( out[i] - ideal ) : worst;
		}
		g_measured[0][q] = worst;
	}
	CHECK( g_measured[0][0] < 300, "up q0 off by %g", g_measured[0][0] );
	CHECK( g_measured[0][1] < 20, "up q1 off by %g", g_measured[0][1] );
	CHECK( g_measured[0][2] < 10, "up q2 off by %g", g_measured[0][2] );

	// DOWN, kept: a 3 kHz tone at 44100 to 22050 keeps its level
	// DOWN, removed: a 15 kHz tone cannot exist at 22050 and must not fold to 7 kHz
	const std::vector<unsigned char> keep = Pcm16( Tone( 8820, 3000.0, 44100.0, 10000.0 ) );
	const std::vector<unsigned char> fold = Pcm16( Tone( 8820, 15000.0, 44100.0, 10000.0 ) );
	const double full = 10000.0 / sqrt( 2.0 );
	for ( int q = 0; q <= 2; q++ )
	{
		const std::vector<short> k = Run( keep, 2, 8820, 2.0, q );
		const std::vector<short> f = Run( fold, 2, 8820, 2.0, q );
		g_measured[1][q] = Rms( k, 64, k.size() - 64 ) / full;
		g_measured[2][q] = Rms( f, 64, f.size() - 64 ) / full;
	}
	CHECK( g_measured[1][2] > 0.97 && g_measured[1][2] < 1.03, "down q2 kept %g of a 3 kHz tone", g_measured[1][2] );
	CHECK( g_measured[2][2] < 0.005, "down q2 folded %g of a 15 kHz tone", g_measured[2][2] );
	CHECK( g_measured[2][0] > 10.0 * g_measured[2][2], "averaging folded %g, sinc %g - no better", g_measured[2][0], g_measured[2][2] );

	// a full-scale square overshoots under a sinc (Gibbs) and must clamp, not wrap
	std::vector<int> sq( 2000 );
	for ( int i = 0; i < 2000; i++ )
		sq[i] = ( ( i / 25 ) & 1 ) ? 32767 : -32768;
	const std::vector<short> out = Run( Pcm16( sq ), 2, 2000, 0.5, 2 );
	bool wrapped = false;
	for ( size_t i = 1; i < out.size(); i++ )
		wrapped = wrapped || abs( out[i] - out[i - 1] ) > 40000;
	CHECK( !wrapped, "a square wrapped around" );
}

int main( void )
{
	TestLimiter();
	TestConstant();
	TestCopyAndEightBit();
	TestTones();
	printf( "measured: up worst %g/%g/%g, down kept %.4f/%.4f/%.4f, down folded %.4f/%.4f/%.4f (q0/q1/q2)\n",
		g_measured[0][0], g_measured[0][1], g_measured[0][2],
		g_measured[1][0], g_measured[1][1], g_measured[1][2],
		g_measured[2][0], g_measured[2][1], g_measured[2][2] );
	printf( "snd_dsp_test: %d checks, %d failures\n", checks, failures );
	return failures ? 1 : 0;
}
