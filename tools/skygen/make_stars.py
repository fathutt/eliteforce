#!/usr/bin/env python3
"""The star field behind the cockpit, generated rather than photographed.

WHAT IT REPLACES. Jedi Outcast draws the space behind the Raven's canopy as six
quads wrapped around the scene, wearing textures/kejim/stars_scroll: one 1024
JPEG laid down TWICE, at scale 4 and at scale 8, creeping at 0.0195 and 0.05.
That is the "parallax" a player sees - two speeds of the same picture - and the
same material is on Desann's shuttle (models/map_objects/cinematics/
imp_shuttle.md3, surfaces box05 and mesh01) and on two Academy maps. Measured,
not remembered: tools are starcensus.py and starwide.py, and they read the
retail install in place.

Ours has to be OURS - a retail texture cannot enter this repository - and it has
to be a CUBE, because a cube sampled by view direction has no scroll to give
away the box and no seam to hide.

    make_stars.py <outdir>/<base> [--size N] [--seed N] [--stars N] [--check]

writes <base>_rt.png, _bk.png, _lf.png, _ft.png, _up.png and _dn.png, which is
the naming and the orientation R_BuildSkyCubemap reads.

HOW THE ORIGINALS WERE MADE, because it decides what this must not do. John
Dykstra, on the 1977 miniature work: the star field was a separate element on a
sister camera, and the camera got the nodal point's ROLL, PITCH AND YAW only -
"No track moves are necessary on the stars, as they are at an infinite distance
and traveling toward them or away from them will not noticeably change their
position in frame." So: points of light on black, no translation, no nebulae in
the plate. Everything below follows from that, and the temptation this resists
is painting a pretty nebula that no Star Wars star field ever had.

WHAT THE PICTURE HAS TO GET RIGHT:

  the counts. Stars per magnitude is not uniform and not Gaussian - each step
  fainter holds about four times as many. A field drawn with one brightness, or
  with brightness picked uniformly, reads as spatter;

  the colours, and they are nearly white. A star's colour comes from its
  temperature, and at the saturation an 8-bit sky can carry, most of them sit
  within a few per cent of white with a handful of clearly warm and clearly
  cold ones. Rainbow confetti is the failure mode here;

  the seams, which is why the stars live in THREE DIMENSIONS and each face is a
  projection of the same catalogue. A star near an edge lands on both faces
  because both project it, not because anything was copied across;

  and the arithmetic of light. Stars are accumulated as linear flux and encoded
  to sRGB once, at the end. Adding sRGB bytes together makes overlapping stars
  too bright and single ones too dim, and both are invisible until they are next
  to something correct.
"""

import math
import os
import random
import struct
import sys
import zlib

# The box tables, copied from code/rd-vulkan/tr_sky_projection.h. They are the
# renderer's answer to "which way does this pixel face", and a generator that
# invented its own would produce six correct pictures assembled wrongly.
#
# 1 = s, 2 = t, 3 = the box size; a negative entry means the negated component.
SKY_ST_TO_VEC = (
    (3, -1, 2),
    (-3, 1, 2),
    (1, 3, 2),
    (-1, -3, 2),
    (-2, -1, 3),
    (2, -1, -3),
)

# The inverse: s = [0]/[2], t = [1]/[2], same convention.
SKY_VEC_TO_ST = (
    (-2, 3, 1),
    (2, 3, -1),
    (1, 3, 2),
    (-1, 3, -2),
    (-2, -1, 3),
    (-2, 1, -3),
)

# Image order rt, bk, lf, ft, up, dn against axis order +X, -X, +Y, -Y, +Z, -Z.
# It is its own inverse, which is why the same table serves both directions -
# said out loud because relying on that silently is how it gets broken.
SKY_TEXORDER = (0, 2, 1, 3, 4, 5)
SUFFIXES = ("rt", "bk", "lf", "ft", "up", "dn")

SIZE = 1024
SEED = 20260901
STARS = 40000

# Where the faint end sits. Below this a star is a fraction of a texel's worth
# of light and only adds noise; above the top it clips. Linear, pre-encode.
FLUX_MIN = 0.0012
FLUX_MAX = 3.0

