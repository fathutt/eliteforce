// HOW MUCH OF A POINT LIGHT REACHES A DISTANCE - one answer, two curves, and
// both paths through this renderer call it.
//
// WHY IT IS SHARED. This renderer sums its dynamic lights in the material's own
// fragment shader on one path and draws them one pass each on the other, and
// until this file existed the two disagreed about how bright a lamp is by more
// than a factor of forty. That is not two opinions about a curve; it is one of
// them being wrong, and a picture that changes when a device reports fewer
// descriptor sets is a picture nobody can reason about.
//
// THE INVERSE-SQUARE FORM IS TAKEN FROM DFX, dfx_Falloff in
// resource/shaders/vk/world.frag, commit 9b2621c. Both trees are GPL v2 without
// "or later", so it moves freely between them - see claude/DFX-DF3-Reuse.md.
// What was worth taking is the NORMALISATION: it is anchored at the CENTRE,
// giving exactly one at the light and exactly nought at the radius, so a lamp
// keeps the strength whoever placed it chose and only the shape between changes.
// The version this replaced was anchored at half the radius, and it needed a
// reference distance nobody could justify and a ceiling to survive its own
// singularity. This needs neither.
//
// THE TWO CURVES, and the choice is r_dlightFalloff.
//
// 0, the one id Tech 3 shipped: 1 - d^2/r^2. Flat-ish near the light, straight
// to nothing at the radius, no singularity anywhere. Every material in both
// retail games was authored by somebody looking at this curve, which is the only
// argument for it and a strong one.
//
// 1, inverse square with a window. Light from a point falls as 1/d^2 and never
// reaches zero, so a renderer that cuts it off at a radius - which this one
// must, because the radius is what culls the light - leaves a visible step at
// the boundary unless something takes it down smoothly. The window is what does
// that, and the factor in the denominator controls how tightly the light
// collects around its source (10.0 keeps a clear inverse-square falloff while
// letting sabers and lamps reach nearby floors and walls instead of dying early).
//
// Everything is in terms of t^2 - the squared distance over the squared radius -
// because that is what the callers have and because nothing here needs a square
// root.

float lightFalloff( float sqrDist, float sqrRadius, float mode )
{
    float t2 = clamp( sqrDist / max( sqrRadius, 1e-6 ), 0.0, 1.0 );

    if ( mode < 0.5 ) {
        return 1.0 - t2;
    }

    float window = 1.0 - t2;

    return window * window / ( 1.0 + 10.0 * t2 );
}
