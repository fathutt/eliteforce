#version 450

// GROUND TRUTH AMBIENT OCCLUSION, from the depth buffer and nothing else.
//
// WHAT IT COMPUTES, and why that is not what a screen-space occlusion pass
// usually computes. SSAO asks "how many neighbouring points turned out to be
// nearer than me" - a number with no physical meaning and a knob for every
// artefact it produces. This computes the visibility integral itself: the
// cosine-weighted hemisphere is cut by planes through the view vector, and each
// slice is solved IN CLOSED FORM once its two horizons are known. The march
// looks for two angles; everything after that is exact.
//
// Written from Jimenez, Wu, Pesce and Jarabo, SIGGRAPH 2016, "Practical
// Real-Time Strategies for Accurate Indirect Occlusion". NVIDIA's HBAO+ is
// proprietary and not one line of it was read: this tree is GPLv2 without "or
// later" and could not take it even if we wanted to. An algorithm from a
// published paper is another matter.
//
// THE PROPERTY TO HOLD ON TO: an unoccluded surface gives exactly one, at any
// orientation. That is a number a check can be written against, and it is what
// catches the two mistakes this is easiest to make - both of which draw a
// perfectly plausible picture with dark corners.

layout( set = 0, binding = 0 ) uniform sampler2D depth_texture;

layout( push_constant ) uniform Push {
    // The two numbers that turn a depth-buffer value back into a distance:
    // viewZ = c / ( depth + b ). Taken from the projection matrix by the
    // caller, exactly as the liquid shader already does it, so that this pass
    // does not have to be told the whole matrix.
    float depthB;
    float depthC;

    // And the two that turn a normalised device coordinate into the x and y of
    // that point at that distance: the reciprocals of the projection's first
    // two diagonal terms.
    float invProjX;
    float invProjY;

    // How far, in world units, a point may be and still occlude.
    float radius;

    // The exponent on the finished term. One is the integral as it is; the rest
    // is taste, and it is a separate number from the radius on purpose - one
    // changes what is measured and the other changes how it is shown.
    float strength;

    // How many slices and how many steps along each. Floats because a push
    // constant block of mixed types is a block with padding rules, and these
    // two are small integers either way.
    float slices;
    float steps;

    // HOW MANY OF THE FRAME'S PIXELS ONE OF THIS PASS'S PIXELS COVERS, along
    // each axis: one, or two.
    //
    // The whole of this shader works in the DEPTH BUFFER's pixel grid - the
    // march steps in its texels, the radius is converted into its pixels, the
    // edge test is against its size - and none of that changes when the target
    // is smaller. What changes is one line: which depth-buffer pixel this
    // fragment is standing on. Everything after it is the same arithmetic on
    // the same numbers, which is why a half-sized term is not an approximation
    // of a different quantity but the same integral evaluated in fewer places.
    float scale;
    float pad0;
    float pad1;
    float pad2;

    // ENG-65: Camera world-space basis matching view_position's reconstructed
    // axes (x = +right, y = -up, z = +forward) so the bent normal leaves this
    // pass directly in world space.
    vec4 camRight;
    vec4 camNegUp;
    vec4 camForward;
} pc;

layout( location = 0 ) out vec4 out_ao;

const float PI = 3.14159265359;
const float MIN_ELEVATION = 0.03;

vec2 oct_encode( vec3 n )
{
    n /= ( abs( n.x ) + abs( n.y ) + abs( n.z ) + 1e-6 );
    if ( n.z < 0.0 ) {
        vec2 s = vec2( ( n.x >= 0.0 ) ? 1.0 : -1.0, ( n.y >= 0.0 ) ? 1.0 : -1.0 );
        n.xy = ( 1.0 - abs( n.yx ) ) * s;
    }
    return n.xy;
}

