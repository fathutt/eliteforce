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

layout( location = 0 ) out vec4 out_ao;

const float DEPTH_TOLERANCE = 0.1;

const int RADIUS = 2;

vec2 oct_encode( vec3 n )
{
    n /= ( abs( n.x ) + abs( n.y ) + abs( n.z ) + 1e-6 );
    if ( n.z < 0.0 ) {
        vec2 s = vec2( ( n.x >= 0.0 ) ? 1.0 : -1.0, ( n.y >= 0.0 ) ? 1.0 : -1.0 );
        n.xy = ( 1.0 - abs( n.yx ) ) * s;
    }
    return n.xy;
}

vec3 oct_decode( vec2 f )
{
    vec3 n = vec3( f.x, f.y, 1.0 - abs( f.x ) - abs( f.y ) );
    float t = max( -n.z, 0.0 );
    n.x += ( n.x >= 0.0 ) ? -t : t;
    n.y += ( n.y >= 0.0 ) ? -t : t;
    return normalize( n );
}

void main()
{
    ivec2 size = textureSize( ao_texture, 0 );
    ivec2 pixel = ivec2( gl_FragCoord.xy );

    vec4 here = texelFetch( ao_texture, pixel, 0 );

    float depth = here.y;

    // Sky pixels have depth == 0.0 and stay untouched.
    if ( depth == 0.0 ) {
        out_ao = here;
        return;
    }

    float sum = 0.0;
    vec3 sum_bent = vec3( 0.0 );
    float weight = 0.0;

    for ( int y = -RADIUS; y <= RADIUS; ++y ) {
        for ( int x = -RADIUS; x <= RADIUS; ++x ) {
            ivec2 at = pixel + ivec2( x, y );

            if ( any( lessThan( at, ivec2( 0 ) ) ) || any( greaterThanEqual( at, size ) ) ) {
                continue;
            }

            vec4 tap = texelFetch( ao_texture, at, 0 );

            if ( abs( tap.y - depth ) > DEPTH_TOLERANCE * abs( depth ) ) {
                continue;
            }

            sum += tap.x;
            sum_bent += oct_decode( tap.ba );
            weight += 1.0;
        }
    }

    float vis = ( weight > 0.0 ) ? ( sum / weight ) : here.x;
    vec2 bent_oct = ( dot( sum_bent, sum_bent ) > 1e-8 )
        ? oct_encode( normalize( sum_bent ) )
        : here.ba;
    out_ao = vec4( vis, depth, bent_oct.x, bent_oct.y );
}