# Stars per magnitude, as a power law in flux: p(F) proportional to F to the
# minus this.
#
# 2.5 is the textbook slope for a uniform slab, and it is WRONG HERE - measured.
# The sky this stands in for is not the naked-eye sky, it is a long exposure on
# a plate, so its faint end runs far deeper: nearly four decades of flux between
# the dimmest texel worth writing and a saturated core. At 2.5 that range leaves
# fewer than one star above flux 1 in forty thousand, and the field comes out as
# even grey dust with nothing to look at.
#
# Calibrated instead on what the picture has to contain: about ninety bright
# points and a thousand middling ones per sphere at the default count, which is
# the exponent below. The count is the input; the slope follows from it.
FLUX_SLOPE = 1.83

# The core, in texels. Wider than a texel on purpose: a star drawn into one
# texel twinkles as the camera turns, because it moves between texels rather
# than across them.
PSF_SIGMA = 0.62

# Above this, a star gets the four-way flare a bright point takes on film. The
# fraction of the field that reaches it is small by design - one in a few
# hundred - because a field of crosses looks like a chart, not a sky.
SPIKE_FLUX = 0.9
SPIKE_LEN = 7.0
SPIKE_STRENGTH = 0.055

# A very quiet dust band, off the galactic plane. Not a nebula: the plates had
# none, and this is here only so the black is not perfectly even.
BAND_STRENGTH = 0.0012
BAND_WIDTH = 0.30


def sky_vec_for_st(axis, s, t):
    """The direction of the point at (s,t) on a box face, s and t in [-1,1]."""
    b = (s, t, 1.0)
    out = [0.0, 0.0, 0.0]
    for j in range(3):
        k = SKY_ST_TO_VEC[axis][j]
        out[j] = -b[-k - 1] if k < 0 else b[k - 1]
    return out


def sky_st_for_vec(axis, v):
    """Where a direction lands on a face, or None when it is edge-on or behind.

    s and t may fall outside [-1,1]: that is deliberate and is what lets a star
    just off the edge of a face still be drawn onto it.
    """
    j = SKY_VEC_TO_ST[axis][2]
    dv = v[j - 1] if j > 0 else -v[-j - 1]
    if dv < 1e-4:
        return None
    j = SKY_VEC_TO_ST[axis][0]
    s = (-v[-j - 1] / dv) if j < 0 else (v[j - 1] / dv)
    j = SKY_VEC_TO_ST[axis][1]
    t = (-v[-j - 1] / dv) if j < 0 else (v[j - 1] / dv)
    return s, t


def normalise(v):
    n = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    return [v[0] / n, v[1] / n, v[2] / n]


def blackbody_rgb(kelvin):
    """Linear RGB of a black body, normalised so the green channel is 1.

    A compact fit rather than the CIE integral: the difference between the two
    is under a per cent over 2000-15000 K, and the integral would need the
    colour matching tables in a file that has no business being here.
    """
    t = kelvin / 100.0
    if t <= 66.0:
        r = 255.0
        g = 99.4708025861 * math.log(t) - 161.1195681661
        b = 0.0 if t <= 19.0 else 138.5177312231 * math.log(t - 10.0) - 305.0447927307
    else:
        r = 329.698727446 * ((t - 60.0) ** -0.1332047592)
        g = 288.1221695283 * ((t - 60.0) ** -0.0755148492)
        b = 255.0
    rgb = [max(0.0, min(255.0, c)) / 255.0 for c in (r, g, b)]
    # sRGB bytes to linear, then normalised on green: what varies between stars
    # is colour, and brightness is carried by the flux instead.
    lin = [c ** 2.2 for c in rgb]
    g = lin[1] if lin[1] > 1e-6 else 1e-6
    return [lin[0] / g, 1.0, lin[2] / g]


def temperature(rng):
    """A star's temperature, weighted the way the naked-eye sky is weighted.

    Cool stars dominate by number; the bright end of what a person actually sees
    is hotter than the population, because hot stars are visible further away.
    Two lobes, mixed - enough to give a field with a few blue and a few amber
    points and nothing in between that looks like a bug.
    """
    if rng.random() < 0.72:
        return rng.uniform(3200.0, 6200.0)
    return rng.uniform(6200.0, 15000.0)


