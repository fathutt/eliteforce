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

layout( location = 0 ) out vec4 out_color;

void main()
{
    float ao = texelFetch( ao_texture, ivec2( gl_FragCoord.xy ), 0 ).r;

    out_color = vec4( ao, ao, ao, 1.0 );
}
