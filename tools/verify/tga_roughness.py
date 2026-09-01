#!/usr/bin/env python3
"""How rough a picture is, per pixel, inside a box - and whether that is too much.

    tga_roughness.py <shot.tga> x0,y0,x1,y1 [--max N] [--min N]
    tga_roughness.py --selftest

The number is the mean absolute difference between horizontally adjacent pixels,
summed over the three channels. It answers a question no other tool here asks:
not "is this the right colour" or "did this change", but "how much does this
surface change from one pixel to the next".

WHAT IT IS FOR. A procedural surface - waves computed in closed form rather than
sampled from a texture - has no mip chain, so nothing averages away the detail
that no longer fits between two pixels. What comes out instead is a moire: the
same pitch near and far, at full strength, which is exactly what the eye reads as
"a texture, not a surface". That failure has no wrong colour and no wrong place
in it, so a colour check and a difference check both pass.

--max is the assertion. --min goes with it more often than not: a surface that
has been flattened to nothing also has a low number, and "not aliasing" and "not
there" must not be the same answer.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402
from margin import say as say_margin  # noqa: E402


# --light: HOW MUCH THE LIGHT CHANGES FROM PIXEL TO PIXEL, not how much the
# level does. A surface whose wave field is unchanged reads as rougher or
# smoother purely by where the tone curve puts it, because the curve is steep in
# the darks and flat in the brights - the same slope in light is worth many
# levels down there and few up here. Measured on the water lane: 1.741 in levels
# against a band of 0.80..1.45 that was set before there was a curve.
_LIGHT = None


def light_of(level):
    global _LIGHT
    if _LIGHT is None:
        _LIGHT = [tone.light(v / 255.0) * 255.0 for v in range(256)]
    return _LIGHT[level]


def read(path):
    with open(path, "rb") as handle:
        data = handle.read()

    if len(data) < 18:
        raise ValueError("%s is too short to be a Targa" % path)

    id_len = data[0]
    bpp = data[16]
    descriptor = data[17]
    width, height = struct.unpack_from("<HH", data, 12)

    if bpp not in (24, 32):
        raise ValueError("%s is %d bits per pixel, expected 24 or 32" % (path, bpp))

    offset = 18 + id_len
    stride = bpp // 8
    top_down = bool(descriptor & 0x20)

    def pixel(x, y):
        row = y if top_down else (height - 1 - y)
        i = offset + (row * width + x) * stride
        # Targa stores blue, green, red.
        return data[i + 2], data[i + 1], data[i]

    return width, height, pixel


def roughness(path, box, in_light=False):
    x0, y0, x1, y1 = box
    width, height, raw = read(path)

    if in_light:
        def pixel(x, y):
            c = raw(x, y)
            return (light_of(c[0]), light_of(c[1]), light_of(c[2]))
    else:
        pixel = raw

    left, right = int(x0 * width), int(x1 * width)
    top, bottom = int(y0 * height), int(y1 * height)

    total = 0
    pairs = 0

    for y in range(top, bottom):
        previous = pixel(left, y)
        for x in range(left + 1, right):
            current = pixel(x, y)
            total += (abs(current[0] - previous[0])
                      + abs(current[1] - previous[1])
                      + abs(current[2] - previous[2]))
            pairs += 1
            previous = current

    return (total / pairs if pairs else 0.0), pairs


def write_tga(path, width, height, pixels):
    """A 24-bit bottom-up Targa, for the selftest."""
    body = bytearray()
    for row in range(height):
        y = height - 1 - row
        for x in range(width):
            r, g, b = pixels(x, y)
            body += bytes((b, g, r))
    header = bytes((0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0))
    header += struct.pack("<HH", width, height) + bytes((24, 0))
    with open(path, "wb") as handle:
        handle.write(header + bytes(body))


def selftest():
    """Three pictures whose roughness is known before the tool is run."""
    import tempfile

    failures = []

    def check(condition, what):
        print(("ok   " if condition else "FAIL ") + what)
        if not condition:
            failures.append(what)

    with tempfile.TemporaryDirectory() as tmp:
        flat = os.path.join(tmp, "flat.tga")
        write_tga(flat, 64, 64, lambda x, y: (40, 60, 80))

        # Alternating black and white columns: every neighbouring pair differs
        # by 255 in all three channels, so the answer is exactly 765.
        stripes = os.path.join(tmp, "stripes.tga")
        write_tga(stripes, 64, 64,
                  lambda x, y: (255, 255, 255) if x % 2 else (0, 0, 0))

        # A ramp: one step of one per pixel, per channel.
        ramp = os.path.join(tmp, "ramp.tga")
        write_tga(ramp, 64, 64, lambda x, y: (x, x, x))

        whole = (0.0, 0.0, 1.0, 1.0)

        value, pairs = roughness(flat, whole)
        check(value == 0.0, "a flat picture has no roughness")
        check(pairs == 64 * 63, "every horizontal pair inside the box is counted")

        value, _ = roughness(stripes, whole)
        check(abs(value - 765.0) < 0.001,
              "black and white columns measure exactly 765")

        value, _ = roughness(ramp, whole)
        check(abs(value - 3.0) < 0.001, "a one-per-pixel ramp measures three")

        # The box is honoured, and it is a box rather than a suggestion: the
        # left half of the ramp is as rough as the whole of it, and a box of
        # one column has no pairs in it at all.
        value, _ = roughness(ramp, (0.0, 0.0, 0.5, 1.0))
        check(abs(value - 3.0) < 0.001, "half the ramp is as rough as all of it")

        value, pairs = roughness(ramp, (0.0, 0.0, 0.015, 1.0))
        check(pairs == 0 and value == 0.0, "a box one column wide has no pairs")

    if failures:
        print("%d selftest failure(s)" % len(failures), file=sys.stderr)
        return 1

    return 0


def main(argv):
    if len(argv) == 2 and argv[1] == "--selftest":
        return selftest()

    if len(argv) < 3:
        print("usage: %s <shot.tga> x0,y0,x1,y1 [--max N] [--min N] [--light]" % argv[0],
              file=sys.stderr)
        return 2

    path = argv[1]
    box = tuple(float(v) for v in argv[2].split(","))

    ceiling = floor = None
    in_light = "--light" in argv
    rest = [a for a in argv[3:] if a != "--light"]

    while rest:
        if rest[0] == "--max":
            ceiling = float(rest[1]); rest = rest[2:]
        elif rest[0] == "--min":
            floor = float(rest[1]); rest = rest[2:]
        else:
            print("unknown argument %r" % rest[0], file=sys.stderr)
            return 2

    value, pairs = roughness(path, box, in_light)

    print("%s %s: roughness %.3f over %d pair(s)"
          % (os.path.basename(path), argv[2], value, pairs))

    say_margin("tga_roughness/%s%s"
               % (os.path.basename(path).replace(".tga", ""),
                  "/light" if in_light else ""),
               value, floor, ceiling)

    if ceiling is not None and value > ceiling:
        print("  too rough: %.3f is above the %.3f asked for" % (value, ceiling),
              file=sys.stderr)
        return 1

    if floor is not None and value < floor:
        print("  too smooth: %.3f is below the %.3f asked for" % (value, floor),
              file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
