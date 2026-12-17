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

    make_stars.py <outdir>/<base> [--size N] [--seed N] [--stars N] [--hand F] [--check]

WHAT IS IN THE TREE was made by this file with its defaults and --size 2048:
seven thousand holes, seed 20260901, hand 0.35. assets/texture/stars_*.png,
which a material reaches as texture/stars. Regenerating with the same
arguments gives the same six files, byte for byte - the catalogue is seeded and
nothing else in here is random.

writes <base>_rt.png, _bk.png, _lf.png, _ft.png, _up.png and _dn.png, which is
the naming and the orientation R_BuildSkyCubemap reads.

HOW THE ORIGINALS WERE MADE, because it decides everything below.

Not photography. The star field for the 1977 films was a sheet of dense black
card PRICKED WITH A NEEDLE and lit from behind: the black is the card, and every
star is the same hole, made by the same needle, showing the same lamp. John
Dykstra's account of the camera work says the rest - the star element rode a
sister camera that got the nodal point's roll, pitch and yaw only, "no track
moves are necessary on the stars, as they are at an infinite distance and
traveling toward them or away from them will not noticeably change their
position in frame".

THIS IS A CORRECTION, and it is the whole difference between the first version
of this file and this one. The first tried to be a photograph: a power law of
stellar magnitudes, black-body colours, four-way flares on the bright ones and a
faint dust band. Every one of those is a thing a pricked card cannot do. They
made the picture look like an astronomical plate, which is exactly what the films
did not use.

So:

  the black is EVEN. No band, no dust, no gradient - it is card, and card has no
  structure;

  every star is the SAME SIZE AND SHAPE, because it is the same needle;

  every star is the SAME BRIGHTNESS AND COLOUR, because it is the same lamp
  behind the same hole;

  and nothing flares. A pinhole has no diffraction spikes.

What is left to get right is therefore only two things, and they are the two the
technique does leave free:

  WHERE the holes are - random on the sphere, and random in three dimensions so
  that the seams between faces exist by construction rather than by copying. A
  star near an edge lands on both faces because both project it;

  and the arithmetic of light. Holes are accumulated as linear flux and encoded
  to sRGB once, at the end. Two holes that overlap are brighter than one; adding
  sRGB bytes instead makes that wrong in a way nothing shows until it is beside
  something correct.

