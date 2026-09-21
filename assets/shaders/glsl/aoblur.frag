#version 450

// THE OCCLUSION TERM, AVERAGED WITH ITS NEIGHBOURS ACROSS FIVE BY FIVE.
//
// WHAT IS BEING AVERAGED, and why this is not a smoothing filter.
//
// Every pixel of the term marched its OWN set of slice directions - the dither
// in ao.frag turns them by a different angle at each one - so twenty-five
// neighbouring pixels hold twenty-five INDEPENDENT ESTIMATES of very nearly the
// same integral. Averaging independent estimates of one quantity is not
// blurring it; it is measuring it twenty-five times. What comes out has a fifth
// of the noise and the same mean, and the difference between three slices and
// seventy-five is bought for twenty-five texture fetches instead of for
// twenty-five times the marching.
//
// That is also why the noise in ao.frag is per-pixel rather than temporal. A
// temporal set would be cheaper still and there is nothing here to accumulate
// it in, and this bench compares frames: an effect that differs from frame to
// frame cannot be photographed.
//
// WHAT MUST NOT BE AVERAGED is two different surfaces. The far wall and the
// near pillar in front of it are neighbours on the screen and nowhere else, and
// mixing their visibilities puts a halo around every silhouette in the game -
// which is the artefact people mean when they say screen-space occlusion looks
// like screen-space occlusion.
//
// So the second channel. ao.frag writes the view-space distance beside the
// visibility, and a tap is only taken if its distance agrees with this pixel's.
// It rides in the same texture on purpose: a second one would mean a second
// binding in every set and a second fetch on every one of these twenty-five
// taps, for a number that was already computed.

layout( set = 0, binding = 0 ) uniform sampler2D ao_texture;

layout( location = 0 ) out vec2 out_ao;

// How far a neighbour's distance may differ, as a FRACTION of this pixel's own.
//
// Relative and not absolute, because "near enough to be the same surface" is
// not a fixed number of world units: a tenth is the width of a doorway at arm's
// length and the width of a hangar across a level. An absolute tolerance is
// either useless close up or useless far away, and there is no value that is
// neither.
const float DEPTH_TOLERANCE = 0.1;

const int RADIUS = 2;

void main()
{
    ivec2 size = textureSize( ao_texture, 0 );
    ivec2 pixel = ivec2( gl_FragCoord.xy );

    vec2 here = texelFetch( ao_texture, pixel, 0 ).rg;

    float depth = here.y;

    // NOTHING WAS DRAWN HERE. ao.frag answers one and writes a distance of zero
    // where the depth buffer holds its clear value, and a relative tolerance
    // against zero admits nothing and rejects nothing in a way that depends on
    // the sign of a float. The sky is one; it stays one.
    if ( depth == 0.0 ) {
        out_ao = here;
        return;
    }

    float sum = 0.0;
    float weight = 0.0;

    for ( int y = -RADIUS; y <= RADIUS; ++y ) {
        for ( int x = -RADIUS; x <= RADIUS; ++x ) {
            ivec2 at = pixel + ivec2( x, y );

            // OFF THE EDGE OF THE FRAME IS NOT A NEIGHBOUR. texelFetch outside
            // the image is undefined and this driver returns zero, which is a
            // visibility of nought - so a border two pixels wide would come
            // back darker than the picture, all the way round, and look
            // exactly like a vignette somebody meant.
            if ( any( lessThan( at, ivec2( 0 ) ) ) || any( greaterThanEqual( at, size ) ) ) {
                continue;
            }

            vec2 tap = texelFetch( ao_texture, at, 0 ).rg;

            if ( abs( tap.y - depth ) > DEPTH_TOLERANCE * abs( depth ) ) {
                continue;
            }

            sum += tap.x;
            weight += 1.0;
        }
    }

    // The centre tap is always taken, so the weight cannot be zero - but the
    // guard costs nothing and the alternative is a division that produces a
    // NaN which then multiplies the frame.
    out_ao = vec2( ( weight > 0.0 ) ? ( sum / weight ) : here.x, depth );
}
