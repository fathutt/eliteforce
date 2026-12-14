#!/usr/bin/env python3
"""What a material's colour comes out as on the screen.

WHY THIS FILE EXISTS.

This bench is built out of flat colours. A material says `rgbGen const 0.12` and
a check says "there are at least fifteen thousand pixels of rgb(30, 30, 30) in
the lower half of the frame", and for as long as the renderer wrote what it was
given, thirty was 0.12 times 255 and the check could be written by hand.

That stopped being true the day the pipeline became a pipeline: the scene is lit
in linear light, multiplied by an exposure, run through a tone curve, and
encoded to sRGB on the way out. Under the shipped settings 0.12 lands at 112,
not 30. Every hand-written constant in smoke_headless.sh was suddenly wrong, and not
wrong by a bug - wrong because the pipeline in front of it had grown three
stages that the constant knew nothing about.

The wrong answer is to re-measure forty constants and paste them back in. They
would be wrong again the next time the default exposure moves, and worse, nobody
reading them would be able to tell which ones were a deliberate expectation and
which were a number somebody once saw.

So the checks say what the MATERIAL says - 0.12 - and this file works out what
that has to look like by the time it reaches a screenshot. When the pipeline
changes, the expectations follow it, and a check that fails is a check that
found something.

WHAT THIS DOES NOT DO.

It does not test the curve. It is a model of the curve, and a model cannot catch
a bug it shares with the thing it models. The curve is tested by the tone lane,
which compares frames against each other rather than against arithmetic: the
same input through three settings has to give three different pictures, and each
in the right direction. That lane is the check on the shader. This file is only
here so that every OTHER lane can go on asking its own question - is the floor
drawn, is the shadow on it, did the model appear - without every one of them
becoming an assertion about tone mapping.

The three stages, in the order the frame meets them, are tonemap.frag's exposure
multiply and curve, and gamma.frag's sRGB encode. See those two files; this is
the same arithmetic in Python, and the selftest at the bottom pins the answers
so that an edit to it has to say what it changed.

Usage:
    tone.py <value> [<value> ...]      one channel each, 0..1 or 0..255
    tone.py --rgb R,G,B                one colour, printed as R,G,B
    tone.py --selftest
Options:
    --tonemap N       0 none, 1 Hable, 2 ACES     (default: the shipped 2)
    --exposure X      multiplier before the curve (default: the shipped 1)
    --overbright N    r_overBrightBits            (default: the shipped 0)
    --float           print 0..1 instead of 0..255
    --linear          inputs are light, not levels - the only way to say a
                      value above one and mean it
    --decode          inputs came out of an sRGB texture, so linearise them
                      first: a texel of 204 is 0.604 of light, not 0.8
"""

import sys


# The shipped defaults, and they are read from one place so that a change to
# tr_init.cpp has exactly one place to be mirrored.
DEFAULT_TONEMAP = 2
DEFAULT_EXPOSURE = 1.0
DEFAULT_OVERBRIGHT = 0


def hable_partial(x):
    A, B, C, D, E, F = 0.15, 0.50, 0.10, 0.20, 0.02, 0.30
    return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F


def tone_hable(x):
    # The white point is the input that comes out as one. Hable's own 11.2.
    W = 11.2
    return hable_partial(x) / hable_partial(W)


def tone_aces(x):
    """Balanced Khronos PBR Neutral (r_toneMap 2, matches tonemap.frag)."""
    x = max(0.0, x)
    pivot = 0.18
    toe_contrast = 1.12
    if x < 1e-6:
        x = 0.0
    elif x < pivot:
        x = pivot * ((x / pivot) ** toe_contrast)
    start_compression = 0.45
    if x < start_compression:
        return x
    d = 1.0 - start_compression
    return min(1.0, 1.0 - d * d / (x + d - start_compression))