--hand N puts a small random variation back into size and brightness, for the
look of a card pricked by a person rather than by a machine. It is nought by
default, because that is what was asked for.
"""

import math
import os
import random
import struct
import sys
import zlib

# The box tables, copied from src/render/vulkan/tr_sky_projection.h. They are the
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
STARS = 7000

# THE TOTAL LIGHT A HOLE OF THE STANDARD SIZE PASSES, in linear units, summed
# over every texel it touches - not its peak.
#
# Total and not peak because that is the quantity the aperture controls, and
# because the two are different questions once a hole is about the size of a
# texel: a smaller hole puts less light through AND concentrates what is left
# into fewer texels, and only one of those two is a property of the card.
#
# Set so the standard hole's middle texel lands near 226 of 255 - bright, and
# still short of clipping, because a field where every hole clips is a field
# where no hole can be dimmer than another.
STAR_TOTAL = 2.0

# And one needle. The disc is a small Gaussian rather than a hard circle because
# a hard circle a texel and a half across crawls between texels as the camera
# turns; this is the same hole, sampled honestly.
PSF_SIGMA = 0.58

# The colour of the lamp. Very slightly warm, because the light behind the card
# was tungsten and film is film; it is one colour for every star by construction.
LAMP_RGB = (1.0, 0.985, 0.955)

# HOW MUCH A HAND VARIES FROM A MACHINE, and it only varies ONE WAY.
#
# The card was pricked by a person, so the holes are not identical - and the
# light each one passes is not a free parameter beside its size. A hole is an
# APERTURE: what comes through it goes as its AREA, so a hole a fifth narrower
# passes a third less light. Size and brightness are therefore one variable
# here, not two, and getting that relation wrong is how a field of dots ends up
# with big dim ones and small bright ones - which no lamp behind any card can
# produce.
#
# The spread runs DOWNWARD from one, and that is the needle rather than a
# preference: the widest hole a needle can make is the needle, and every lighter
# touch makes a smaller one. So the standard hole is the largest, the
# calibration of STAR_TOTAL is a calibration of the brightest star in the field,
# and nothing can be brighter than it.
#
# This is how far below the needle's own gauge a hole may fall, as a fraction of
# its radius. The light follows as the square, so 0.35 here means the smallest
# hole passes 42 per cent of what the largest does.
HAND = 0.35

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


def make_catalogue(count, seed, hand):
    """Holes in the card: a direction each, and nothing else that differs.

    `hand` is the only source of variation: how far below the needle's own gauge
    a hole may fall. It runs one way, because the widest hole a needle can make
    is the needle. Brightness is not stored, because it is not independent - the
    light a hole passes goes as its area, so the renderer squares this. A card
    pricked by a person, and one lamp behind all of it.
    """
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
        scale = 1.0 if hand <= 0.0 else 1.0 - rng.uniform(0.0, hand)
        out.append((d, scale))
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


def render_face(img_index, size, catalogue, hand):
    """One face, accumulated as linear light and encoded once at the end.

    The background is not painted: it is what is left where no hole falls, and
    that is exactly nought. An "even black" made by writing a dark value
    everywhere would be a grey card, and a grey card is what this is not.
    """
    axis = SKY_TEXORDER[img_index]
    buf = [0.0] * (size * size * 3)

    half = size * 0.5
    reach = PSF_SIGMA * (1.0 + max(0.0, hand)) * 3.5
    radius = int(math.ceil(reach))

    for d, scale in catalogue:
        st = sky_st_for_vec(axis, d)
        if st is None:
            continue
        s_, t_ = st
        # A margin, in face units, wide enough for the widest hole. Anything
        # outside it cannot reach a texel of this face.
        margin = (radius + 2) / half
        if s_ < -1.0 - margin or s_ > 1.0 + margin:
            continue
        if t_ < -1.0 - margin or t_ > 1.0 + margin:
            continue

        # Face (s,t) to texel centres, inverting SkyTexCoordForST.
        fx = (s_ + 1.0) * 0.5 * size - 0.5
        fy = (1.0 - (t_ + 1.0) * 0.5) * size - 0.5

        # The hole's size scales; the light it passes goes as its AREA.
        sigma = PSF_SIGMA * scale
        total = STAR_TOTAL * scale * scale

        # INTEGRATED OVER THE TEXEL, not sampled at its centre, and this is the
        # whole of why a smaller hole comes out dimmer.
        #
        # Sampling the Gaussian at texel centres gives every hole the same peak
        # no matter how small it is - the narrower it gets, the taller it has to
        # be to carry its own light - so the picture would vary in size and not
        # at all in brightness. Integrating asks the right question: how much of
        # this hole's light lands on this texel. For a hole comfortably smaller
        # than a texel that is nearly all of it, so the texel goes as the area,
        # which is what a person looking at the card would say.
        #
        # Separable, because a two-dimensional Gaussian is the product of two.
        k = 1.0 / (sigma * math.sqrt(2.0))

        x0 = max(0, int(math.floor(fx)) - radius)
        x1 = min(size - 1, int(math.ceil(fx)) + radius)
        y0 = max(0, int(math.floor(fy)) - radius)
        y1 = min(size - 1, int(math.ceil(fy)) + radius)
        if x1 < x0 or y1 < y0:
            continue

        colx = [0.5 * (math.erf((px + 0.5 - fx) * k) - math.erf((px - 0.5 - fx) * k))
                for px in range(x0, x1 + 1)]
        coly = [0.5 * (math.erf((py + 0.5 - fy) * k) - math.erf((py - 0.5 - fy) * k))
                for py in range(y0, y1 + 1)]

        for iy, py in enumerate(range(y0, y1 + 1)):
            wy = coly[iy]
            if wy <= 1e-5:
                continue
            for ix, px in enumerate(range(x0, x1 + 1)):
                w = wy * colx[ix]
                if w <= 1e-5:
                    continue
                o = (py * size + px) * 3
                buf[o] += total * w * LAMP_RGB[0]
                buf[o + 1] += total * w * LAMP_RGB[1]
                buf[o + 2] += total * w * LAMP_RGB[2]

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

    # ONE LAMP, AND ONE NEEDLE WHEN ASKED FOR ONE. With no hand variation every
    # hole must be identical - not merely similar.
    cat = make_catalogue(500, 5, 0.0)
    scales = set(round(sc, 12) for _d, sc in cat)
    check(scales == {1.0}, "holes differ with no hand variation: %s"
          % sorted(scales)[:4])
    # And with it, they differ - downward only, and by no more than asked.
    cat = make_catalogue(2000, 5, 0.2)
    sc = [x for _d, x in cat]
    check(min(sc) < 0.85, "hand variation did nothing (%g)" % min(sc))
    check(max(sc) <= 1.0 + 1e-9,
          "a hole came out wider than the needle: %g" % max(sc))
    check(min(sc) >= 0.8 - 1e-9,
          "hand variation left its band: %g" % min(sc))
    # The needle itself has to still be in the field, or "the standard hole" is
    # a calibration of something that never appears.
    check(max(sc) > 0.995, "no hole reaches the needle's own gauge (%g)" % max(sc))

    # LIGHT FOLLOWS AREA, NOT RADIUS. A hole half the width passes a QUARTER of
    # the light, and the picture is what says so: two holes drawn alone, one at
    # half scale, and the total light in the face compared. This is the check
    # the first draft would have failed - it scaled brightness with radius.
    d0 = normalise(sky_vec_for_st(0, 0.0, 0.0))
    full = render_face(0, 41, [(d0, 1.0)], 0.5)
    half = render_face(0, 41, [(d0, 0.5)], 0.5)

    def light(rows, n=41):
        # Back out of sRGB so the sum is in the units the holes were added in.
        total = 0.0
        for py in range(n):
            for px in range(n):
                v = rows[py * (n * 3 + 1) + 1 + px * 3] / 255.0
                total += v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
        return total

    lf, lh = light(full), light(half)
    check(lh > 0.0, "the half-size hole passed no light at all")
    ratio = lf / lh if lh else 0.0
    check(3.6 < ratio < 4.4,
          "half the width passed 1/%.2f of the light, wanted about a quarter"
          % ratio)

    # THE BLACK IS THE CARD. A face rendered from an empty catalogue has to be
    # exactly nought everywhere - not nearly. This is the check the dust band
    # would have failed, and the band is why it is here.
    empty = render_face(0, 32, [], 0.0)
    lit = [v for i, v in enumerate(empty) if i % (32 * 3 + 1) != 0 and v != 0]
    check(not lit, "the background is not black: %d non-zero byte(s)" % len(lit))

    # One hole, drawn on its own, is round and has no arms: the four texels a
    # diffraction spike would light are as dark as their diagonal neighbours.
    one = render_face(0, 33, [(normalise(sky_vec_for_st(0, 0.0, 0.0)), 1.0)], 0.0)

    def texel(px, py):
        return one[py * (33 * 3 + 1) + 1 + px * 3]

    c = 16
    for k in (4, 6, 8):
        arm = max(texel(c + k, c), texel(c - k, c), texel(c, c + k), texel(c, c - k))
        check(arm == 0, "a hole has an arm %d texel(s) out (%d)" % (k, arm))
    check(texel(c, c) > 200, "the hole is not lit (%d)" % texel(c, c))
    check(texel(c, c) < 255, "the standard hole clips, so nothing can be brighter")
    # Round: the four neighbours at one texel agree with each other.
    ring = [texel(c + 1, c), texel(c - 1, c), texel(c, c + 1), texel(c, c - 1)]
    check(max(ring) - min(ring) <= 1, "the hole is not round: %s" % ring)

    # The lamp is one colour, and it is nearly white.
    check(0.9 < LAMP_RGB[1] <= 1.0 and 0.9 < LAMP_RGB[2] <= 1.0,
          "the lamp is not nearly white")
    check(LAMP_RGB[0] >= LAMP_RGB[1] >= LAMP_RGB[2],
          "the lamp is not on the warm side of white")

    print("selftest: %d check(s), %d failure(s)" % (checks, len(fails)))
    for f in fails[:20]:
        print("  FAIL " + f)
    return 0 if not fails else 1


def seam_report(faces, size, catalogue):
    """Do the holes that sit on an edge appear on BOTH faces that see them?

    This is the check a picture cannot show: the seam between two faces is a
    line thousands of texels long, and one wrong sign in a table puts a crack in
    it that only appears when the camera pans.

    IT ASKS ABOUT HOLES, NOT ABOUT TEXELS, and the two earlier attempts at this
    are worth recording because both measured nothing useful:

      comparing the texel at a direction on one face with the texel at the same
      direction on the other reads 255 out of 255 while nothing is wrong - the
      two grids meet at an angle, so a hole lands on one texel here and its
      neighbour there;

      comparing the MAXIMUM over a small window is worse, not better: on a field
      that is mostly black, a hole a texel and a half away is inside one window
      and outside the other, so the metric goes UP (21.6 against 7.8) while the
      pictures agree.

    What is actually required is that a hole near an edge is drawn by every face
    that can see it. So this walks the catalogue, keeps the holes that two faces
    both project, and asks each of those faces whether there is light where the
    hole should be. A missing one is a crack.
    """
    def bright_near(img, px, py, reach=2):
        row = faces[img]
        best = 0
        for dy in range(-reach, reach + 1):
            for dx in range(-reach, reach + 1):
                x = min(size - 1, max(0, px + dx))
                y = min(size - 1, max(0, py + dy))
                best = max(best, row[y * (size * 3 + 1) + 1 + x * 3])
        return best

    shared = 0
    missing = 0
    for d, _scale in catalogue:
        faces_seeing = []
        for axis in range(6):
            st = sky_st_for_vec(axis, d)
            if st is None:
                continue
            # Inside the face, or within about a texel of its edge.
            #
            # THE WIDTH OF THIS BAND IS THE TEST, and the first value tried was
            # 2.5 texels, which failed 112 times out of 484 and was right to:
            # a hole two texels outside a face contributes exp(-9) of itself to
            # its nearest texel, so the face correctly draws nothing, and the
            # direction belongs to the other face anyway. Only a hole ON the
            # boundary is genuinely owned by both.
            over = 0.7 / (size * 0.5)
            if not (-1.0 - over <= st[0] <= 1.0 + over):
                continue
            if not (-1.0 - over <= st[1] <= 1.0 + over):
                continue
            px = int((st[0] + 1.0) * 0.5 * size)
            py = int((1.0 - (st[1] + 1.0) * 0.5) * size)
            faces_seeing.append((SKY_TEXORDER[axis], px, py))
        if len(faces_seeing) < 2:
            continue
        shared += 1
        for img, px, py in faces_seeing:
            if bright_near(img, px, py) < 32:
                missing += 1

    if shared == 0:
        return ("no hole was seen by two faces at once - either the tables are "
                "wrong or the catalogue is too small to reach an edge")
    return ("seam: %d hole(s) sit where two faces both see them, %d face(s) "
            "failed to draw one" % (shared, missing))


def check_committed_assets():
    """Verify the six shipped 2048x2048 RGB starfield PNGs exist and are intact."""
    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    base = os.path.join(repo_root, "assets", "texture", "stars")
    png_sig = b"\x89PNG\r\n\x1a\n"
    shipped_size = 2048
    for suf in SUFFIXES:
        path = "%s_%s.png" % (base, suf)
        if not os.path.isfile(path):
            print("FAIL: missing starfield face %s" % path)
            return 1
        with open(path, "rb") as f:
            hdr = f.read(33)
        if len(hdr) < 33 or hdr[:8] != png_sig or hdr[12:16] != b"IHDR":
            print("FAIL: invalid PNG header in %s" % path)
            return 1
        w, h, bit_depth, colour_type = struct.unpack(">IIBB", hdr[16:26])
        if w != shipped_size or h != shipped_size or bit_depth != 8 or colour_type != 2:
            print("FAIL: %s has %dx%d depth=%d type=%d (expected %dx%d 8-bit RGB)"
                  % (path, w, h, bit_depth, colour_type, shipped_size, shipped_size))
            return 1
    print("OK: 6 starfield faces (%dx%d RGB PNG) present and valid" % (shipped_size, shipped_size))
    return 0


def main():
    args = sys.argv[1:]
    if "--check" in args and len(args) == 1:
        rc = selftest()
        if rc:
            return rc
        return check_committed_assets()
    if not args:
        print(__doc__)
        return 2

    base = args[0]
    size = SIZE
    seed = SEED
    stars = STARS
    hand = HAND
    for i, a in enumerate(args):
        if a == "--size":
            size = int(args[i + 1])
        elif a == "--seed":
            seed = int(args[i + 1])
        elif a == "--stars":
            stars = int(args[i + 1])
        elif a == "--hand":
            hand = float(args[i + 1])

    rc = selftest()
    if rc:
        return rc

    outdir = os.path.dirname(base)
    if outdir and not os.path.isdir(outdir):
        os.makedirs(outdir)

    catalogue = make_catalogue(stars, seed, hand)
    print("catalogue: %d hole(s), seed %d, %d x %d per face, hand %g"
          % (len(catalogue), seed, size, size, hand))

    faces = []
    for i, suf in enumerate(SUFFIXES):
        rows = render_face(i, size, catalogue, hand)
        faces.append(rows)
        path = "%s_%s.png" % (base, suf)
        write_png(path, size, rows)
        lit = sum(1 for k in range(size * size)
                  if rows[k // size * (size * 3 + 1) + 1 + (k % size) * 3] > 8)
        print("  %-6s %s  %d texel(s) above 8/255" % (suf, path, lit))

    print(seam_report(faces, size, catalogue))
    return 0


if __name__ == "__main__":
    sys.exit(main())
