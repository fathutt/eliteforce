#!/usr/bin/env python3
"""How much of a box is neither one thing nor the other?

Every other picture check here asks about a value: is this colour present, is
this box darker than that one. Neither can see a soft edge. A shadow with a hard
edge and a shadow with a filtered one have the same two colours in the same two
places and very nearly the same mean - what changes is the handful of pixels
BETWEEN them, and a count of pixels at a value cannot count pixels that are at
no particular value.

So this counts the ones in the middle. Give it a box across a boundary and the
two levels either side of it; it reports how many pixels fall strictly between,
as a fraction of the box.

    tga_box_spread.py <frame.tga> x0,y0,x1,y1 CHANNEL LO HI
                      [--min N] [--max N]

--min and --max are fractions, not counts, because the box is given in fractions
of the image and its pixel count depends on the window size.

A hard edge gives a few tenths of a per cent - not zero, because the frame is
multisampled and the boundary is not axis-aligned. A nine-tap filter over a
thousand-texel map gives whole per cents. The gap between those is the
measurement, and it needs BOTH bounds: a check that only asks for "more than a
little in the middle" is satisfied by a shadow that has dissolved entirely.

Boxes are fractions of the image, 0,0 top left - the targa origin bit is read,
because this engine writes bottom-up and a box asking about the top of the frame
would otherwise measure the bottom of it. CHANNEL is r, g, b or l for luminance.
Targa stores blue, green, red.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402
from margin import say as say_margin  # noqa: E402


# A level back to the light behind it. The band this tool counts - "neither
# shadow nor floor" - is a band of LIGHT: the two things it is between are a
# surface with a lamp on it and the same surface without, and how far apart
# those land in levels depends entirely on where the tone curve puts them. See
# tone.py.
# Two tables, because there are two pipelines. --light is for a WORLD surface,
# which met an exposure and a tone curve before the encode. --light-ui is for
# something drawn over the world - the interface, and the renderer's own debug
# views, which vk_ao_debug and vk_shadowmap_debug draw AFTER vk_tonemap - where
# only the encode applies. Using the wrong one is not a rounding error: on a
# dark patch the two answers differ by a factor of three.
_LIGHT = {}


def light_of(level, curve=None):
    if curve is None:
        curve = tone.DEFAULT_TONEMAP
    table = _LIGHT.get(curve)
    if table is None:
        table = [tone.light(v / 255.0, tonemap=curve) * 255.0 for v in range(256)]
        _LIGHT[curve] = table
    return table[level]

CHANNELS = {"b": 0, "g": 1, "r": 2, "l": -1}


def read_tga(path):
    with open(path, "rb") as handle:
        data = handle.read()

    if len(data) < 18:
        raise SystemExit("%s: too short to be a targa" % path)

    idlen, kind, bits = data[0], data[2], data[16]
    width, height = struct.unpack_from("<HH", data, 12)

    if kind != 2 or bits not in (24, 32):
        raise SystemExit("%s: only uncompressed 24- or 32-bit targa" % path)

    stride = bits // 8
    off = 18 + idlen
    return width, height, stride, data[off:], bool(data[17] & 0x20)


def main():
    # The value after a flag is not a positional argument. Filtering on a
    # leading "--" alone leaves "0.02" from "--min 0.02" in the list, which is
    # how tga_mean_delta.py came to reject every command line it was given; the
    # note over its own parser says so, and this is the second copy of the same
    # three lines for the same reason.
    args, skip = [], False
    for arg in sys.argv[1:]:
        if skip:
            skip = False
            continue
        if arg in ("--min", "--max"):
            skip = True
            continue
        if arg in ("--light", "--light-ui"):
            continue
        if arg.startswith("--"):
            continue
        args.append(arg)

    if len(args) != 5:
        raise SystemExit(__doc__)

    path, box_s, channel, lo_s, hi_s = args
    if channel not in CHANNELS:
        raise SystemExit("channel is r, g, b or l")

    in_light = None
    if "--light" in sys.argv:
        in_light = tone.DEFAULT_TONEMAP
    elif "--light-ui" in sys.argv:
        in_light = 0
    want_min = want_max = None
    for i, arg in enumerate(sys.argv):
        if arg == "--min" and i + 1 < len(sys.argv):
            want_min = float(sys.argv[i + 1])
        if arg == "--max" and i + 1 < len(sys.argv):
            want_max = float(sys.argv[i + 1])

    lo, hi = float(lo_s), float(hi_s)
    box = tuple(float(v) for v in box_s.split(","))
    if len(box) != 4:
        raise SystemExit("the box is x0,y0,x1,y1 as fractions")

    width, height, stride, pixels, top_down = read_tga(path)

    x0, y0, x1, y1 = box
    cx0, cx1 = int(x0 * width), max(int(x1 * width), int(x0 * width) + 1)
    cy0, cy1 = int(y0 * height), max(int(y1 * height), int(y0 * height) + 1)

    inside = total = 0
    for row in range(cy0, min(cy1, height)):
        src = row if top_down else height - 1 - row
        base = src * width * stride
        for col in range(cx0, min(cx1, width)):
            i = base + col * stride
            b, g, r = pixels[i], pixels[i + 1], pixels[i + 2]
            if in_light is not None:
                b = light_of(b, in_light)
                g = light_of(g, in_light)
                r = light_of(r, in_light)
            if channel == "l":
                v = 0.2126 * r + 0.7152 * g + 0.0722 * b
            else:
                v = ( b, g, r )[CHANNELS[channel]]
            total += 1
            if lo < v < hi:
                inside += 1

    frac = (inside / total) if total else 0.0
    print("%s: %d of %d pixel(s) between %.0f and %.0f%s, %.4f of the box"
          % (path.rsplit("/", 1)[-1], inside, total, lo, hi,
             " in light" if in_light is not None else "", frac))

    say_margin("tga_box_spread/%s/%s%s"
               % (path.rsplit("/", 1)[-1].replace(".tga", ""), channel,
                  "/light" if in_light is not None else ""),
               frac, want_min, want_max)

    if want_min is not None and frac < want_min:
        print("  wanted at least %.4f" % want_min)
        return 1
    if want_max is not None and frac > want_max:
        print("  wanted at most %.4f" % want_max)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