// The view-space position of a pixel, from its depth.
//
// gl_FragCoord is in pixels with the origin at a corner; the normalised device
// coordinate is twice that over the size, minus one. Vulkan's y runs the same
// way as the frame buffer's, so there is no flip here - and if there were, it
// would cancel: everything below is built out of differences of this function.
vec3 view_position( vec2 pixel, vec2 inv_size )
{
    // THE POINT THIS RETURNS IS THE CENTRE OF THE TEXEL THAT WAS FETCHED, and
    // that is not a rounding nicety, it is the whole of a bug that made a
    // radius of one pixel darker than a radius of eight.
    //
    // texelFetch takes an integer, so it truncates; the reconstruction used to
    // take the float it was given. At a large radius the two disagree by less
    // than a pixel out of two hundred and nothing shows. At a small radius the
    // march never leaves the pixel it started from - the offsets are quarters
    // of a pixel and every fetch comes back with the SAME depth - and yet the
    // difference between the two reconstructed points is not zero, because the
    // fractional part still moved the normalised device coordinate. So the
    // march built a direction out of a depth it had not sampled: a vector lying
    // flat at the pixel's own distance, which off the centre of the frame has a
    // large component along the view vector and is therefore read as a horizon
    // most of the way up the sky. An open floor went dark at the radius that
    // cannot see anything at all.
    //
    // Snapped, a sub-pixel offset gives back the pixel itself, the difference
    // is exactly zero, and the length test below discards it.
    vec2 texel = floor( pixel );
    float depth = texelFetch( depth_texture, ivec2( texel ), 0 ).r;
    float z = pc.depthC / max( depth + pc.depthB, 1e-6 );

    vec2 ndc = ( texel + 0.5 ) * inv_size * 2.0 - 1.0;

    return vec3( ndc.x * z * pc.invProjX, ndc.y * z * pc.invProjY, z );
}

// The normal, from the same field.
//
// FROM DEPTH RATHER THAN FROM THE G-BUFFER, and that is deliberate rather than
// a shortcut: a normal that came from anywhere else can disagree with the
// depth, and where the two disagree the horizon search walks into its own
// surface and finds occlusion that is not there. A normal derived from the
// depth cannot disagree with it.
//
// The nearer of the two neighbours on each axis, which is what stops a
// silhouette from tilting the normal at the pixel next to it: at an edge one of
// the two differences spans the gap and the other does not, and the one that
// does not is the surface this pixel is on.
vec3 view_normal( vec3 p, vec2 pixel, vec2 inv_size )
{
    vec3 l = view_position( pixel - vec2( 1.0, 0.0 ), inv_size );
    vec3 r = view_position( pixel + vec2( 1.0, 0.0 ), inv_size );
    vec3 d = view_position( pixel - vec2( 0.0, 1.0 ), inv_size );
    vec3 u = view_position( pixel + vec2( 0.0, 1.0 ), inv_size );

    vec3 dx = ( abs( r.z - p.z ) < abs( p.z - l.z ) ) ? ( r - p ) : ( p - l );
    vec3 dy = ( abs( u.z - p.z ) < abs( p.z - d.z ) ) ? ( u - p ) : ( p - d );

    vec3 n = normalize( cross( dx, dy ) );

    // Towards the eye. Which way the cross product came out depends on the
    // handedness of the projection and on which neighbours were picked, and
    // this pass has no business knowing either.
    return ( dot( n, p ) > 0.0 ) ? -n : n;
}

// Interleaved gradient noise: one rotation per pixel, no temporal term.
//
// A temporal term would be cheaper for the same quality and is not available
// here: this bench compares frames, and an effect that differs from frame to
// frame cannot be photographed. There is also nothing to accumulate it in.
float dither( vec2 pixel )
{
    return fract( 52.9829189 * fract( dot( pixel, vec2( 0.06711056, 0.00583715 ) ) ) );
}

