/*
The ground raster MAP-01a derives from a map, on triangles written down here and
checked against the plane equation.

WHAT THIS IS FOR. Ground cover is a hundred thousand questions of the shape "how
high is the ground at (x, y) and how steep is it". Asked of the BSP tree each one
is a trace; asked of a raster each one is a read. The raster has to come out of
the map's own geometry, because the maps here shipped in 2002 and are not ours to
edit.

AND THE FIXTURE IS A RAMP, NOT A FLOOR, which is the part worth writing down. A
horizontal floor cannot tell a correct rasteriser from almost any incorrect one:
swap x and y, take the bottom surface instead of the top, sample the middle of a
face instead of interpolating - every one of those is invisible on a plane of
constant height. The floor here rises along ONE axis, so the axis swap has a
different answer from the right one. That is the same lesson the water lane
learned by tilting its pool.

RECORDED because the next person to add a fixture here will be tempted by a flat
one.
*/

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>

#include "../src/render/vulkan/tr_heightfield.h"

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

struct Field {
	df3HeightField_t	hf;
	std::vector<float>	h, s;

	Field( int size, float lo, float hi )
	{
		h.resize( (size_t)size * size );
		s.resize( (size_t)size * size );
		hf.size = size;
		hf.mins[0] = hf.mins[1] = lo;
		hf.maxs[0] = hf.maxs[1] = hi;
		hf.height = h.data();
		hf.slope = s.data();
		DF3_HF_Clear( &hf );
	}
};

/* A quad as two triangles, given its four corners in order. */
static void AddQuad( df3HeightField_t *hf, const float a[3], const float b[3],
	const float c[3], const float d[3] )
{
	DF3_HF_AddTriangle( hf, a, b, c );
	DF3_HF_AddTriangle( hf, a, c, d );
}

