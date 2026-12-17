#!/usr/bin/env python3
"""Where two frames differ, not how much."""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402
from margin import say as say_margin  # noqa: E402

THRESHOLD = 40


# --light: THE THRESHOLD IS ABOUT LIGHT, NOT ABOUT LEVELS.
_LIGHT = None


def light_of(level):
    global _LIGHT
    if _LIGHT is None:
        _LIGHT = [tone.light(v / 255.0) * 255.0 for v in range(256)]
    return _LIGHT[level]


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

    top_down = bool(descriptor & 0x20)
    return width, height, stride, pixels, top_down


def main():
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)

    args = sys.argv[1:]
    threshold = THRESHOLD
    if "--threshold" in args:
        at = args.index("--threshold")
        threshold = int(args[at + 1])
        del args[at:at + 2]

    in_light = "--light" in args
    if in_light:
        args.remove("--light")

    # "the same picture", which is not the same request as "at most N pixels
    # differ". A limit of zero cannot say it: zero already means "no maximum"
    # to every caller that passes it, and quietly changing that would move the
    # meaning of every existing lane's arguments.
    same = "--same" in args
    if same:
        args.remove("--same")

    only_inside = "--only-inside" in args
    if only_inside:
        args.remove("--only-inside")

    # A SECOND PLACE A DIFFERENCE IS ALLOWED, and it exists for one reason:
    # moving a highlight changes TWO rows.
    also = None
    if "--also-inside" in args:
        i = args.index("--also-inside")
        also = tuple(float(v) for v in args[i + 1].split(","))
        del args[i:i + 2]

    # WHAT IS NOT PART OF THE PICTURE AT ALL.
    allow_outside = 0
    if "--outside" in args:
        i = args.index("--outside")
        allow_outside = int(args[i + 1])
        del args[i:i + 2]

    # A SEAM IS ONE PIXEL WIDE. A DIFFERENCE IS NOT.
    min_run = 1
    if "--min-run" in args:
        i = args.index("--min-run")
        min_run = int(args[i + 1])
        del args[i:i + 2]

    crop = None
    if "--crop" in args:
        i = args.index("--crop")
        crop = tuple(float(v) for v in args[i + 1].split(","))
        del args[i:i + 2]

    without, with_it, box = args[0], args[1], args[2]
    want = int(args[3]) if len(args) > 3 else 100
    limit = int(args[4]) if len(args) > 4 else 0

    x0, y0, x1, y1 = (float(v) for v in box.split(","))

    aw, ah, astride, apix, atop = read_tga(without)
    bw, bh, bstride, bpix, btop = read_tga(with_it)

    if (aw, ah) != (bw, bh):
        raise SystemExit(f"{without} is {aw}x{ah} and {with_it} is {bw}x{bh}")

    count = 0
    sx = 0.0
    sy = 0.0
    outside = 0
    worst = None

    px0, py0 = x0 * aw, y0 * ah
    px1, py1 = x1 * aw, y1 * ah

    if crop:
        cx0, cy0 = crop[0] * aw, crop[1] * ah
        cx1, cy1 = crop[2] * aw, crop[3] * ah
    else:
        cx0, cy0, cx1, cy1 = 0, 0, aw, ah

    for row in range(ah):
        arow = row if atop else ah - 1 - row
        brow = row if btop else bh - 1 - row
        abase = arow * aw * astride
        bbase = brow * bw * bstride
        if not ( cy0 <= row <= cy1 ):
            continue

        differs = []

        for col in range(aw):
            if not ( cx0 <= col <= cx1 ):
                differs.append( False )
                continue

            ai = abase + col * astride
            bi = bbase + col * bstride
            if in_light:
                differs.append(
                    abs(light_of(apix[ai]) - light_of(bpix[bi])) > threshold
                    or abs(light_of(apix[ai + 1]) - light_of(bpix[bi + 1])) > threshold
                    or abs(light_of(apix[ai + 2]) - light_of(bpix[bi + 2])) > threshold )
            else:
                differs.append( abs(apix[ai] - bpix[bi]) > threshold
                    or abs(apix[ai + 1] - bpix[bi + 1]) > threshold
                    or abs(apix[ai + 2] - bpix[bi + 2]) > threshold )

        if min_run > 1:
            col = 0
            while col < len( differs ):
                if not differs[col]:
                    col += 1
                    continue
                run = 0
                while col + run < len( differs ) and differs[col + run]:
                    run += 1
                if run < min_run:
                    for i in range( col, col + run ):
                        differs[i] = False
                col += run

        for col in range(aw):
            if differs[col]:
                count += 1
                sx += col
                sy += row

                inside = ( px0 <= col <= px1 and py0 <= row <= py1 )

                if only_inside and not inside and also:
                    inside = ( also[0] * aw <= col <= also[2] * aw and
                        also[1] * ah <= row <= also[3] * ah )

                if only_inside and not inside:
                    outside += 1
                    # The worst stray is the one furthest from the box, and it
                    # is what gets named: a report that says "1400 pixels
                    # outside" sends somebody looking at the whole frame, and
                    # one that says "at 12,600" sends them to the thing that
                    # moved.
                    away = max( px0 - col, col - px1, py0 - row, row - py1 )
                    if worst is None or away > worst[0]:
                        worst = ( away, col, row )

    # THE BOUND, SAID OUT LOUD, ON EVERY RUN, AND FOR THE BOUND THE CALLER
    # PASSED. See tools/verify/margin.py. --same is a ceiling of nought on the
    # count; the ordinary form is a window; --only-inside adds a second bound on
    # a different quantity, so it gets its own line rather than being folded
    # into the count's.
    label = "tga_diff_where/%s:%s" % (
        with_it.rsplit("/", 1)[-1].replace(".tga", ""),
        without.rsplit("/", 1)[-1].replace(".tga", ""))

    if same:
        say_margin(label + "/same", count, None, 0)
    else:
        say_margin(label + "/count", count, want, limit if limit else None)
        if only_inside:
            say_margin(label + "/outside", outside, None, allow_outside)

    if same:
        if count == 0:
            print(f"{with_it}: identical to {without} beyond a step of {threshold}")
            return 0
        cx = sx / count / aw
        cy = sy / count / ah
        print(f"{with_it}: {count} pixel(s) differ from {without}, centre {cx:.3f},{cy:.3f}"
              f", and they were supposed to be the same picture")
        return 1

    if count < want:
        print(f"{with_it}: {count} pixel(s) differ from {without}, wanted at least {want}")
        print("  Nothing was drawn, or it was drawn in the same colour as what is behind it.")
        return 1

    if limit and count > limit:
        print(f"{with_it}: {count} pixel(s) differ from {without}, wanted at most {limit}")
        print("  It was drawn, in the right place, and it is too big - which for a shape")
        print("  with a known area means it is the wrong shape.")
        return 1

    # Nothing differed, and the caller asked for nothing - which is a question
    # about sameness rather than a check of a shape, and the answer is yes.
    if count == 0:
        print(f"{with_it}: identical to {without} beyond a step of {threshold}")
        return 0

    cx = sx / count / aw
    cy = sy / count / ah

    if only_inside and outside > allow_outside:
        print(f"{with_it}: {count} pixel(s) differ, {outside} of them outside"
              f" {x0},{y0}-{x1},{y1}, the furthest at {worst[1]},{worst[2]}")
        print("  Something changed that was not supposed to. On a screen of rows this is")
        print("  a redraw touching more than the row that was clicked.")
        return 1

    inside = x0 <= cx <= x1 and y0 <= cy <= y1
    print(f"{with_it}: {count} pixel(s) differ, centre {cx:.3f},{cy:.3f}"
          f" (wanted inside {x0},{y0}-{x1},{y1})")

    if not inside:
        print("  The difference is real but it is somewhere else. On a window that is not")
        print("  4:3 this is what a coordinate computed in one space and drawn in another")
        print("  looks like: the right picture, at the centre of a rectangle that is not")
        print("  the one on screen.")
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
