#!/usr/bin/env python3
"""How much of each tile of the shadow atlas was drawn into.

The shadow map is a depth attachment, which no screenshot can see. r_shadowMapDebug
draws one block of it into a corner of the colour buffer, and shadowmap.frag paints
the CLEAR VALUE as pure blue on purpose, so that "nothing was written here" and
"something a long way off was written here" are not the same grey. This reads that
picture back.

    tga_atlas_coverage.py <file.tga> x0,y0,x1,y1 COLS,ROWS
                          [--clear R,G,B] [--tile N --min PCT --max PCT]
                          [--decreasing N,N,N,...] [--all-clear] [--slack PCT]

The box is fractions of the image, 0,0 TOP left - the same convention
tga_mean_delta uses and for the same reason: a targa is stored bottom-up and a
box read straight out of the file lands mirrored.

TILES ARE NUMBERED THE WAY THE ATLAS NUMBERS THEM: row-major from the TOP left of
the block, which is tile 0. That is what get_viewport_rect computes and what the
fill passes, so a report about tile 3 is a report about the fourth thing the fill
drew, with no arithmetic in between to get backwards.

--decreasing is the claim a set of cascades makes and a set of cube faces does
not: the near cascade's volume is the smallest, so a room overflows its tile and
fills it, while the same room in the far cascade's volume is a speck. Coverage
therefore falls off from the first cascade to the last. It is the cheapest
statement that separates "four tiles were drawn" from "four tiles were drawn with
the right four volumes" - four identical volumes would give four equal coverages
and pass every other check here.

--slack is how much a tile may rise above the one in front of it before
--decreasing complains, in percentage points. Not zero: two adjacent cascades
looking at the same wall from the same angle can land within a texel of each
other, and a bar at exactly zero would then be a bar about rounding.

--factor turns --decreasing from "does not go up" into "goes down by at least
this much", and it exists because the weaker form was measured passing a real
mutation. Four cascades all fitted to the WHOLE view instead of to their own
slice gave 0.6, 0.6, 0.6, 0.6 - four equal numbers, which "does not go up"
accepts. The ratio does not: each tile has to be at most one over this of the
one in front of it. Measured on a working fill, the ratios are 4.0, 3.0 and
3.9, so a factor of 1.6 has room either side and still rejects equality.
"""

import os
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from margin import say as say_margin  # noqa: E402


def read_tga(path):
    with open(path, "rb") as handle:
        data = handle.read()

    idlen, imgtype = data[0], data[2]
    width, height = struct.unpack_from("<HH", data, 12)
    depth = data[16]
    descriptor = data[17]

    if imgtype != 2 or depth not in (24, 32):
        raise SystemExit("%s: not an uncompressed 24 or 32 bit targa" % path)

    step = depth // 8
    start = 18 + idlen
    pixels = data[start:start + width * height * step]

    # Bit five of the descriptor is set when the first row in the file is the
    # TOP one. This engine writes bottom-up, so the flip is the usual case.
    top_down = ( descriptor & 0x20 ) != 0

    return width, height, step, pixels, top_down


def box_pixels(width, height, step, pixels, top_down, box):
    x0 = int(box[0] * width)
    x1 = int(box[2] * width)
    y0 = int(box[1] * height)
    y1 = int(box[3] * height)

    x0 = max(0, min(width - 1, x0))
    x1 = max(x0 + 1, min(width, x1))
    y0 = max(0, min(height - 1, y0))
    y1 = max(y0 + 1, min(height, y1))

    return x0, y0, x1, y1


