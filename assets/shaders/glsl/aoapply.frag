#version 450

// THE OCCLUSION TERM, MULTIPLIED INTO THE FRAME.
//
// The third and last of the three passes, and the only one after which anybody
// can see the first two.
//
// WHERE IT LANDS. Into the colour target of the world pass, in the gap between
// the opaque surfaces and the transparent ones - the same gap the term was
// computed in. Two things follow from that and both are the point:
//
//   a pane of glass is not darkened by the corner behind it, because it has not
//   been drawn yet;
//
//   and the head-up display is not darkened at all, because it is drawn later
//   still, in a different pass, over the finished picture.
//
// HOW IT LANDS is a blend rather than a shader: the pipeline is built with
// DST_COLOR times ZERO, so what the driver computes is frame * term and this
// shader's whole job is to say what the term is. A version that read the colour
// and wrote it back would be reading the attachment it is writing, which is
// undefined and, on a tiled architecture, wrong in a way that shows.
//
// Alpha is left where it is - ZERO times the source plus ONE times the
// destination - because the colour target's alpha is not a colour and nothing
// downstream reads it as one.

layout( set = 0, binding = 0 ) uniform sampler2D ao_texture;

layout( push_constant ) uniform Push {
    // Nought applies none of it and one applies all of it. It is not
    // r_aoStrength - that one is an exponent on the term itself and lives in
    // ao.frag, where it changes what the blur then averages. This is the mix,
    // and it is here so that the same computed term can be turned down without
    // recomputing it.
    float amount;

    // How many of this frame's pixels one pixel of the term covers, along each
    // axis: one, or two. See the fetch below.
    float scale;
} pc;

layout( location = 0 ) out vec4 out_color;

void main()
{
    // FETCHED BY COORDINATE RATHER THAN BY INDEX, because the term is not
    // always the size of the frame.
    //
    // texelFetch takes an integer and cannot interpolate, so at half size it
    // would give every square of four pixels one value and the picture would
    // have visible steps along every edge of every shadow. A normalised
    // coordinate through a linear sampler gives the bilinear stretch, which is
    // the whole of the upsample: the term is low-frequency by nature and the
    // one thing it must not do is arrive in squares.
    //
    // At a scale of one this lands exactly on texel centres, so the sampler
    // returns the texel itself and nothing is filtered at all - the full-size
    // path is the same picture it was, to the byte.
    vec2 frame = vec2( textureSize( ao_texture, 0 ) ) * pc.scale;
    float visibility = texture( ao_texture, gl_FragCoord.xy / frame ).r;

    // Mixed towards one rather than scaled: at an amount of nought this has to
    // be exactly the identity, so that turning the setting down is the same
    // picture as turning the feature off. Scaled, it would be a frame
    // multiplied by nought.
    visibility = mix( 1.0, visibility, clamp( pc.amount, 0.0, 1.0 ) );

    out_color = vec4( visibility, visibility, visibility, 1.0 );
}