def tone_aces_rgb(rgb):
    """3-channel Khronos PBR Neutral with highlight desaturation (tonemap.frag)."""
    pivot = 0.18
    toe_contrast = 1.12
    c = []
    for v in rgb:
        v = max(0.0, v)
        if v < 1e-6:
            v = 0.0
        elif v < pivot:
            v = pivot * ((v / pivot) ** toe_contrast)
        c.append(v)
    start_compression = 0.45
    desaturation = 0.18
    peak = max(c)
    if peak < start_compression:
        return c
    d = 1.0 - start_compression
    new_peak = 1.0 - d * d / (peak + d - start_compression)
    scale = new_peak / peak
    c = [v * scale for v in c]
    g = 1.0 - 1.0 / (desaturation * (peak - new_peak) + 1.0)
    return [min(1.0, max(0.0, v * (1.0 - g) + new_peak * g)) for v in c]


def srgb_encode(x):
    """The piecewise curve, not pow(1/2.2). See gamma.frag."""
    if x <= 0.0:
        return 0.0
    if x < 0.0031308:
        return x * 12.92
    return 1.055 * (x ** (1.0 / 2.4)) - 0.055


def srgb_decode(x):
    """The inverse of the encode, which is what a texture unit does on a fetch.

    A colour that came out of an sRGB TEXTURE is not the same input as a colour
    somebody typed into a shader. The byte in the file is an encoded value and
    the sampler linearises it before the shader ever sees it, so a texel of 204
    enters the lighting maths as 0.604 and not as 0.8. See IMGFLAG_LINEAR for
    which images are exempt - those are data and are uploaded UNORM.
    """
    if x <= 0.0:
        return 0.0
    if x <= 0.04045:
        return x / 12.92
    return ((x + 0.055) / 1.055) ** 2.4


def screen(linear, tonemap=DEFAULT_TONEMAP, exposure=DEFAULT_EXPOSURE,
           overbright=DEFAULT_OVERBRIGHT):
    """One channel of scene light, in 0..1, to one channel of screenshot, 0..1.

    The overbright multiply belongs on the same side of the curve as the
    exposure - see the note in tonemap.frag - so when a curve runs it is folded
    into the exposure here, and when none runs gamma.frag applies it instead.
    Either way it is one multiply before the encode, which is why there is only
    one branch below rather than two.
    """
    scale = float(1 << overbright)

    if tonemap == 1:
        return srgb_encode(tone_hable(linear * exposure * scale))
    if tonemap == 2:
        return srgb_encode(tone_aces(linear * exposure * scale))

    return srgb_encode(min(1.0, max(0.0, linear * scale)))


def screen_rgb(vals, tonemap=DEFAULT_TONEMAP, exposure=DEFAULT_EXPOSURE,
               overbright=DEFAULT_OVERBRIGHT):
    """Three channels of scene light -> three channels of screenshot, 0..1."""
    scale = float(1 << overbright)
    if tonemap == 2:
        mapped = tone_aces_rgb([v * exposure * scale for v in vals])
        return [srgb_encode(v) for v in mapped]
    return [screen(v, tonemap=tonemap, exposure=exposure, overbright=overbright)
            for v in vals]


def screen_byte(linear, **kw):
    """The same, rounded the way the renderer's eight-bit write rounds."""
    return int(screen(linear, **kw) * 255.0 + 0.5)


