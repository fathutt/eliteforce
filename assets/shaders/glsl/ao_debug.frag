#version 450

// The occlusion term, drawn instead of the frame.
//
// NOT DEBUG CLUTTER. A term that is multiplied into a picture is a term nobody
// can read: a wrong one draws convincing dark corners, and every mistake this
// technique invites - a normal that disagrees with the depth, a slice weight
// left out, a horizon clamped on the wrong side of the surface - produces
// exactly that. Both of the errors the reference implementation of this
// algorithm made were found on the term alone and neither was visible in a
// finished frame.
//
// Grey, and the second channel is thrown away: it is the view-space distance
// the blur uses, and drawing it here would make a picture out of two different
// quantities.

layout( set = 0, binding = 0 ) uniform sampler2D ao_texture;

layout( push_constant ) uniform Push {
    float scale;
    float mode; // 1 = scalar GTAO, 2 = world-space bent normal RGB (ENG-65)
} pc;

layout( location = 0 ) out vec4 out_color;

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
    vec2 frame = vec2( textureSize( ao_texture, 0 ) ) * pc.scale;
    vec4 s = texture( ao_texture, gl_FragCoord.xy / frame );

    if ( pc.mode >= 1.5 ) {
        if ( s.g <= 0.001 ) {
            out_color = vec4( 0.5, 0.5, 0.5, 1.0 );
        } else {
            vec3 bn = oct_decode( s.ba );
            out_color = vec4( bn * 0.5 + 0.5, 1.0 );
        }
        return;
    }

    out_color = vec4( s.r, s.r, s.r, 1.0 );
}
