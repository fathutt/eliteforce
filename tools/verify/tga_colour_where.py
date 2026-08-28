#!/usr/bin/env python3
"""Where on the screen a colour is, not just whether it is there.

tga_has_colour.py answers "did this get drawn". That is the right question for a
head-up display and the wrong one for a sky: a sky face drawn upside down, or
mirrored, or on the wrong axis, contains exactly the same pixels as one drawn
correctly. What changes is where they are.

So this reports, for each colour asked about, how many pixels carry it and where
their centre of mass is, in fractions of the image - 0,0 top left, 1,1 bottom
right - and optionally asserts that the centre falls inside a box.

    tga_colour_where.py <shot.tga> R,G,B [R,G,B ...]
    tga_colour_where.py <shot.tga> R,G,B@x0,y0,x1,y1 [...]

The second form is the assertion: the colour must be present and its centroid
must land inside the given box. A colour that is absent fails either way, which
is deliberate - "not drawn at all" and "drawn in the wrong place" are the same
kind of wrong here.

    tga_colour_where.py <shot.tga> R,G,B@x0,y0,x1,y1 --inside

--inside asks for EVERY pixel instead of the average of them, and names the
furthest one that is not. A centroid cannot say "and nothing landed outside":
a shape half of which has slid out of its box still averages to somewhere near
the middle of it. The box has to be a box the drawing is supposed to be
contained by - an element's own rectangle - rather than a region of interest.

Targa stores blue, green, red; that is handled, and it matters more than usual
because the fixture's sky colours are chosen so a channel swap turns one face's
colour into another's.
"""

import os
import struct
import sys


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


def parse_spec(spec):
    box = None
    if "@" in spec:
        spec, _, boxpart = spec.partition("@")
        x0, y0, x1, y1 = (float(v) for v in boxpart.split(","))
        box = (x0, y0, x1, y1)
    r, g, b = (int(v) for v in spec.split(","))
    return (r, g, b), box


def write_tga(path, width, height, pixels):
    """A 24-bit bottom-up Targa, for the selftest. pixels is (x, y) -> (r,g,b),
    y measured downwards, which is how the reader reports."""
    body = bytearray()
    for row in range(height):
        y = height - 1 - row
        for x in range(width):
            r, g, b = pixels.get((x, y), (0, 0, 0))
            body += bytes((b, g, r))
    header = bytes((0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0))
    header += struct.pack("<HH", width, height) + bytes((24, 0))
    with open(path, "wb") as f:
        f.write(header + bytes(body))


def selftest():
    """What a frame cannot prove about this tool.

    The middle case is the one that matters and it is the one that was missing:
    a shape whose CENTROID is inside the box while part of it is not. That is
    not a corner case in this bench - it is what a scene rendered into the
    wrong viewport looks like when the drawing is small and the box is large,
    and the box check stayed green through exactly that mutation until --inside
    existed. So it is asserted here, in arithmetic, rather than left to the one
    lane that happens to use it.
    """
    import tempfile

    failures = []

    def check(condition, what):
        print(("ok   " if condition else "FAIL ") + what)
        if not condition:
            failures.append(what)

    cyan = (0, 255, 255)
    with tempfile.TemporaryDirectory() as tmp:
        # 100x100. A 10x10 square of cyan whose left edge is at x=20.
        inner = os.path.join(tmp, "inner.tga")
        write_tga(inner, 100, 100,
                  {(x, y): cyan for x in range(20, 30) for y in range(20, 30)})

        # The same square moved so that it straddles the left edge of the box
        # below while its centre stays inside it.
        edge = os.path.join(tmp, "edge.tga")
        write_tga(edge, 100, 100,
                  {(x, y): cyan for x in range(6, 16) for y in range(20, 30)})

        empty = os.path.join(tmp, "empty.tga")
        write_tga(empty, 100, 100, {})

        # 0.1,0.1-0.4,0.4 is pixels 9.9..39.6 on a 100 wide image.
        box = "0,255,255@0.1,0.1,0.4,0.4"

        check(main(["x", inner, box]) == 0, "colour inside its box passes")
        check(main(["x", inner, box, "--inside"]) == 0,
              "colour wholly inside its box passes with --inside")
        check(main(["x", empty, box]) != 0, "a colour that is absent fails")
        check(main(["x", edge, box]) == 0,
              "a shape hanging out of the box still centres inside it")
        check(main(["x", edge, box, "--inside"]) != 0,
              "a shape hanging out of the box fails with --inside")

    if failures:
        print("%d selftest failure(s)" % len(failures), file=sys.stderr)
        return 1
    return 0


