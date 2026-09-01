#!/usr/bin/env python3
"""Do two parts of one frame differ, and by how much?

Every other comparison here is between two frames. This one is inside a single
frame, and it exists because counting differing pixels could not answer the
question volumetric fog asks.

That question is whether the fog's colour follows the map's lighting. The
obvious check - photograph the scene with the effect off and on and count what
changed - passes just as happily when the effect reads ONE cell of the light
volume everywhere: every fogged pixel still changes, and the count and the
centre of mass look the same either way. Mutation-tested, and it passed. A check
that cannot fail is not a check.

What separates the two is a gradient. Put a bright half and a dim half in the
volume, look at two patches of frame at the same distance, and a working march
reports different colours for them while a constant one reports the same colour
twice. So this measures the MEAN of a channel in two boxes and asserts how far
apart they are - with an upper bound as well as a lower one, because the same
tool then states the control: with the effect off, those two patches have to
agree.

    tga_box_delta.py <frame.tga> x0,y0,x1,y1 x0,y0,x1,y1 CHANNEL [--min N] [--max N]
                     [--peak]

Boxes are fractions of the image, 0,0 top left. CHANNEL is r, g, b or l for
luminance. Targa stores blue, green, red; handled below.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402
from margin import say as say_margin  # noqa: E402


# THE SAME TABLE AS EVERYWHERE ELSE THAT ASKS THIS QUESTION, and the question is
# "how much LIGHT is here", not "what level is here". A tone curve is steep in
# the darks and flat in the brights, so a difference of a hundred levels between
# two dark boxes and between two bright ones are not the same event at all -
# see tone.py. Built once because tone.light bisects and a box is large.
_LIGHT = {}


def light_of(level, curve):
    """A level back to what was behind it, for one of the two pipelines.

    --light is for a surface in the world, which met an exposure, a tone curve
    and the sRGB encode. --light-ui is for something drawn over it: the
    interface goes in after the curve and before the encode - see vk_tonemap -
    so only the encode has to be undone. Using the wrong one is not a small
    error: on a dark panel the two answers differ by a factor of three.
    """
    table = _LIGHT.get(curve)
    if table is None:
        table = [tone.light(v / 255.0, tonemap=curve) * 255.0 for v in range(256)]
        _LIGHT[curve] = table
    return table[int(level)]

CHANNELS = {"b": 0, "g": 1, "r": 2, "l": -1}


def read_tga(path):
    with open(path, "rb") as handle:
        data = handle.read()

    idlen, cmaptype, imgtype = data[0], data[1], data[2]
    width, height = struct.unpack_from("<HH", data, 12)
    depth, descriptor = data[16], data[17]

    if cmaptype != 0 or imgtype != 2 or depth not in (24, 32):
        raise SystemExit(f"{path}: not an uncompressed true-colour targa")

    stride = depth // 8
    start = 18 + idlen
    pixels = data[start:start + width * height * stride]
    if len(pixels) < width * height * stride:
        raise SystemExit(f"{path}: truncated, {len(pixels)} bytes of pixel data")

    return width, height, stride, pixels, bool(descriptor & 0x20)


# in_light DEFAULTS TO None, AND False IS NOT THE SAME THING.
#
# The body below asks "is in_light not None" to decide whether to convert at
# all, and then passes the same value on as the CURVE to convert with. A default
# of False therefore meant "yes, convert, with curve False" - and False is 0,
# which is the interface curve. Every caller in this tree passes the value
# explicitly, so nothing has ever taken that path; it was a defect waiting for
# the first caller who did not.
def box_mean(width, height, stride, pixels, top_down, box, channel, peak=False,
             in_light=None):
    """The mean of a box, or its BRIGHTEST pixel.

    The mean is right for a patch of surface: fog, a panel, a wall. It is wrong
    for a GLYPH, and that difference cost a check. An arrow drawn dim and an
    arrow drawn bright sit in the same 16x16 box, and the box is mostly the
    background behind them - measured, 14.7 against 12.1, where the arrows
    themselves are 130 and 45. The mean answers a question about the box; the
    peak answers the one about the thing in it.
    """
    x0, y0, x1, y1 = (float(v) for v in box.split(","))
    total = 0.0
    count = 0
    best = 0.0

    for row in range(int(y0 * height), int(y1 * height)):
        src = row if top_down else height - 1 - row
        base = src * width * stride
        for col in range(int(x0 * width), int(x1 * width)):
            i = base + col * stride
            if in_light is not None:
                b, g, r = ( light_of(pixels[i], in_light),
                            light_of(pixels[i + 1], in_light),
                            light_of(pixels[i + 2], in_light) )
            else:
                b, g, r = pixels[i], pixels[i + 1], pixels[i + 2]

            if channel < 0:
                # Rec. 601 luma, on the same byte order as everything else here.
                value = 0.114 * b + 0.587 * g + 0.299 * r
            else:
                value = ( b, g, r )[channel]

            total += value
            if value > best:
                best = value
            count += 1

    if count == 0:
        raise SystemExit(f"the box {box} covers no pixels of a {width}x{height} frame")

    return best if peak else total / count


def main():
    args = sys.argv[1:]
    if len(args) < 4:
        raise SystemExit(__doc__)

    path, box_a, box_b, name = args[0], args[1], args[2], args[3]
    lo = None
    hi = None
    peak = False
    in_light = None

    i = 4
    while i < len(args):
        if args[i] == "--min" and i + 1 < len(args):
            lo = float(args[i + 1])
            i += 2
        elif args[i] == "--max" and i + 1 < len(args):
            hi = float(args[i + 1])
            i += 2
        elif args[i] == "--peak":
            peak = True
            i += 1
        elif args[i] == "--light":
            in_light = tone.DEFAULT_TONEMAP
            i += 1
        elif args[i] == "--light-ui":
            in_light = 0
            i += 1
        else:
            raise SystemExit(f"unexpected argument: {args[i]}")

    if name not in CHANNELS:
        raise SystemExit(f"unknown channel {name}; known: r g b l")

    width, height, stride, pixels, top_down = read_tga(path)
    channel = CHANNELS[name]

    mean_a = box_mean(width, height, stride, pixels, top_down, box_a, channel,
                      peak, in_light)
    mean_b = box_mean(width, height, stride, pixels, top_down, box_b, channel,
                      peak, in_light)
    delta = abs(mean_a - mean_b)

    what = "peaks at" if peak else "is"
    if in_light is not None:
        what += " in light"
    print(f"{path}: {name} {what} {mean_a:.1f} in {box_a} and {mean_b:.1f} in {box_b},"
          f" apart by {delta:.1f}")

    say_margin("tga_box_delta/%s/%s%s"
               % (path.rsplit("/", 1)[-1].replace(".tga", ""), name,
                  "/light" if in_light is not None else ""),
               delta, lo, hi)

    if lo is not None and delta < lo:
        print(f"  wanted at least {lo:.1f}. The two patches agree, so whatever was")
        print("  meant to vary between them did not.")
        return 1

    if hi is not None and delta > hi:
        print(f"  wanted at most {hi:.1f}. The two patches were supposed to agree.")
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
