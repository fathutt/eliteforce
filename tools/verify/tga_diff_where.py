#!/usr/bin/env python3
"""Where two frames differ, not how much.

ab_frames.py asks whether two runs drew the same picture, which is the question
for a change that is supposed to be invisible. This asks the opposite question
about one thing that is supposed to be visible: something was drawn in the
second frame and not the first, and it belongs in a particular place.

The reason it exists is the crosshair. It was placed at half of 640 in a space
that is as wide as the window is at 480 units tall - 1707 units on 21:9 - so it
sat a fifth of the way in from the left instead of at the centre. On 4:3 the two
numbers are the same and the defect is invisible, which is why it survived thirty
years. No colour check can find it: the crosshair is white and so is half the
fixture. What identifies it is that it is the only thing that changed between a
frame drawn with it and a frame drawn without.

    tga_diff_where.py <without.tga> <with.tga> x0,y0,x1,y1 [min pixels] [max]
                      [--threshold N] [--same] [--only-inside] [--also-inside BOX]
                      [--crop BOX] [--outside N]
                      [--min-run N]

--same asks the other question: that the two frames are the SAME picture, which
is what a conversion that is supposed to change nothing has to answer.

--only-inside is the strict form of the box. Normally the box holds the CENTRE
of what changed, which is the right question for "was this drawn in the right
place" and a weak one for "did anything else move": half the frame can change
and still average out to the middle of the box. With this, every changed pixel
has to be inside it, and the report names the worst stray. That is the question
a screen full of rows asks - a click has to change ONE row - and a centroid
cannot answer it.

--threshold is how far apart a channel has to be before a pixel counts as
changed, and the default of forty is right for anything that REPLACES what was
there. It is wrong for a small multiplier: the caustic web under a liquid
surface shifts most of its pixels by ten to thirty, so counting at forty counts
its tail rather than the effect, and the same code on two machines then reports
four thousand pixels and eight hundred. Lower it for effects like that, and keep
the box: what stops a loose threshold from passing on noise is that the noise is
nowhere in particular.

The box is in fractions of the image, 0,0 top left. The count and the centre of
mass both have to be right: too few pixels means it was not drawn at all, too
many means it is the wrong shape - a disc covers pi/4 of the square that bounds
it, so a square drawn where a disc belongs is a quarter too big - and a centre
outside the box means it was drawn somewhere else.

Targa stores blue, green, red. Handled below.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402
from margin import say as say_margin  # noqa: E402

THRESHOLD = 40


# --light: THE THRESHOLD IS ABOUT LIGHT, NOT ABOUT LEVELS.
#
# Forty levels is a fine bar for "did this pixel change" while a level is the
# number the renderer wrote. Once there is a tone curve in front of it, forty
# levels near white is an enormous change in light and forty levels near black
# is a small one - so a bar in levels asks a different question depending on how
# bright the thing behind the change happens to be.
#
# It cost the crosshair check twice. A white disc over the renderer's 0.75
# marker grey differs by 26 levels and by 64 of light; over a lane's own bright
# backdrop it differs by 23 levels and by 153 of light. In levels the disc was
# reported missing in both. It was drawn, in the right place, at the right size.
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
    #
    # --only-inside asks that everything which changed be in one box, which is
    # the right question for "a click changed one row" and becomes the wrong one
    # the moment the pointer and the keyboard share a focus. Then the row that
    # was focused loses its highlight at the same moment the new one gains it,
    # and a check with one box reports seventeen thousand stray pixels in a
    # screen that is behaving perfectly.
    #
    # Named rather than folded into a bigger box, because the two rows are not
    # adjacent and a box that spanned them would also cover everything between.
    also = None
    if "--also-inside" in args:
        i = args.index("--also-inside")
        also = tuple(float(v) for v in args[i + 1].split(","))
        del args[i:i + 2]

    # WHAT IS NOT PART OF THE PICTURE AT ALL.
    #
    # The frame is letterboxed - 960 pixels of content inside 1280 - and the
    # margins are black by construction. Pixels out there differ between two
    # runs of the same binary by the edge of the blit: measured on the generated
    # normals lane, 9 of them on one run and 90 on the next, all within six
    # pixels of the left edge.
    #
    # A budget for those was tried first and is the wrong shape: it makes the
    # number the check tolerates depend on how noisy the margin happened to be,
    # which is the run written into the check again. --crop says the honest
    # thing instead - this region is the picture, and the rest is not being
    # looked at.
    #
    # Distinct from the box that follows it. The crop decides which pixels are
    # examined; the box is the CLAIM about where the differences among them are.
    # AND A PIXEL OR TWO OF SLACK INSIDE IT, which is a different thing from the
    # crop and needs its own reason.
    #
    # The crop is about a region that is not the picture. This is about the
    # picture itself: the frame is multisampled, and an edge that lands between
    # two samples resolves a level differently from one run to the next.
    # Measured on the generated normals lane once the margins were cropped away:
    # one stray pixel, at 1114,448, which is inside the content and nowhere near
    # the man.
    #
    # Small on purpose. The mutation this check exists to catch - a second thing
    # in the frame changing - moves thousands.
    allow_outside = 0
    if "--outside" in args:
        i = args.index("--outside")
        allow_outside = int(args[i + 1])
        del args[i:i + 2]

    # A SEAM IS ONE PIXEL WIDE. A DIFFERENCE IS NOT.
    #
    # Two pictures laid out in spaces whose scales differ by a fraction of a per
    # cent land their edges on different sides of the same pixel, and every edge
    # in the frame then differs by one column. That is not a difference anybody
    # can see and it is not what any check here is asking about.
    #
    # Measured, on the lane that compares a converted menu against the menu it
    # was converted from: 2424 runs of width ONE and 72 runs of width
    # SEVENTY-TWO. The 72s are the old interface's mouse cursor, which is the
    # difference the lane is there to identify; the 1s are the boundary between
    # a 4:3 space of 640 units and a window-shaped space of 853, which cannot be
    # made to agree because 1280 divided by 853 is not 1.5.
    #
    # So this drops differing pixels whose horizontal run is shorter than N. It
    # is off by default, because for everything else a one-pixel difference is a
    # difference, and it is not a tolerance on the COUNT - a run of two survives
    # whole, and a thousand of them are still a thousand.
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
    #
    # It used to divide by count here and die of it. That is the wrong end to
    # fail at: this tool is reached for exactly when somebody wants to know
    # whether two frames are the same, and a traceback is not an answer. It cost
    # nothing to find because the traceback names the line, and it would have
    # cost a great deal inside a lane, where a crashing check and a passing one
    # are told apart only by an exit code nobody printed.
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