def main(argv):
    if len(argv) == 2 and argv[1] == "--selftest":
        return selftest()

    if len(argv) < 3:
        print("usage: %s <shot.tga> R,G,B[@x0,y0,x1,y1] ..." % argv[0],
              file=sys.stderr)
        return 2

    path = argv[1]
    args = list(argv[2:])
    inside = "--inside" in args
    args = [a for a in args if a != "--inside"]

    # A TOLERANCE, for the same reason as in tga_has_colour.py: the colour here
    # is a tag saying WHICH face or WHICH element, and a tone curve or a colour
    # space moves every level in the frame by design. Nought is the default, so
    # lanes that have not been told otherwise are unchanged. A pixel counts for
    # the wanted colour it is nearest to, so two tags stay two tags.
    tol = 0
    if "--tol" in args:
        i = args.index("--tol")
        tol = int(args[i + 1])
        del args[i:i + 2]

    wanted = [parse_spec(a) for a in args]

    width, height, data, offset, stride, top_down = read_tga(path)
    colours = [c for c, _ in wanted]

    # count, sum x, sum y, and the extremes, which are what --inside reads.
    stats = {c: [0, 0.0, 0.0, width, height, -1, -1] for c, _ in wanted}
    for row in range(height):
        # Targa is bottom-up unless the descriptor says otherwise; the fraction
        # reported is in screen terms, so flip when it is not.
        y = row if top_down else (height - 1 - row)
        base = offset + row * width * stride
        for x in range(width):
            i = base + x * stride
            pixel = (data[i + 2], data[i + 1], data[i])
            if tol <= 0:
                s = stats.get(pixel)
            else:
                best = None
                best_d = tol
                for c in colours:
                    d = max(abs(pixel[0] - c[0]), abs(pixel[1] - c[1]),
                            abs(pixel[2] - c[2]))
                    if d <= best_d:
                        best_d = d
                        best = c
                s = stats[best] if best is not None else None
            if s is not None:
                s[0] += 1
                s[1] += x
                s[2] += y
                s[3] = min(s[3], x)
                s[4] = min(s[4], y)
                s[5] = max(s[5], x)
                s[6] = max(s[6], y)

    failures = []
    for colour, box in wanted:
        count, sx, sy, x0px, y0px, x1px, y1px = stats[colour]
        if count == 0:
            print("%s: rgb%s absent" % (path, colour))
            if box:
                failures.append("%s: rgb%s is not in the picture at all"
                                % (path, colour))
            continue

        cx = (sx / count) / max(width - 1, 1)
        cy = (sy / count) / max(height - 1, 1)
        print("%s: rgb%s x%d, centre %.3f,%.3f, spans %d,%d-%d,%d"
              % (path, colour, count, cx, cy, x0px, y0px, x1px, y1px))

        if box:
            x0, y0, x1, y1 = box
            if not (x0 <= cx <= x1 and y0 <= cy <= y1):
                failures.append(
                    "%s: rgb%s centres at %.3f,%.3f, wanted inside %.2f,%.2f-%.2f,%.2f"
                    % (path, colour, cx, cy, x0, y0, x1, y1))
            elif inside:
                # The corners, in pixels, of the box that was asked for.
                bx0 = x0 * max(width - 1, 1)
                bx1 = x1 * max(width - 1, 1)
                by0 = y0 * max(height - 1, 1)
                by1 = y1 * max(height - 1, 1)
                out = []
                if x0px < bx0:
                    out.append("%d past its left edge" % int(bx0 - x0px))
                if x1px > bx1:
                    out.append("%d past its right edge" % int(x1px - bx1))
                if y0px < by0:
                    out.append("%d past its top edge" % int(by0 - y0px))
                if y1px > by1:
                    out.append("%d past its bottom edge" % int(y1px - by1))
                if out:
                    failures.append(
                        "%s: rgb%s reaches %s, and all of it was supposed to be "
                        "inside %.2f,%.2f-%.2f,%.2f"
                        % (path, colour, ", ".join(out), x0, y0, x1, y1))

    for f in failures:
        print(f, file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