void main()
{
    vec2 size = vec2( textureSize( depth_texture, 0 ) );
    vec2 inv_size = 1.0 / size;

    // THIS FRAGMENT'S PIXEL, IN THE DEPTH BUFFER'S GRID, which is the one place
    // the size of this target is allowed to matter.
    //
    // At a scale of one this is gl_FragCoord.xy as it was: the centre of a
    // pixel is at a half, and view_position floors it back to the same texel.
    // At two it lands on one of the four depth pixels the fragment covers,
    // consistently the same corner of every quad - a half-pixel offset of the
    // whole field, which is what any fixed choice costs and is not visible in a
    // term that is about to be averaged five ways across.
    vec2 pixel = ( floor( gl_FragCoord.xy ) + 0.5 ) * pc.scale;

    float depth = texelFetch( depth_texture, ivec2( pixel ), 0 ).r;

    // NOTHING WAS DRAWN HERE. The depth buffer holds its clear value, the
    // reconstruction gives a distance at the far plane, and a horizon search
    // against the sky finds nothing anyway - but it finds it slowly. Answering
    // one here is both correct and most of the cost of a frame of sky.
    // Nought, because depth runs backwards (vk_local.h): the far plane is 0.
    if ( depth <= 0.0 ) {
        out_ao = vec4( 1.0, 0.0, 0.0, 0.0 );
        return;
    }

    vec3 p = view_position( pixel, inv_size );

    vec3 n = view_normal( p, pixel, inv_size );
    vec3 v = normalize( -p );

    // The radius in PIXELS at this distance, which is what the march steps in.
    // A sphere of a fixed world size covers fewer pixels the further away it
    // is, and a march in world units would be a march of a different length in
    // every part of the frame.
    // abs() ON THE DISTANCE AND NOT BECAUSE IT IS NEGATIVE HERE. It is not:
    // this reconstruction hands back a positive z, so what it builds is view
    // space mirrored through the plane of the screen. Everything downstream is
    // built out of differences and cross products taken in pairs, so the mirror
    // cancels and the geometry is the same either way - but this one line is
    // about a LENGTH, and a length taken from a coordinate is the one place
    // where the convention would show. Measured: removing the abs() changes
    // nothing in any frame, which is the point of it being here.
    float world_per_pixel = 2.0 * abs( p.z ) * pc.invProjX / size.x;
    float radius_px = ( world_per_pixel > 0.0 ) ? ( pc.radius / world_per_pixel ) : 0.0;

    // Two pixels is the floor and a sixteenth of the frame the ceiling. Below
    // the floor the march samples the pixel it started from; above the ceiling
    // it costs a great deal to reach points that are behind other points.
    radius_px = clamp( radius_px, 2.0, size.x * 0.0625 );

    int slice_count = int( max( pc.slices, 1.0 ) );
    int step_count = int( max( pc.steps, 1.0 ) );

    float noise = dither( pixel );
    float visibility = 0.0;
    float open_sky = 0.0;
    vec3 bent_view = vec3( 0.0 );
    float bent_weight = 0.0;

    for ( int slice = 0; slice < slice_count; ++slice ) {
        float phi = PI * ( float( slice ) + noise ) / float( slice_count );
        vec2 dir = vec2( cos( phi ), sin( phi ) );

        // The slice's direction in VIEW space, which is not the same direction
        // and is the whole of the correction below. A step of one pixel to the
        // right is a step of a different length in view space depending on
        // where in the frame it is taken, because the projection is a
        // perspective one.
        // THE SAME STEP IN VIEW SPACE, and the two reciprocals are divided by
        // the frame's two sides rather than used bare.
        //
        // What the march moves by is ONE PIXEL, and a pixel's width in view
        // space is 2 / width of a normalised device coordinate and then
        // 1 / p[0] of a view unit - both factors, not the second alone. Written
        // with only the projection terms this direction carries the aspect
        // ratio twice over: a step of a pixel across is not sixteen ninths of a
        // step of a pixel up, it is exactly the same length, because that is
        // what an aspect-corrected projection means. The frame is wider in the
        // same proportion as the view is.
        //
        // So for every projection this game builds, the two factors cancel and
        // this vector is ( dir, 0 ) times a constant. It is written out anyway
        // because the cancellation is a PROPERTY of the projection and not a
        // rule, and a fixed-aspect or anamorphic one would break it silently -
        // and because the version that assumed it tilted every slice plane by
        // an angle that grew towards the corners of the frame.
        vec3 screen_dir = vec3( dir.x * pc.invProjX / size.x,
                                dir.y * pc.invProjY / size.y, 0.0 );

        // AND THEN FLATTENED AGAINST THE VIEW VECTOR, which is the half of this
        // correction that was missing and the half that is worth more.
        //
        // The angle the integral is taken over is measured in the plane
        // PERPENDICULAR TO THE VIEW RAY at this pixel, and that plane is only
        // the screen plane at the centre of the frame. Everywhere else the view
        // ray is tilted, and the same even fan of screen directions arrives in
        // that plane as an ellipse for a second reason on top of the aspect
        // ratio - one that grows with distance from the principal point and is
        // therefore invisible in the middle of any picture anyone looks at.
        //
        // Measured on a flat wall filling the frame, with only the aspect term:
        // exactly 255 at the centre and 219 at the corners, in a smooth
        // rotationally symmetric bowl. Fourteen per cent of vignetting on a
        // surface with nothing in front of it, and no amount of sampling moves
        // it, because it is the wrong measure rather than a noisy one.
        vec3 slice_dir = screen_dir - v * dot( screen_dir, v );
        float slice_len2 = dot( slice_dir, slice_dir );

        if ( slice_len2 <= 0.0 ) {
            continue;
        }

        // THE WEIGHT, and it is not a refinement.
        //
        // The integral is over planes turned evenly about the VIEW vector; this
        // loop turns a SCREEN direction evenly, and the projection of a circle
        // on screen onto the plane perpendicular to the view is an ellipse. Off
        // the centre of the frame the planes bunch up along one axis and thin
        // out along the other. The correction is exact and costs nothing,
        // because it is the reciprocal square of a length this loop has already
        // computed: dpsi/dphi = det(projection) / |projected direction|^2, and
        // the determinant is a constant that cancels in the weighted mean.
        //
        // Without it an unoccluded floor at the bottom of the frame reads 0.981
        // instead of 1, and no number of slices fixes it - it is a bias, not
        // noise.
        float weight = 1.0 / slice_len2;

        // The plane of this slice, and the normal projected into it.
        //
        // slice_dir AND NOT vec3( dir, 0 ), which is what this said first and
        // what made an open floor collapse to a tenth while a wall facing the
        // camera came out exact.
        //
        // A step of one pixel across the screen is a step in view space of
        // ( dir.x / p[0], dir.y / p[5], 0 ) at that depth - the two reciprocals
        // differ by the aspect ratio, sixteen to nine here - so the plane that
        // contains the view ray and that step is NOT the plane containing the
        // view ray and ( dir, 0 ). Everything measured inside the slice - the
        // tangent, the sign of gamma, which side each horizon is on - is
        // measured against that plane, so getting it wrong tilts the whole
        // frame of reference and the closed form solves the wrong triangle.
        //
        // The weight below was already computed from slice_dir, which is what
        // made this hard to see: half the geometry was corrected and half was
        // not.
        vec3 slice_normal = normalize( cross( slice_dir, v ) );
        vec3 proj_n = n - slice_normal * dot( n, slice_normal );
        float proj_len = length( proj_n );

        if ( proj_len < 1e-5 ) {
            continue;
        }

        vec3 proj_dir = normalize( proj_n );

        // gamma: where the projected normal sits relative to the view vector,
        // measured inside the slice. sign() is what makes it signed, and the
        // axis it is signed about is the slice's own tangent.
        vec3 tangent = cross( v, slice_normal );
        float gamma = acos( clamp( dot( proj_dir, v ), -1.0, 1.0 ) )
            * sign( dot( proj_dir, tangent ) );

        // The two horizons, searched outwards from this pixel in both
        // directions along the slice. cos_h starts at the view vector, which is
        // the answer for a horizon that finds nothing: the tangent plane.
        float cos_h1 = -1.0;
        float cos_h2 = -1.0;

        for ( int step = 1; step <= step_count; ++step ) {
            // Evenly in pixels rather than evenly in angle, and offset by the
            // per-pixel noise so that neighbouring pixels do not all sample the
            // same rings - which is what the blur afterwards averages away.
            float t = ( float( step ) - 0.5 + noise ) / float( step_count );
            vec2 offset = dir * radius_px * t;

            // THE MINUS SIDE IS THE FIRST HORIZON, and the two used to be the
            // other way round.
            //
            // h1 is negated below and h2 is not, so h1 has to be the side the
            // slice's tangent points AWAY from. tangent is the component of the
            // slice direction perpendicular to the view - that is, +dir - so
            // +dir is the positive horizon and -dir the negative one.
            //
            // Swapped, the two sides are mirror images of each other whenever
            // the surface faces the camera, so a wall came out exact and only a
            // grazing surface said anything was wrong: an open floor read a
            // tenth instead of one.
            vec2 at1 = pixel - offset;
            vec2 at2 = pixel + offset;

            // OFF THE EDGE OF THE FRAME IS NOT A HORIZON, and this is the check
            // that was missing when an open floor read nine hundredths instead
            // of one.
            //
            // texelFetch outside the image is undefined, and what this driver
            // returns for it is zero - which reconstructs as a point almost at
            // the eye, well inside the radius, at a steep angle. That is a
            // false horizon, and near the bottom of the frame, where the floor
            // is close and the radius therefore spans two hundred pixels, half
            // the march lands there. The surface came out almost black while
            // the same floor in the middle of the frame was exactly one.
            //
            // Skipped rather than clamped to the edge: clamping would sample a
            // real pixel and pretend the ray reached it, which is a horizon
            // made of the frame's shape rather than of the scene's.
            bool in1 = all( greaterThanEqual( at1, vec2( 0.0 ) ) )
                && all( lessThan( at1, size ) );
            bool in2 = all( greaterThanEqual( at2, vec2( 0.0 ) ) )
                && all( lessThan( at2, size ) );

            vec3 s1 = in1 ? view_position( at1, inv_size ) : p;
            vec3 s2 = in2 ? view_position( at2, inv_size ) : p;

            vec3 d1 = s1 - p;
            vec3 d2 = s2 - p;

            float len1 = length( d1 );
            float len2 = length( d2 );

            // Beyond the radius a point does not occlude, and the falloff is
            // what stops a distant wall from casting a hard band across the
            // floor in front of it. A point outside is not clamped to the
            // horizon it would have made; it is ignored.
            // AND IT HAS TO BE ABOVE THE TANGENT PLANE TO BE A HORIZON AT ALL.
            //
            // A point level with this one does not occlude it - it is what the
            // sky would look like through a hole in the floor at exactly floor
            // height - and on a flat surface every sample is that point. The
            // horizon it makes is the tangent plane, which is also what the
            // clamp further down puts it at, so in exact arithmetic the two
            // agree and it does not matter.
            //
            // In a depth buffer they do not agree. The plane is quantised, so
            // half the coplanar samples come back a fraction above it and half
            // a fraction below, and the ones above raise the horizon while the
            // ones below are clamped back to it. A symmetric error meets a
            // one-sided response, and a flat wall with nothing in front of it
            // came back speckled between 250 and 255 instead of at 255.
            //
            // MIN_ELEVATION is that fraction as a sine: about one and three
            // quarter degrees above the tangent plane before a sample is
            // allowed to be a horizon. It is a constant and not a setting -
            // it is the width of the depth buffer's own noise, and there is
            // nothing here for a player to have an opinion about.
            if ( in1 && len1 > 1e-5 && len1 < pc.radius
                && dot( d1, n ) > MIN_ELEVATION * len1 ) {
                float c = dot( d1 / len1, v );
                cos_h1 = max( cos_h1, c );
            }

            if ( in2 && len2 > 1e-5 && len2 < pc.radius
                && dot( d2, n ) > MIN_ELEVATION * len2 ) {
                float c = dot( d2 / len2, v );
                cos_h2 = max( cos_h2, c );
            }
        }

        // The horizons as angles, each held inside a quarter turn of the
        // projected normal: a horizon further round than that is behind the
        // surface and contributes nothing but a wrong sign.
        float h1 = -acos( clamp( cos_h1, -1.0, 1.0 ) );
        float h2 = acos( clamp( cos_h2, -1.0, 1.0 ) );

        h1 = gamma + max( h1 - gamma, -0.5 * PI );
        h2 = gamma + min( h2 - gamma, 0.5 * PI );

        // AND THE INNER INTEGRAL IN CLOSED FORM, which is the whole reason this
        // is not a sampling method. Given the two horizons the cosine-weighted
        // visibility of the slice is exact:
        //
        //   a(h) = -cos( 2h - gamma ) + cos( gamma ) + 2 h sin( gamma )
        //
        // and the slice contributes ( a(h1) + a(h2) ) * |projected normal| / 4.
        float a1 = -cos( 2.0 * h1 - gamma ) + cos( gamma ) + 2.0 * h1 * sin( gamma );
        float a2 = -cos( 2.0 * h2 - gamma ) + cos( gamma ) + 2.0 * h2 * sin( gamma );

        visibility += weight * proj_len * 0.25 * ( a1 + a2 );

        // ENG-65: Jimenez et al. (SIGGRAPH 2016) slice bent normal: midpoint of
        // the two clamped horizons lifts back to exact `n` when unoccluded
        // (h1 = gamma - pi/2, h2 = gamma + pi/2) and steers away from occluders.
        float bent_angle = 0.5 * ( h1 + h2 );
        vec3 bent_slice = ( v * cos( bent_angle ) + tangent * sin( bent_angle ) ) * proj_len
                        + slice_normal * dot( n, slice_normal );
        bent_view += weight * bent_slice;
        bent_weight += weight;

        // AND THE SAME SLICE WITH NOTHING IN FRONT OF IT, which is what this
        // one is divided by rather than by the sum of the weights.
        //
        // THE RATIO IS THE POINT. Substitute the tangent plane for both
        // horizons - h = gamma +- pi/2 - and the closed form collapses to
        // cos(gamma) + gamma sin(gamma) per slice. Averaged over ALL slices
        // that is exactly one at any tilt, which is the identity this method
        // rests on; averaged over THREE it is not, and the residual is a
        // sampling error, not a bias.
        //
        // Divided by the weights, that error reaches the frame as noise, and
        // then the clamp below eats the half of it that points upwards and
        // keeps the half that points down. On a flat wall filling the frame
        // that came out as a smooth bowl: exactly 255 at the centre, where the
        // normal is the view vector and every slice agrees, falling to 219 in
        // the corners, where they do not. It looks exactly like vignetting and
        // it is a clamp acting on noise.
        //
        // Divided by what the same slices would have said about an open sky,
        // the error is in both halves of the fraction and cancels: an
        // unoccluded surface reads one PER PIXEL, at three slices, at any
        // orientation, before any blur. Two extra trigonometric calls per slice
        // and not one extra tap.
        open_sky += weight * proj_len * ( cos( gamma ) + gamma * sin( gamma ) );
    }

    visibility = ( open_sky > 1e-6 ) ? ( visibility / open_sky ) : 1.0;
    visibility = clamp( visibility, 0.0, 1.0 );

    if ( pc.strength != 1.0 ) {
        visibility = pow( visibility, pc.strength );
    }

    vec3 bn_view = ( bent_weight > 1e-6 && dot( bent_view, bent_view ) > 1e-8 )
        ? normalize( bent_view )
        : n;
    vec3 bn_world = bn_view.x * pc.camRight.xyz
                  + bn_view.y * pc.camNegUp.xyz
                  + bn_view.z * pc.camForward.xyz;
    float bn_len = length( bn_world );
    bn_world = ( bn_len > 1e-5 ) ? ( bn_world / bn_len ) : vec3( 0.0, 0.0, 1.0 );
    vec2 bn_oct = oct_encode( bn_world );

    // Channels: r = visibility, g = view-space depth (for bilateral blur),
    // ba = octahedral world-space bent normal (ENG-65).
    out_ao = vec4( visibility, p.z, bn_oct.x, bn_oct.y );
}