def sample_flux(rng):
    """Flux from a power law with FLUX_SLOPE, between the two limits."""
    a = 1.0 - FLUX_SLOPE
    lo = FLUX_MIN ** a
    hi = FLUX_MAX ** a
    return (lo + rng.random() * (hi - lo)) ** (1.0 / a)


def make_catalogue(count, seed):
    """Stars as directions, linear flux and linear RGB weights."""
    rng = random.Random(seed)
    out = []
    for _ in range(count):
        # Uniform on the sphere: z uniform, angle uniform. Sampling two angles
        # uniformly instead crowds the poles, and the poles are up and down -
        # two of the six faces.
        z = rng.uniform(-1.0, 1.0)
        phi = rng.uniform(0.0, 2.0 * math.pi)
        r = math.sqrt(max(0.0, 1.0 - z * z))
        d = (r * math.cos(phi), r * math.sin(phi), z)
        flux = sample_flux(rng)
        rgb = blackbody_rgb(temperature(rng))
        out.append((d, flux, rgb))
    return out


def srgb_byte(x):
    if x <= 0.0:
        return 0
    if x <= 0.0031308:
        v = 12.92 * x
    else:
        v = 1.055 * (x ** (1.0 / 2.4)) - 0.055
    if v >= 1.0:
        return 255
    return int(v * 255.0 + 0.5)


def render_face(img_index, size, catalogue, band):
    """One face, as linear light, then encoded."""
    axis = SKY_TEXORDER[img_index]
    buf = [0.0] * (size * size * 3)

    half = size * 0.5
    radius = int(math.ceil(PSF_SIGMA * 3.5))
    spike_radius = int(math.ceil(SPIKE_LEN))

    if band > 0.0:
        for py in range(size):
            t = 1.0 - 2.0 * ((py + 0.5) / size)
            for px in range(size):
                s = 2.0 * ((px + 0.5) / size) - 1.0
                d = normalise(sky_vec_for_st(axis, s, t))
                # The band lies in the x/y plane; distance from it is |z|.
                a = band * math.exp(-(d[2] * d[2]) / (2.0 * BAND_WIDTH * BAND_WIDTH))
                o = (py * size + px) * 3
                buf[o] += a * 0.92
                buf[o + 1] += a * 0.95
                buf[o + 2] += a

    for d, flux, rgb in catalogue:
        st = sky_st_for_vec(axis, d)
        if st is None:
            continue
        s, t = st
        # A margin, in face units, wide enough for the widest splat. Stars
        # outside it cannot reach a texel of this face.
        margin = (spike_radius + radius + 2) / half
        if s < -1.0 - margin or s > 1.0 + margin:
            continue
        if t < -1.0 - margin or t > 1.0 + margin:
            continue

        # Face (s,t) to texel centres, inverting SkyTexCoordForST.
        fx = (s + 1.0) * 0.5 * size - 0.5
        fy = (1.0 - (t + 1.0) * 0.5) * size - 0.5

        x0 = int(math.floor(fx)) - radius
        x1 = int(math.ceil(fx)) + radius
        y0 = int(math.floor(fy)) - radius
        y1 = int(math.ceil(fy)) + radius

        inv = 1.0 / (2.0 * PSF_SIGMA * PSF_SIGMA)
        for py in range(max(0, y0), min(size, y1 + 1)):
            dy = py - fy
            for px in range(max(0, x0), min(size, x1 + 1)):
                dx = px - fx
                w = math.exp(-(dx * dx + dy * dy) * inv)
                if w < 1e-4:
                    continue
                o = (py * size + px) * 3
                buf[o] += flux * w * rgb[0]
                buf[o + 1] += flux * w * rgb[1]
                buf[o + 2] += flux * w * rgb[2]

        if flux >= SPIKE_FLUX:
            amp = flux * SPIKE_STRENGTH
            for k in range(1, spike_radius + 1):
                fall = amp * (1.0 - k / (SPIKE_LEN + 1.0)) ** 2
                for px, py in ((int(round(fx)) + k, int(round(fy))),
                               (int(round(fx)) - k, int(round(fy))),
                               (int(round(fx)), int(round(fy)) + k),
                               (int(round(fx)), int(round(fy)) - k)):
                    if 0 <= px < size and 0 <= py < size:
                        o = (py * size + px) * 3
                        buf[o] += fall * rgb[0]
                        buf[o + 1] += fall * rgb[1]
                        buf[o + 2] += fall * rgb[2]

    rows = bytearray()
    for py in range(size):
        rows.append(0)
        for px in range(size):
            o = (py * size + px) * 3
            rows.append(srgb_byte(buf[o]))
            rows.append(srgb_byte(buf[o + 1]))
            rows.append(srgb_byte(buf[o + 2]))
    return rows