def main(argv):
    args = argv[1:]

    clear = (0, 0, 255)
    if "--clear" in args:
        at = args.index("--clear")
        clear = tuple(int(v) for v in args[at + 1].split(","))
        del args[at:at + 2]

    tile = None
    lo = None
    hi = None
    if "--tile" in args:
        at = args.index("--tile")
        tile = int(args[at + 1])
        del args[at:at + 2]
    if "--min" in args:
        at = args.index("--min")
        lo = float(args[at + 1])
        del args[at:at + 2]
    if "--max" in args:
        at = args.index("--max")
        hi = float(args[at + 1])
        del args[at:at + 2]

    order = None
    if "--decreasing" in args:
        at = args.index("--decreasing")
        order = [int(v) for v in args[at + 1].split(",")]
        del args[at:at + 2]

    slack = 2.0
    if "--slack" in args:
        at = args.index("--slack")
        slack = float(args[at + 1])
        del args[at:at + 2]

    factor = None
    if "--factor" in args:
        at = args.index("--factor")
        factor = float(args[at + 1])
        del args[at:at + 2]

    all_clear = False
    if "--all-clear" in args:
        all_clear = True
        args.remove("--all-clear")

    if len(args) < 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2

    path = args[0]
    box = [float(v) for v in args[1].split(",")]
    cols, rows = (int(v) for v in args[2].split(","))

    width, height, step, pixels, top_down = read_tga(path)
    x0, y0, x1, y1 = box_pixels(width, height, step, pixels, top_down, box)

    name = os.path.basename(path)
    tw = (x1 - x0) // cols
    th = (y1 - y0) // rows

    if tw < 1 or th < 1:
        print("%s: the box is smaller than the grid asked for" % name)
        return 1

    coverage = []

    for r in range(rows):
        for c in range(cols):
            drawn = 0
            total = 0

            for ty in range(th):
                sy = y0 + r * th + ty
                fy = sy if top_down else (height - 1 - sy)

                base = fy * width * step

                for tx in range(tw):
                    i = base + (x0 + c * tw + tx) * step

                    total += 1
                    if (pixels[i + 2], pixels[i + 1], pixels[i]) != clear:
                        drawn += 1

            coverage.append(100.0 * drawn / total if total else 0.0)

    print("%s: %s" % (name, ", ".join(
        "tile %d %.1f%%" % (i, v) for i, v in enumerate(coverage))))

    failed = False

    # ONE LINE PER CLAIM, and this tool makes several about one picture: a
    # tile against a bound, every tile clear, an ordering, and a rate of fall.
    # Folding them into one number would put a percentage and a ratio under
    # one name.
    if all_clear:
        for i, v in enumerate(coverage):
            say_margin("tga_atlas_coverage/%s/tile%d" % (name, i), v, None, 0.5)

    if tile is not None and 0 <= tile < len(coverage):
        say_margin("tga_atlas_coverage/%s/tile%d" % (name, tile),
                   coverage[tile], lo, hi)

    if order is not None:
        for a, b in zip(order, order[1:]):
            say_margin("tga_atlas_coverage/%s/order%d-%d" % (name, a, b),
                       coverage[b] - coverage[a], None, slack)
            if factor is not None and coverage[b]:
                say_margin("tga_atlas_coverage/%s/fall%d-%d" % (name, a, b),
                           coverage[a] / coverage[b], factor, None)

    if all_clear:
        for i, v in enumerate(coverage):
            if v > 0.5:
                print("%s: tile %d is %.1f%% drawn and every tile should be clear"
                      % (name, i, v))
                failed = True

    if tile is not None:
        if tile < 0 or tile >= len(coverage):
            print("%s: there is no tile %d in a %dx%d grid" % (name, tile, cols, rows))
            failed = True
        else:
            v = coverage[tile]
            if lo is not None and v < lo:
                print("%s: tile %d is %.1f%% drawn, wanted at least %.1f%%"
                      % (name, tile, v, lo))
                failed = True
            if hi is not None and v > hi:
                print("%s: tile %d is %.1f%% drawn, wanted at most %.1f%%"
                      % (name, tile, v, hi))
                failed = True

    if order is not None:
        for a, b in zip(order, order[1:]):
            if coverage[b] > coverage[a] + slack:
                print("%s: tile %d is %.1f%% drawn and tile %d only %.1f%%, so the "
                      "volumes do not shrink towards the eye"
                      % (name, b, coverage[b], a, coverage[a]))
                failed = True
            elif factor is not None and coverage[b] * factor > coverage[a]:
                print("%s: tile %d is %.1f%% drawn against tile %d's %.1f%%, a fall "
                      "of %.2fx where at least %.2fx was wanted"
                      % (name, b, coverage[b], a, coverage[a],
                         coverage[a] / coverage[b] if coverage[b] else 0.0, factor))
                failed = True

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