def light(level, **kw):
    """A level on the screen back to the quantity of light behind it, 0..1.

    THE DIRECTION THAT MATTERS FOR MEASURING A DIFFERENCE, and it is not the
    same question as "what does this material look like". A tone curve is
    steepest at the bottom and nearly flat at the top, so two surfaces whose
    LIGHT differs by the same amount land far apart in the darks and almost on
    top of each other in the brights. A check that reads a span in levels is
    therefore reading the curve as much as the thing it is about - which is how
    a model whose shading did not change at all came back "flatter" the day a
    curve went on.

    So a check about how much a surface's LIGHTING varies converts back to here
    first. By bisection rather than by inverting three formulae: the forward
    direction is monotonic, which is all a bisection needs, and one arithmetic
    to keep right is better than two.

    Anything at or above the level full light produces has no answer - the curve
    is flat there and every value above it lands on the same byte - so the top
    of the range comes back as the SMALLEST light that produced it and not more.
    That is what the half-level tolerance below is for, and it is not a fudge:
    without it a level of 255 asks for a value the arithmetic reaches only in
    the limit, the bisection walks to the top of its range, and one saturated
    white pixel comes back as sixty-four times full light. Measured before the
    tolerance was there: a box with a white pointer in it averaged 2321 out of
    255, and the check reading it failed on an upper bound. Half a level is the
    resolution of the thing being inverted.
    """
    target = level / 255.0 if level > 1.0 else float(level)
    tol = 0.5 / 255.0
    lo, hi = 0.0, 64.0
    for _ in range(64):
        mid = 0.5 * (lo + hi)
        if screen(mid, **kw) < target - tol:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def _parse(value, linear=False):
    """A material's value, either 0..1 as written in a shader or 0..255.

    Anything over one is taken as a byte level, because no shader asks for
    rgbGen const ( 30 30 30 ) and every check that names a colour names bytes.

    --linear turns that off, and it exists because the guess is wrong in exactly
    one place: light ABOVE full. A lighting sum of 1.67 is a real thing this
    renderer produces - see the menu model - and read as a byte level it becomes
    0.0065, which is black. When the caller is talking about light rather than
    about a colour, it has to say so.
    """
    v = float(value)
    if linear:
        return v
    return v / 255.0 if v > 1.0 else v


def selftest():
    """The arithmetic, pinned.

    These are what the formulae above give, not what a frame gave - and that is
    the honest description of them. The frames are what the LANES assert: every
    check that asks this file for a number then compares it against a
    screenshot, so a wrong answer here fails the run that uses it, loudly, with
    a picture attached. What the selftest is for is the other direction - an
    edit to this file that changes an answer has to change a line here too, and
    then explain why in the commit.

    The values chosen are the ones the bench actually asks for: the shadow
    lane's floor at rgbGen const 0.12, the external HDR lightmap at 1/pi, and a
    full channel, which is every rgbGen const that names a primary.
    """
    failures = 0

    def check(what, got, want, tol=1):
        nonlocal failures
        if abs(got - want) > tol:
            print("  %s: %s, wanted %s" % (what, got, want))
            failures += 1

    # The identities. Black stays black under every setting there is, and that
    # is worth a line because an encode with a sign error passes everything
    # else.
    for curve in (0, 1, 2):
        check("black through curve %d" % curve,
              screen_byte(0.0, tonemap=curve), 0)

    # No curve and no overbright is the sRGB encode alone: 0.5 linear is 188,
    # which is the number that says the encode is the piecewise sRGB one and
    # not a 2.2 power (which would give 186).
    check("half, no curve", screen_byte(0.5, tonemap=0), 188)

    # One goes to one with no curve. With PBR Neutral (mode 2) it compresses
    # smoothly above 0.45 so highlights never clip hard.
    check("one, no curve", screen_byte(1.0, tonemap=0), 255)
    check("one, PBR Neutral", screen_byte(1.0, tonemap=2), 220)

    # PBR Neutral saturates gradually toward 1.0 at high scene radiance.
    check("ten, PBR Neutral", screen_byte(10.0, tonemap=2), 252)

    # THE ONES THE BENCH ASKS FOR.
    #
    # rgbGen const 0.12: the shadow lane's floor under PBR Neutral + toe 1.12.
    check("0.12, shipped", screen_byte(0.12), 95, tol=1)

    # The external HDR lightmap is a flat 1.0 and the loader multiplies by
    # 1/pi (in the 1:1 midtone region 0.18..0.45).
    check("1/pi, shipped", screen_byte(1.0 / 3.14159265), 153, tol=1)

    # Full in one channel: the fixture's cyan prop and every other rgbGen const
    # that names a primary.
    check("full channel, shipped", screen_byte(1.0), 220, tol=1)

    # Hable needs about twice the light for the same picture.
    check("half through Hable", screen_byte(0.5, tonemap=1), 115, tol=1)

    # Overbright is a multiply before the curve, so two bits of it is four
    # times the light and NOT four times the level.
    check("0.12 with two overbright bits",
          screen_byte(0.12, overbright=2), 184, tol=1)

    # Exposure and overbright are the same multiply. A pipeline that applied
    # one of them after the curve would fail this and nothing else.
    check("exposure 4 equals two overbright bits",
          screen_byte(0.12, exposure=4.0),
          screen_byte(0.12, overbright=2), tol=0)

    # THE ROUND TRIP, which is what light() is for and the only thing that can
    # catch it drifting from screen(). Five values across the range, out and
    # back, to within a level.
    for v in (0.02, 0.12, 0.3, 0.6, 0.95):
        check("round trip at %.2f" % v,
              screen_byte(light(screen_byte(v))), screen_byte(v))

    # THE TOP OF THE RANGE, in both pipelines.
    check("white, no curve", int(light(255, tonemap=0) * 255 + 0.5), 254, tol=2)
    check("white through PBR Neutral", int(light(255, tonemap=2) * 10 + 0.5), 640, tol=50)

    # A COLOUR OUT OF A TEXTURE vs typed by hand.
    check("204 from a texture", screen_byte(srgb_decode(204 / 255.0)), 198, tol=1)
    check("204 typed by hand", screen_byte(0.8), 213, tol=1)

    if failures:
        print("tone: %d failure(s)" % failures)
        return 1

    print("tone: 22 check(s), 0 failure(s)")
    return 0