def write_png(path, size, rows):
    def chunk(tag, data):
        out = struct.pack(">I", len(data)) + tag + data
        return out + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", header))
        f.write(chunk(b"IDAT", zlib.compress(bytes(rows), 9)))
        f.write(chunk(b"IEND", b""))


def selftest():
    """What has to hold before a picture is worth looking at."""
    checks = 0
    fails = []

    def check(cond, what):
        nonlocal checks
        checks += 1
        if not cond:
            fails.append(what)

    # The two projections are inverses, on every face and away from the edges.
    for axis in range(6):
        for s in (-0.9, -0.3, 0.0, 0.4, 0.85):
            for t in (-0.9, -0.25, 0.0, 0.5, 0.8):
                d = normalise(sky_vec_for_st(axis, s, t))
                st = sky_st_for_vec(axis, d)
                check(st is not None, "face %d lost (%g,%g)" % (axis, s, t))
                if st:
                    check(abs(st[0] - s) < 1e-4 and abs(st[1] - t) < 1e-4,
                          "face %d round trip %g,%g -> %g,%g"
                          % (axis, s, t, st[0], st[1]))

    # The image order table is its own inverse. The generator relies on it.
    for i in range(6):
        check(SKY_TEXORDER[SKY_TEXORDER[i]] == i, "texorder is not an involution")

    # A direction belongs to exactly one face, and every face claims some.
    claimed = [0] * 6
    rng = random.Random(7)
    for _ in range(2000):
        z = rng.uniform(-1.0, 1.0)
        phi = rng.uniform(0.0, 2.0 * math.pi)
        r = math.sqrt(max(0.0, 1.0 - z * z))
        d = (r * math.cos(phi), r * math.sin(phi), z)
        inside = 0
        for axis in range(6):
            st = sky_st_for_vec(axis, d)
            if st and -1.0 <= st[0] <= 1.0 and -1.0 <= st[1] <= 1.0:
                inside += 1
                claimed[axis] += 1
        check(inside >= 1, "a direction landed on no face")
    for axis in range(6):
        check(claimed[axis] > 100, "face %d claimed almost nothing" % axis)

    # sRGB encoding: black stays black, white saturates, and it is monotonic.
    check(srgb_byte(0.0) == 0, "black is not black")
    check(srgb_byte(1.0) == 255, "white is not white")
    check(srgb_byte(2.0) == 255, "over-white does not clip")
    prev = -1
    for i in range(0, 101):
        v = srgb_byte(i / 100.0)
        check(v >= prev, "sRGB is not monotonic at %g" % (i / 100.0))
        prev = v

    # The flux law: brighter stars are rarer, by a lot.
    rng = random.Random(11)
    sample = [sample_flux(rng) for _ in range(20000)]
    bright = sum(1 for f in sample if f > 1.0)
    faint = sum(1 for f in sample if f < 0.1)
    check(faint > bright * 8, "the faint end is not the crowded one (%d vs %d)"
          % (faint, bright))
    # And the bright end is not empty, which is the other way to be wrong and
    # the way the first calibration was wrong.
    check(bright > 20, "no bright stars at all (%d in 20000)" % bright)
    check(max(sample) <= FLUX_MAX + 1e-6 and min(sample) >= FLUX_MIN - 1e-6,
          "flux left its range")

    # Colour: nearly white, and warm stars are warmer than cold ones.
    warm = blackbody_rgb(3400.0)
    cold = blackbody_rgb(12000.0)
    check(warm[0] > 1.0 > warm[2], "a cool star is not red-heavy")
    check(cold[2] > 1.0 > cold[0], "a hot star is not blue-heavy")
    check(warm[0] / warm[2] > cold[0] / cold[2] * 4.0,
          "the two ends are not far apart")

    print("selftest: %d check(s), %d failure(s)" % (checks, len(fails)))
    for f in fails[:20]:
        print("  FAIL " + f)
    return 0 if not fails else 1