int main( void )
{
	printf( "heightfield_test\n" );

	/* ---- A RAMP, and every cell against the plane equation ----

	The floor runs from z = 0 at x = -512 to z = 256 at x = +512, and is level
	along y. So z = (x + 512) / 4, and every cell centre has an answer that can
	be written down rather than compared against another run.
	*/
	{
		Field f( 64, -512.0f, 512.0f );
		const float a[3] = { -512, -512,   0 };
		const float b[3] = {  512, -512, 256 };
		const float c[3] = {  512,  512, 256 };
		const float d[3] = { -512,  512,   0 };

		AddQuad( &f.hf, a, b, c, d );

		int wrong = 0, empty = 0;
		float worst = 0.0f;

		// THE EXPECTED x IS WORKED OUT HERE AND NOT ASKED OF THE HEADER, which
		// is the difference between a test and an echo. The first version
		// called DF3_HF_CellCentre for it, so a mutation that sampled the
		// CORNER of each cell instead of its centre moved both sides of the
		// comparison by the same half cell and stayed green. The fixture was
		// sharing the defect with the thing it was measuring.
		for ( int y = 0; y < f.hf.size; y++ ) {
			for ( int x = 0; x < f.hf.size; x++ ) {
				const float px = -512.0f + 1024.0f * ( (float)x + 0.5f ) / 64.0f;
				const float got = f.h[(size_t)y * f.hf.size + x];
				const float want = ( px + 512.0f ) / 4.0f;

				if ( got == DF3_HF_EMPTY ) { empty++; continue; }
				if ( fabsf( got - want ) > 0.01f ) {
					wrong++;
					if ( fabsf( got - want ) > worst ) worst = fabsf( got - want );
				}
			}
		}
		CHECK( wrong == 0, "%d cell(s) disagree with the plane, worst by %.4f", wrong, worst );
		CHECK( empty == 0, "%d cell(s) of the ramp were never written", empty );
	}

	/* ---- THE AXIS SWAP, which a flat floor could not see ----

	The same ramp, sampled at two points that differ only by having x and y
	exchanged. On a floor level along y these two must NOT be equal.
	*/
	{
		Field f( 64, -512.0f, 512.0f );
		const float a[3] = { -512, -512,   0 };
		const float b[3] = {  512, -512, 256 };
		const float c[3] = {  512,  512, 256 };
		const float d[3] = { -512,  512,   0 };

		AddQuad( &f.hf, a, b, c, d );

		const float h1 = DF3_HF_Height( &f.hf, 400.0f, -400.0f );
		const float h2 = DF3_HF_Height( &f.hf, -400.0f, 400.0f );

		CHECK( h1 > h2 + 100.0f,
			"(400,-400) reads %.2f and (-400,400) reads %.2f - the two are not "
			"far enough apart for an axis swap to be visible", h1, h2 );
		CHECK( fabsf( h1 - 228.0f ) < 10.0f, "(400,-400) reads %.2f, wanted about 228", h1 );
		CHECK( fabsf( h2 - 28.0f ) < 10.0f, "(-400,400) reads %.2f, wanted about 28", h2 );
	}

	/* ---- THE TOP SURFACE WINS, whichever order it arrives in ----

	A room with a roof: the floor at z = 0 and the roof at z = 512. The answer
	is the roof both times, because "highest" is a property of the map and not
	of the order the surfaces are walked in.
	*/
	{
		const float f0[3] = { -256, -256,   0 }, f1[3] = { 256, -256,   0 };
		const float f2[3] = {  256,  256,   0 }, f3[3] = { -256, 256,   0 };
		const float r0[3] = { -256, -256, 512 }, r1[3] = { 256, -256, 512 };
		const float r2[3] = {  256,  256, 512 }, r3[3] = { -256, 256, 512 };

		Field lo( 32, -256.0f, 256.0f );
		AddQuad( &lo.hf, f0, f1, f2, f3 );
		AddQuad( &lo.hf, r0, r1, r2, r3 );

		Field hi( 32, -256.0f, 256.0f );
		AddQuad( &hi.hf, r0, r1, r2, r3 );
		AddQuad( &hi.hf, f0, f1, f2, f3 );

		CHECK( fabsf( DF3_HF_Height( &lo.hf, 0, 0 ) - 512.0f ) < 0.01f,
			"floor then roof reads %.2f", DF3_HF_Height( &lo.hf, 0, 0 ) );
		CHECK( fabsf( DF3_HF_Height( &hi.hf, 0, 0 ) - 512.0f ) < 0.01f,
			"roof then floor reads %.2f - the order decided the answer",
			DF3_HF_Height( &hi.hf, 0, 0 ) );
	}

	/* ---- SLOPE: flat is 1, a 45 degree ramp is cos 45 ---- */
	{
		Field flat( 16, -256.0f, 256.0f );
		const float f0[3] = { -256, -256, 0 }, f1[3] = { 256, -256, 0 };
		const float f2[3] = {  256,  256, 0 }, f3[3] = { -256, 256, 0 };
		AddQuad( &flat.hf, f0, f1, f2, f3 );
		CHECK( fabsf( DF3_HF_Slope( &flat.hf, 0, 0 ) - 1.0f ) < 1e-4f,
			"a level floor has slope %.4f", DF3_HF_Slope( &flat.hf, 0, 0 ) );

		Field ramp( 16, -256.0f, 256.0f );
		const float r0[3] = { -256, -256,   0 }, r1[3] = { 256, -256, 512 };
		const float r2[3] = {  256,  256, 512 }, r3[3] = { -256, 256,   0 };
		AddQuad( &ramp.hf, r0, r1, r2, r3 );
		CHECK( fabsf( DF3_HF_Slope( &ramp.hf, 0, 0 ) - cosf( 3.14159265f / 4.0f ) ) < 1e-3f,
			"a 45 degree ramp has slope %.4f, wanted %.4f",
			DF3_HF_Slope( &ramp.hf, 0, 0 ), cosf( 3.14159265f / 4.0f ) );

		/* AND THE SLOPE BELONGS TO THE WINNER. A steep roof over a flat floor
		   must report the roof's steepness, not the floor's - the two are
		   written to the same cell and only one of them is the ground. */
		Field both( 16, -256.0f, 256.0f );
		AddQuad( &both.hf, f0, f1, f2, f3 );
		const float s0[3] = { -256, -256, 600 }, s1[3] = { 256, -256, 1112 };
		const float s2[3] = {  256,  256, 1112 }, s3[3] = { -256, 256, 600 };
		AddQuad( &both.hf, s0, s1, s2, s3 );
		CHECK( fabsf( DF3_HF_Slope( &both.hf, 0, 0 ) - cosf( 3.14159265f / 4.0f ) ) < 1e-3f,
			"a steep roof over a flat floor reports slope %.4f - the slope was "
			"written by the loser", DF3_HF_Slope( &both.hf, 0, 0 ) );

		/* AND THE OTHER ORDER, which is the one that catches it. With the roof
		   arriving second it wins on height and writes its slope either way; it
		   is the floor arriving second - losing on height and having to keep
		   its slope to itself - that separates "the winner's slope" from
		   "whatever was written last". */
		Field reversed( 16, -256.0f, 256.0f );
		AddQuad( &reversed.hf, s0, s1, s2, s3 );
		AddQuad( &reversed.hf, f0, f1, f2, f3 );
		CHECK( fabsf( DF3_HF_Slope( &reversed.hf, 0, 0 ) - cosf( 3.14159265f / 4.0f ) ) < 1e-3f,
			"a flat floor arriving after a steep roof left slope %.4f - the "
			"loser wrote it", DF3_HF_Slope( &reversed.hf, 0, 0 ) );
		CHECK( fabsf( DF3_HF_Height( &reversed.hf, 0, 0 ) - 872.0f ) < 0.01f,
			"and the height is the roof's: %.2f, wanted 872 - the cell whose "
			"centre is at x = 16, on a roof rising 512 over 512 units from 600",
			DF3_HF_Height( &reversed.hf, 0, 0 ) );
	}

	/* ---- A CEILING FACES DOWN, and steepness has no sign ----

	Every roof in every map is wound the other way from the floor under it, so
	its normal points down and the z of the cross product is NEGATIVE. Without
	an absolute value a flat ceiling reports a slope of -1, which reads as
	"vertical" to anything asking "is this flat enough to stand on" - and no
	fixture above has one, because the roofs there are wound like their floors.
	*/
	{
		Field f( 16, -256.0f, 256.0f );
		const float f0[3] = { -256, -256, 0 }, f1[3] = { 256, -256, 0 };
		const float f2[3] = {  256,  256, 0 }, f3[3] = { -256, 256, 0 };
		/* the same four corners, walked the other way round */
		const float c0[3] = { -256, 256, 400 }, c1[3] = {  256, 256, 400 };
		const float c2[3] = {  256, -256, 400 }, c3[3] = { -256, -256, 400 };

		AddQuad( &f.hf, f0, f1, f2, f3 );
		AddQuad( &f.hf, c0, c1, c2, c3 );

		CHECK( fabsf( DF3_HF_Height( &f.hf, 0, 0 ) - 400.0f ) < 0.01f,
			"the ceiling is at %.2f", DF3_HF_Height( &f.hf, 0, 0 ) );
		CHECK( fabsf( DF3_HF_Slope( &f.hf, 0, 0 ) - 1.0f ) < 1e-4f,
			"a flat ceiling has slope %.4f - a downward normal kept its sign, so "
			"level ground reads as a wall", DF3_HF_Slope( &f.hf, 0, 0 ) );
	}

	/* ---- A WALL IS NOT GROUND. Seen from above it has no area, and the
	barycentric denominator is nought - which without a guard is a division by
	zero writing infinities into the field. Every wall in every map is one. ---- */
	{
		Field f( 16, -256.0f, 256.0f );
		const float w0[3] = { 0, -256,   0 }, w1[3] = { 0, 256,   0 };
		const float w2[3] = { 0,  256, 512 }, w3[3] = { 0, -256, 512 };

		AddQuad( &f.hf, w0, w1, w2, w3 );

		int written = 0;
		for ( size_t i = 0; i < f.h.size(); i++ ) {
			if ( f.h[i] != DF3_HF_EMPTY ) written++;
		}
		CHECK( written == 0, "a vertical wall wrote %d cell(s)", written );
	}

	/* ---- NOTHING OUTSIDE THE FIELD IS TOUCHED ----

	A triangle hanging off the edge writes what is inside and nothing else. The
	guard is checked by putting a canary past the end of the array.
	*/
	{
		const int size = 16;
		std::vector<float> h( (size_t)size * size + 2, 0.0f );
		std::vector<float> s( (size_t)size * size + 2, 0.0f );
		df3HeightField_t hf;

		hf.size = size;
		hf.mins[0] = hf.mins[1] = -256.0f;
		hf.maxs[0] = hf.maxs[1] = 256.0f;
		hf.height = h.data();
		hf.slope = s.data();
		DF3_HF_Clear( &hf );
		h[(size_t)size * size] = 12345.0f;
		h[(size_t)size * size + 1] = 12345.0f;

		const float a[3] = { -4096, -4096, 10 }, b[3] = { 4096, -4096, 10 };
		const float c[3] = {  4096,  4096, 10 }, d[3] = { -4096, 4096, 10 };
		AddQuad( &hf, a, b, c, d );

		CHECK( h[(size_t)size * size] == 12345.0f && h[(size_t)size * size + 1] == 12345.0f,
			"a triangle larger than the field wrote past the end of it" );

		int written = 0;
		for ( int i = 0; i < size * size; i++ ) {
			if ( h[i] != DF3_HF_EMPTY ) written++;
		}
		CHECK( written == size * size, "%d of %d cell(s) covered by a triangle "
			"larger than the field", written, size * size );
	}

	/* ---- outside the field reads as nothing rather than as a height ---- */
	{
		Field f( 16, -256.0f, 256.0f );
		const float a[3] = { -256, -256, 7 }, b[3] = { 256, -256, 7 };
		const float c[3] = {  256,  256, 7 }, d[3] = { -256, 256, 7 };
		AddQuad( &f.hf, a, b, c, d );

		CHECK( DF3_HF_Height( &f.hf, 0, 0 ) == 7.0f, "inside reads %.2f",
			DF3_HF_Height( &f.hf, 0, 0 ) );
		CHECK( DF3_HF_Height( &f.hf, 1000, 0 ) == DF3_HF_EMPTY, "east of the field has a height" );
		CHECK( DF3_HF_Height( &f.hf, 0, -1000 ) == DF3_HF_EMPTY, "south of the field has a height" );
		CHECK( DF3_HF_Height( &f.hf, -256.0f - 1e-3f, 0 ) == DF3_HF_EMPTY,
			"a hair outside the low edge has a height" );
		/* The range is half-open: a query exactly on the high edge is outside.
		   The alternative makes the last cell twice as wide as the rest. */
		CHECK( DF3_HF_Height( &f.hf, 256.0f, 0 ) == DF3_HF_EMPTY,
			"a query exactly on the high edge has a height, so the last cell is "
			"twice as wide as every other one" );
	}

	/* ---- a cell nothing covers stays empty, and empty is not zero ---- */
	{
		Field f( 16, -256.0f, 256.0f );
		/* one quad over the eastern half only */
		const float a[3] = { 0, -256, 3 }, b[3] = { 256, -256, 3 };
		const float c[3] = { 256,  256, 3 }, d[3] = { 0,   256, 3 };
		AddQuad( &f.hf, a, b, c, d );

		CHECK( DF3_HF_Height( &f.hf, 128, 0 ) == 3.0f, "the covered half reads %.2f",
			DF3_HF_Height( &f.hf, 128, 0 ) );
		CHECK( DF3_HF_Height( &f.hf, -128, 0 ) == DF3_HF_EMPTY,
			"the uncovered half reads %.2f rather than empty - and a cell that "
			"reads 0 is a cell something will be planted in",
			DF3_HF_Height( &f.hf, -128, 0 ) );
	}

	/* ---- ground BELOW zero is ground. DF3_HF_EMPTY is not a small number ---- */
	{
		Field f( 16, -256.0f, 256.0f );
		const float a[3] = { -256, -256, -4000 }, b[3] = { 256, -256, -4000 };
		const float c[3] = {  256,  256, -4000 }, d[3] = { -256, 256, -4000 };
		AddQuad( &f.hf, a, b, c, d );

		CHECK( DF3_HF_Height( &f.hf, 0, 0 ) == -4000.0f,
			"a floor four thousand units below the origin reads %.2f",
			DF3_HF_Height( &f.hf, 0, 0 ) );
	}

	printf( "%d check(s), %d failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
