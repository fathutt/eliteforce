#!/usr/bin/env python3
"""Is one frame brighter than another, and by how much?

tga_diff_where.py answers "did anything change and where", which is the right
question for something drawn or not drawn. It is the wrong question for
exposure: turning the exposure down changes every pixel in the frame, so the
count says "yes, everything" whichever way it went, and the centre of mass says
"the middle". Neither can tell being made brighter from being made darker.

So this measures the MEAN of a box in each of two frames and asserts the
difference between them, with a sign. --min is how much darker the second frame
has to be than the first; a negative --min asks for brighter. Both bounds are
available because a bound in one direction is satisfied by any large enough
change, and an exposure that slammed into its clamp satisfies that as easily as
one that worked.

    tga_mean_delta.py <a.tga> <b.tga> x0,y0,x1,y1 CHANNEL [--min N] [--max N]
                      [--light]

--light MEASURES LIGHT RATHER THAN LEVELS, and for a question about how much
brighter one frame is than another it is the right one. A tone curve is steep at
the bottom and nearly flat at the top, so the same change in lighting is worth
many levels in the darks and a handful in the brights: without this, a bar of
"at least a hundred" is a bar about where in the curve the surfaces happened to
sit. Every pixel is put back through tone.py before the mean is taken - back,
not after, because the mean of converted values is the mean quantity of light
and the conversion of the mean is not. See tone.py.

The box is fractions of the image, 0,0 top left. CHANNEL is r, g, b or l for
luminance. Prints both means and their difference, always, because the number is
usually more use than the verdict. Targa stores blue, green, red.

0,0 TOP left, and that is a promise the first version of this did not keep. A
targa carries its origin in a bit of the image descriptor, and this engine writes
bottom-up, so a box read straight out of the file lands mirrored - ask for the
top of the frame and measure the bottom of it. It went unnoticed for as long as
every caller passed 0,0,1,1, where the two are the same box; the first caller to
ask about a corner got a confident number about the opposite corner.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402
from margin import say as say_margin  # noqa: E402


# One table, built once. tone.light bisects, and a box is a quarter of a million
# pixels.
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


def load(path):
    data = open(path, "rb").read()
    if len(data) < 18:
        raise ValueError("%s: too short to be a targa" % path)

    idlen = data[0]
    kind = data[2]
    width, height = struct.unpack_from("<HH", data, 12)
    bits = data[16]
    top_down = bool(data[17] & 0x20)

    if kind != 2 or bits not in (24, 32):
        raise ValueError("%s: only uncompressed 24- or 32-bit targa" % path)

    stride = bits // 8
    off = 18 + idlen
    return (width, height, stride, data[off:off + width * height * stride],
            top_down)


def box_mean(width, height, stride, pixels, box, channel, top_down,
             in_light=None):
    x0, y0, x1, y1 = box
    cx0, cx1 = int(x0 * width), int(x1 * width)
    cy0, cy1 = int(y0 * height), int(y1 * height)
    cx1 = max(cx1, cx0 + 1)
    cy1 = max(cy1, cy0 + 1)

    total, count = 0.0, 0
    for row in range(cy0, min(cy1, height)):
        base = ( row if top_down else height - 1 - row ) * width * stride
        for col in range(cx0, min(cx1, width)):
            i = base + col * stride
            b, g, r = pixels[i], pixels[i + 1], pixels[i + 2]
            if in_light is not None:
                b = light_of(b, in_light)
                g = light_of(g, in_light)
                r = light_of(r, in_light)
            if channel == "r":
                total += r
            elif channel == "g":
                total += g
            elif channel == "b":
                total += b
            else:
                total += 0.2126 * r + 0.7152 * g + 0.0722 * b
            count += 1

    return total / count if count else 0.0


def main():
    # The value after a flag is not a positional argument, and forgetting that
    # is how the first version of this refused every command line it was given
    # with no message at all.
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

    if len(args) != 4:
        print("usage: tga_mean_delta.py <a.tga> <b.tga> x0,y0,x1,y1 CHANNEL "
              "[--min N] [--max N]", file=sys.stderr)
        return 2

    a_path, b_path, box_s, channel = args
    box = tuple(float(v) for v in box_s.split(","))
    if len(box) != 4:
        print("the box is x0,y0,x1,y1 as fractions", file=sys.stderr)
        return 2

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

    aw, ah, astride, apix, atop = load(a_path)
    bw, bh, bstride, bpix, btop = load(b_path)
    if (aw, ah) != (bw, bh):
        print("%s is %dx%d and %s is %dx%d" % (a_path, aw, ah, b_path, bw, bh),
              file=sys.stderr)
        return 2

    a_mean = box_mean(aw, ah, astride, apix, box, channel, atop, in_light)
    b_mean = box_mean(bw, bh, bstride, bpix, box, channel, btop, in_light)
    darker = a_mean - b_mean

    print("%s %.2f -> %s %.2f, darker by %.2f (%s%s)"
          % (a_path.rsplit("/", 1)[-1], a_mean,
             b_path.rsplit("/", 1)[-1], b_mean, darker, channel,
             ", in light" if in_light else ""))

    # THE BOUND, SAID OUT LOUD, ON EVERY RUN. See tools/verify/margin.py: a
    # green log that prints the measurement and hides the bound cannot be read
    # for checks that are unable to fail.
    say_margin("tga_mean_delta/%s:%s/%s%s"
               % (a_path.rsplit("/", 1)[-1].replace(".tga", ""),
                  b_path.rsplit("/", 1)[-1].replace(".tga", ""),
                  channel, "/light" if in_light else ""),
               darker, want_min, want_max)

    if want_min is not None and darker < want_min:
        print("  wanted darker by at least %.2f" % want_min)
        return 1
    if want_max is not None and darker > want_max:
        print("  wanted darker by at most %.2f" % want_max)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