def seam_report(faces, size):
    """How far apart the two faces are where they meet.

    This is the check that matters and the one a picture cannot show: the seam
    between two faces is a line four thousand texels long, and one wrong sign in
    a table puts a visible crack in it that only appears when the camera pans.

    Both faces are asked for the SAME direction and their answers compared.
    """
    worst = 0
    total = 0
    n = 0
    rng = random.Random(3)
    for _ in range(4000):
        # A direction near an edge: one component small, the other two large.
        axis = rng.randrange(6)
        s = rng.choice((-1.0, 1.0)) * rng.uniform(0.985, 0.999)
        t = rng.uniform(-0.9, 0.9)
        d = normalise(sky_vec_for_st(axis, s, t))
        seen = []
        for a in range(6):
            st = sky_st_for_vec(a, d)
            # A small overhang, because the six faces PARTITION the sphere:
            # asked for strict containment, no direction is ever on two of them
            # and the check silently measures nothing. Both faces can render a
            # direction just past their edge, and that is the pair that has to
            # agree.
            if st is None or not (-1.02 <= st[0] <= 1.02 and -1.02 <= st[1] <= 1.02):
                continue
            px = min(size - 1, max(0, int((st[0] + 1.0) * 0.5 * size)))
            py = min(size - 1, max(0, int((1.0 - (st[1] + 1.0) * 0.5) * size)))
            img = SKY_TEXORDER[a]
            row = faces[img]
            o = py * (size * 3 + 1) + 1 + px * 3
            seen.append((row[o], row[o + 1], row[o + 2]))
        if len(seen) < 2:
            continue
        for i in range(1, len(seen)):
            diff = max(abs(seen[i][c] - seen[0][c]) for c in range(3))
            worst = max(worst, diff)
            total += diff
            n += 1
    if n == 0:
        return "no direction landed on two faces at once - the tables are wrong"
    return "seam: %d sample(s) on two faces, mean %.2f, worst %d (of 255)" % (
        n, total / n, worst)


def main():
    args = sys.argv[1:]
    if "--check" in args and len(args) == 1:
        return selftest()
    if not args:
        print(__doc__)
        return 2

    base = args[0]
    size = SIZE
    seed = SEED
    stars = STARS
    for i, a in enumerate(args):
        if a == "--size":
            size = int(args[i + 1])
        elif a == "--seed":
            seed = int(args[i + 1])
        elif a == "--stars":
            stars = int(args[i + 1])

    rc = selftest()
    if rc:
        return rc

    outdir = os.path.dirname(base)
    if outdir and not os.path.isdir(outdir):
        os.makedirs(outdir)

    catalogue = make_catalogue(stars, seed)
    print("catalogue: %d star(s), seed %d, %d x %d per face"
          % (len(catalogue), seed, size, size))

    faces = []
    for i, suf in enumerate(SUFFIXES):
        rows = render_face(i, size, catalogue, BAND_STRENGTH)
        faces.append(rows)
        path = "%s_%s.png" % (base, suf)
        write_png(path, size, rows)
        lit = sum(1 for k in range(size * size)
                  if rows[k // size * (size * 3 + 1) + 1 + (k % size) * 3] > 8)
        print("  %-6s %s  %d texel(s) above 8/255" % (suf, path, lit))

    print(seam_report(faces, size))
    return 0


if __name__ == "__main__":
    sys.exit(main())
