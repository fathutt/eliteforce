#!/usr/bin/env python3
"""The cloud layer that goes over a sky box, generated rather than painted.

A sky shader with STAGES draws them on a dome above the box, and any tcMod on
those stages moves them. Jedi Outcast ships twenty-three sky shaders and not one
of them has a stage, which is the whole of "the sky in Outcast is dead".

This writes the picture those stages sample. It is generated for two reasons and
only one of them is convenience:

  it is OURS. Everything this project puts over a retail level has to be, and a
  cloud painted from theirs would be a derivative of their art;

  and it has to TILE, which by hand is the hard part and by construction is
  free. The layer scrolls for as long as the player is outdoors, so a seam does
  not go past once - it goes past every forty seconds, for ever.

    make_clouds.py <out.png> [--size N] [--seed N] [--check]

WHAT THE PICTURE HAS TO BE, and each of these is a way the result can be wrong
in a manner nobody notices until it is in front of a player:

  tiling, on a torus. Value noise on a lattice that wraps, at every octave, so
  the seam does not exist rather than being hidden;

  soft-edged. Clouds are not shapes with borders. The bench's own test pattern
  has hard edges on purpose - it is measuring pixels that changed - and using
  that here would put a herringbone in the sky;

  mostly transparent. The box behind it is the level's own sky and the player
  came for that; this is weather passing in front of it. Alpha peaks below a
  half on purpose;

  and pale, not white. White cloud over a dark blue evening sky reads as fog on
  the lens. The colour here is the same hue the box is painted in, lifted in
  value - measured off the kejim box at 215 degrees.
"""

import os
import struct
import sys
import zlib

SIZE = 512
SEED = 20260823

# The hue of the sky this sits over, lifted in value rather than washed to
# white. Measured off the box it will hang in front of: hue 214-220 degrees on
# five of its six faces.
CLOUD_RGB = (150, 168, 196)

# How solid the thickest part gets. A layer that reaches 255 stops being weather
# and starts being a ceiling.
ALPHA_PEAK = 104

# Where the cloud starts existing at all. Below this the layer is fully clear,
# which is what makes it a sky with clouds in it rather than an even haze.
ALPHA_FLOOR = 0.38


def lattice(seed, n):
    """n by n random values in [0,1), reproducible without random.seed games."""
    out = []
    h = seed & 0xFFFFFFFF
    for _ in range(n * n):
        # xorshift32: deterministic on every platform and every Python, which
        # "random" with a seed is not guaranteed to be across versions.
        h ^= (h << 13) & 0xFFFFFFFF
        h ^= h >> 17
        h ^= (h << 5) & 0xFFFFFFFF
        out.append((h & 0xFFFFFF) / float(0x1000000))
    return out


def smooth(t):
    """The quintic ease. Cubic leaves visible creases along the lattice."""
    return t * t * t * (t * (t * 6 - 15) + 10)


def octave(size, cx, cy, seed):
    """One layer of value noise, wrapping at the edges of the image.

    The lattice index is taken modulo the cell count, so the right edge
    interpolates back to the left one. That is what makes the result tile, and
    it costs a modulo.

    SEPARATE COUNTS ACROSS AND DOWN, which is not a detail. Isotropic noise
    makes lichen: round blobs, evenly spread, obviously repeating. Cloud is
    stretched by the wind it is riding on, and giving the lattice fewer cells
    across than down stretches it the same way.
    """
    stride = max(cx, cy)
    g = lattice(seed, stride)
    stepx = size / float(cx)
    stepy = size / float(cy)
    out = [0.0] * (size * size)
    for y in range(size):
        fy = y / stepy
        y0 = int(fy) % cy
        y1 = (y0 + 1) % cy
        ty = smooth(fy - int(fy))
        for x in range(size):
            fx = x / stepx
            x0 = int(fx) % cx
            x1 = (x0 + 1) % cx
            tx = smooth(fx - int(fx))
            a = g[y0 * stride + x0] + (g[y0 * stride + x1] - g[y0 * stride + x0]) * tx
            b = g[y1 * stride + x0] + (g[y1 * stride + x1] - g[y1 * stride + x0]) * tx
            out[y * size + x] = a + (b - a) * ty
    return out


# Octaves as (cells across, cells down, weight).
#
# The first one carries most of the picture and the rest only break its edges
# up. An even halving - the usual fBm - gives every scale a say, and the result
# reads as texture rather than as weather: looked at as a two-by-two tiling,
# four octaves of equal footing showed a plain grid of blobs. Fewer cells across
# than down is the wind.
OCTAVES = ((3, 5, 1.00),
           (6, 10, 0.52),
           (12, 20, 0.26),
           (24, 40, 0.12))


