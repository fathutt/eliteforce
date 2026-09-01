#!/usr/bin/env python3
"""The colour that covers most of a region, and where that colour sits.

WHY THIS EXISTS. Several checks in this bench name an exact eight-bit colour -
"the sky face is rgb(0,153,0)", "the floor is white" - and use it as a TAG:
which face is this, is the floor drawn, is it in front of the camera. The exact
level was never the question. It was a convenient way to ask, and it stopped
being available the day a tone curve and a colour space went into the frame,
because both move every level by design. A check that demands a level is a check
that demands the renderer not change.

So this asks the question the lane actually has: what colour covers most of this
region, how much of it does it cover, and where is its centre of mass. The
answers are compared against each other rather than against a number typed in a
year ago - a sky face drawn upside down still has the same dominant colour and a
different centroid; a face on the wrong axis has a different dominant colour
from its neighbours.

    tga_dominant.py <shot.tga> [--box x0,y0,x1,y1] [--min-share 0.5]
                    [--centre x0,y0,x1,y1] [--quantise 8]

  --box        the region to look in, in fractions of the image. Default: all.
  --min-share  fail unless the dominant colour covers at least this fraction of
               the region. This is the "is it drawn at all" half.
  --centre     fail unless the dominant colour's centre of mass falls in this
               box, in fractions of the IMAGE. This is the "in the right place"
               half.
  --quantise   round each channel to a multiple of this before counting, so a
               region that is one colour with a gradient over it still has one
               dominant colour. Default 8, which is three levels either side.

Prints the dominant colour, its share and its centroid, so a lane can report the
number it saw rather than only that it was wrong.

Targa stores blue, green, red; that is handled.
"""

import os
import struct
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from margin import say as say_margin  # noqa: E402


def read_tga(path):
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 18:
        raise ValueError("%s is too short to be a Targa" % path)
    id_len = data[0]
    bpp = data[16]
    descriptor = data[17]
    width, height = struct.unpack_from("<HH", data, 12)
    if bpp not in (24, 32):
        raise ValueError("%s is %d bits per pixel, expected 24 or 32" % (path, bpp))
    top_down = bool(descriptor & 0x20)
    return width, height, data, 18 + id_len, bpp // 8, top_down


def box_of(spec, width, height):
    x0, y0, x1, y1 = (float(v) for v in spec.split(","))
    return (int(x0 * width), int(y0 * height),
            int(x1 * width), int(y1 * height))


def main(argv):
    if len(argv) == 2 and argv[1] == "--selftest":
        return selftest()

    if len(argv) < 2:
        print("usage: %s <shot.tga> [--box x0,y0,x1,y1] [--min-share f] "
              "[--centre x0,y0,x1,y1] [--quantise n]" % argv[0], file=sys.stderr)
        return 2

    path = argv[1]
    args = list(argv[2:])

    def opt(name, default=None):
        if name in args:
            i = args.index(name)
            v = args[i + 1]
            del args[i:i + 2]
            return v
        return default

    box_spec = opt("--box")
    centre_spec = opt("--centre")
    min_share = float(opt("--min-share", "0"))
    quantise = int(opt("--quantise", "8"))

    width, height, data, offset, stride, top_down = read_tga(path)

    if box_spec:
        bx0, by0, bx1, by1 = box_of(box_spec, width, height)
    else:
        bx0, by0, bx1, by1 = 0, 0, width, height

    counts = {}
    sums = {}
    total = 0
    q = max(1, quantise)

    for row in range(height):
        y = row if top_down else (height - 1 - row)
        if y < by0 or y >= by1:
            continue
        base = offset + row * width * stride
        for x in range(bx0, bx1):
            i = base + x * stride
            key = (data[i + 2] // q * q, data[i + 1] // q * q, data[i] // q * q)
            counts[key] = counts.get(key, 0) + 1
            s = sums.get(key)
            if s is None:
                sums[key] = [float(x), float(y)]
            else:
                s[0] += x
                s[1] += y
            total += 1

    if total == 0:
        print("%s: the box is empty" % path, file=sys.stderr)
        return 1

    colour = max(counts, key=lambda c: counts[c])
    count = counts[colour]
    share = count / float(total)
    cx = sums[colour][0] / count / width
    cy = sums[colour][1] / count / height

    print("%s: dominant rgb%s, %.3f of the box, centre %.3f,%.3f"
          % (path, colour, share, cx, cy))

    failures = []
    say_margin("tga_dominant/%s/share"
               % path.rsplit("/", 1)[-1].replace(".tga", ""),
               share, min_share, None)

    if share < min_share:
        failures.append("%s: the dominant colour covers %.3f of the box, "
                        "wanted at least %.3f" % (path, share, min_share))
    if centre_spec:
        cx0, cy0, cx1, cy1 = (float(v) for v in centre_spec.split(","))
        if not (cx0 <= cx <= cx1 and cy0 <= cy <= cy1):
            failures.append("%s: the dominant colour centres at %.3f,%.3f, "
                            "wanted inside %s" % (path, cx, cy, centre_spec))

    for f in failures:
        print(f, file=sys.stderr)
    return 1 if failures else 0


def selftest():
    import tempfile
    failures = []

    def check(ok, what):
        if ok:
            print("ok   %s" % what)
        else:
            failures.append(what)
            print("FAIL %s" % what, file=sys.stderr)

    def write(path, pixels, width, height):
        header = bytearray(18)
        header[2] = 2
        struct.pack_into("<HH", header, 12, width, height)
        header[16] = 24
        with open(path, "wb") as f:
            f.write(bytes(header))
            f.write(pixels)

    with tempfile.TemporaryDirectory() as tmp:
        w = h = 40
        # A frame that is mostly one colour with a small patch of another in
        # the lower right, written bottom-up as Targa expects.
        px = bytearray()
        for row in range(h):
            y = h - 1 - row
            for x in range(w):
                if x >= 30 and y >= 30:
                    px += bytes((0, 0, 200))       # blue,green,red -> red
                else:
                    px += bytes((0, 200, 0))       # -> green
        shot = os.path.join(tmp, "a.tga")
        write(shot, bytes(px), w, h)

        check(main(["x", shot, "--min-share", "0.5"]) == 0,
              "the colour covering most of the frame is the dominant one")
        check(main(["x", shot, "--box", "0.75,0.75,1.0,1.0",
                    "--min-share", "0.9"]) == 0,
              "a box over the patch makes the patch dominant")
        check(main(["x", shot, "--box", "0.75,0.75,1.0,1.0",
                    "--centre", "0.0,0.0,0.2,0.2"]) != 0,
              "a dominant colour outside the wanted centre fails")
        check(main(["x", shot, "--min-share", "0.99"]) != 0,
              "a share below the bar fails")
        # Quantisation: a gradient of near-identical greens is one colour.
        px2 = bytearray()
        for row in range(h):
            for x in range(w):
                px2 += bytes((0, 200 + (x % 4), 0))
        shot2 = os.path.join(tmp, "b.tga")
        write(shot2, bytes(px2), w, h)
        check(main(["x", shot2, "--min-share", "0.99", "--quantise", "8"]) == 0,
              "quantisation gathers a gradient into one dominant colour")
        check(main(["x", shot2, "--min-share", "0.99", "--quantise", "1"]) != 0,
              "without quantisation the same gradient has no dominant colour")

    if failures:
        print("%d selftest failure(s)" % len(failures), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