def main(argv):
    tonemap = DEFAULT_TONEMAP
    exposure = DEFAULT_EXPOSURE
    overbright = DEFAULT_OVERBRIGHT
    as_float = False
    linear = False
    decode = False
    rgb = None
    values = []

    i = 1
    while i < len(argv):
        a = argv[i]
        if a == "--selftest":
            return selftest()
        elif a == "--tonemap" and i + 1 < len(argv):
            tonemap = int(argv[i + 1]); i += 2
        elif a == "--exposure" and i + 1 < len(argv):
            exposure = float(argv[i + 1]); i += 2
        elif a == "--overbright" and i + 1 < len(argv):
            overbright = int(argv[i + 1]); i += 2
        elif a == "--float":
            as_float = True; i += 1
        elif a == "--linear":
            linear = True; i += 1
        elif a == "--decode":
            decode = True; i += 1
        elif a == "--rgb" and i + 1 < len(argv):
            rgb = argv[i + 1]; i += 2
        elif a in ("-h", "--help"):
            print(__doc__)
            return 0
        else:
            values.append(a); i += 1

    kw = dict(tonemap=tonemap, exposure=exposure, overbright=overbright)

    if rgb is not None:
        parts = rgb.split(",")
        if len(parts) != 3:
            print("--rgb wants R,G,B", file=sys.stderr)
            return 2
        vals = [_parse(p, linear) for p in parts]
        if decode:
            vals = [srgb_decode(v) for v in vals]
        floats = screen_rgb(vals, **kw)
        out = floats if as_float else [int(v * 255.0 + 0.5) for v in floats]
        print(",".join(("%.6f" % v) if as_float else str(v) for v in out))
        return 0

    if not values:
        print(__doc__)
        return 2

    for v in values:
        x = _parse(v, linear)
        if decode:
            x = srgb_decode(x)
        if as_float:
            print("%.6f" % screen(x, **kw))
        else:
            print(screen_byte(x, **kw))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