def fbm(size, seed):
    total = [0.0] * (size * size)
    norm = 0.0
    for k, (cx, cy, amp) in enumerate(OCTAVES):
        o = octave(size, cx, cy, seed + k * 7919)
        for i in range(size * size):
            total[i] += o[i] * amp
        norm += amp
    return [v / norm for v in total]


def pixels(size=SIZE, seed=SEED):
    n = fbm(size, seed)
    lo, hi = min(n), max(n)
    span = (hi - lo) or 1.0
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            v = (n[y * size + x] - lo) / span
            # Everything below the floor is sky, not cloud. Above it, the ramp
            # is squared so the thin edges stay thin and only the middle of a
            # cloud gets solid.
            a = 0.0 if v < ALPHA_FLOOR else ((v - ALPHA_FLOOR) / (1.0 - ALPHA_FLOOR)) ** 1.35
            row += bytes((CLOUD_RGB[0], CLOUD_RGB[1], CLOUD_RGB[2],
                          int(round(a * ALPHA_PEAK))))
        rows.append(bytes(row))
    return rows


def write_png(path, rows, size):
    """PNG with an alpha channel, written from the standard library only.

    No Pillow: this runs in the check that CI does on every push, and a picture
    generator that needs an image library to prove it did not drift is one more
    thing between somebody and a green run.
    """
    raw = b"".join(b"\0" + r for r in rows)          # filter byte 0 per scanline

    def chunk(tag, data):
        c = tag + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def check(path, size=SIZE, seed=SEED):
    """It tiles, it is soft, it is transparent, and it has not drifted.

    Four claims and a byte comparison. The byte comparison alone would say the
    file matches the tool; it would not say the tool is producing something a
    sky can use, which is what the other four are for.
    """
    rows = pixels(size, seed)

    def px(x, y):
        r = rows[y]
        return r[x * 4: x * 4 + 4]

    bad = []

    # Tiling: the column past the right edge IS column zero, so the two have to
    # be close. Measured on alpha, which is the channel that carries the shape.
    seam_x = max(abs(px(0, y)[3] - px(size - 1, y)[3]) for y in range(size))
    seam_y = max(abs(px(x, 0)[3] - px(x, size - 1)[3]) for x in range(size))
    if seam_x > 24 or seam_y > 24:
        bad.append("the edges do not meet: %d across, %d down (a seam would "
                   "scroll past the player every time round)" % (seam_x, seam_y))

    # Soft: no neighbouring pair may jump the way a test pattern does.
    step = 0
    for y in range(0, size, 4):
        for x in range(size - 1):
            step = max(step, abs(px(x, y)[3] - px(x + 1, y)[3]))
    if step > 20:
        bad.append("a hard edge of %d in the alpha - clouds do not have borders"
                   % step)

    # Transparent: the sky behind it is the level's own and has to show.
    alphas = [px(x, y)[3] for y in range(0, size, 8) for x in range(0, size, 8)]
    peak = max(alphas)
    clear = sum(1 for a in alphas if a == 0) / float(len(alphas))
    if peak > 140:
        bad.append("peak alpha %d: that is a ceiling, not weather" % peak)
    if clear < 0.15:
        bad.append("only %.0f%% of it is open sky - the box behind will not show"
                   % (clear * 100))

    if os.path.exists(path):
        want = open(path, "rb").read()
        got = None
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            p = os.path.join(tmp, "c.png")
            write_png(p, rows, size)
            got = open(p, "rb").read()
        if want != got:
            bad.append("%s is not what this tool writes today - regenerate it "
                       "or find out why" % path)
    else:
        bad.append("%s does not exist" % path)

    for b in bad:
        print(b, file=sys.stderr)
    if bad:
        return 1

    print("cloud layer: %dx%d, tiles within %d/%d, peak alpha %d, %.0f%% open sky"
          % (size, size, seam_x, seam_y, peak, clear * 100))
    return 0


def main(argv):
    args = argv[1:]
    size, seed = SIZE, SEED
    rest = []
    i = 0
    while i < len(args):
        if args[i] == "--size" and i + 1 < len(args):
            size = int(args[i + 1]); i += 2
        elif args[i] == "--seed" and i + 1 < len(args):
            seed = int(args[i + 1]); i += 2
        else:
            rest.append(args[i]); i += 1

    here = os.path.dirname(os.path.abspath(__file__))
    default = os.path.join(here, "..", "..", "games", "jo", "texture", "skies",
                           "clouds_kejim.png")

    if "--check" in rest:
        rest = [a for a in rest if a != "--check"]
        return check(os.path.abspath(rest[0] if rest else default), size, seed)

    out = os.path.abspath(rest[0] if rest else default)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    write_png(out, pixels(size, seed), size)
    print("%s: %dx%d cloud layer" % (out, size, size))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
