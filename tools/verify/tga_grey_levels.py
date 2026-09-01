#!/usr/bin/env python3
"""Report the distribution of grey levels in a frame.

Written for one question the bench could not ask: is a lit surface CLIPPING?

Every other picture check here asks whether a colour is present and where. That
is the right question for a flat fill and the wrong one for shading, because a
surface whose light has run past the top of the range still contains the colour
it was meant to have - it just contains it everywhere, with the gradient gone.
"the model is white" and "the model is white in the middle and shaded at the
edge" both pass a check for white.

So this counts levels rather than colours. A surface lit by
`ambient + directed * NdotL` and drawn against a white albedo puts the light
value itself on the screen, so the histogram of its greys IS the lighting
calculation, read back. If the top of it is a wall at 255 rather than a tail,
the sum went over one before it was written.

Grey pixels only, and that is the selection: this fixture's interface is
coloured on purpose - the background is blue, the panel is orange - so r==g==b
picks out the white-lit model and nothing else. Pure black is dropped with them
because the fitted frame's margins are black and there are a great many of them.

    tga_grey_levels.py <shot.tga> [--min-pixels N] [--max-clipped N]
                       [--expect LEVEL:MINPIXELS ...] [--any] [--light]

--light reads every pixel as the quantity of LIGHT behind it rather than as the
level on the screen, so an --expect that arithmetic predicted keeps its number
when a tone curve moves where that light lands. See tone.py.

--any histograms whole colours instead of grey levels and prints the commonest
ten. It is for finding out what is in a frame before deciding what to check -
the physical-map lane needed it because the fixture's light grid is RED on
purpose, so a surface lit by it is not grey and none of the above sees it.

With no options it prints and exits zero: it is a measurement first. The options
turn it into a gate once there is a number worth gating on.

--expect is the gate the transparency lane wants: each composite is a level the
arithmetic predicts, so naming the level and a floor for how much of it there
should be says WHICH blend went wrong rather than that the picture moved.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402
from margin import say as say_margin  # noqa: E402


# A level back to the light behind it, tabulated once. See tone.py: a tone curve
# is steep in the darks and flat in the brights, so a HISTOGRAM OF LEVELS is a
# histogram of the curve as much as of the lighting. Every number this tool is
# asked about - the six roughness steps of the physical lane, the three
# composites of the transparency lane - is a quantity of light that arithmetic
# predicted before the frame was taken, and it stays predictable in light.
_LIGHT = None


# Light goes ABOVE 255, and that is not an error to clamp away. The curve is
# flat at the top, so the levels near white cover a wide range of light: 255
# itself comes back as several times full light. The histogram is sized for it.
LIGHT_CEILING = 4096


def light_of(level):
    global _LIGHT
    if _LIGHT is None:
        _LIGHT = [min(LIGHT_CEILING - 1,
                      int(tone.light(v / 255.0) * 255.0 + 0.5)) for v in range(256)]
    return _LIGHT[level]


def read_tga(path):
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 18:
        raise ValueError("%s is too short to be a Targa" % path)
    id_len = data[0]
    bpp = data[16]
    width, height = struct.unpack_from("<HH", data, 12)
    if bpp not in (24, 32):
        raise ValueError("%s is %d bits per pixel, expected 24 or 32" % (path, bpp))
    return width, height, data, 18 + id_len, bpp // 8


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2

    path = argv[1]
    min_pixels = 0
    max_clipped = None
    expect = []
    any_colours = False
    in_light = False

    i = 2
    while i < len(argv):
        if argv[i] == "--min-pixels":
            min_pixels = int(argv[i + 1])
            i += 2
        elif argv[i] == "--max-clipped":
            max_clipped = int(argv[i + 1])
            i += 2
        elif argv[i] == "--light":
            in_light = True
            i += 1
        elif argv[i] == "--any":
            any_colours = True
            i += 1
        elif argv[i] == "--expect":
            level, least = argv[i + 1].split(":")
            expect.append((int(level), int(least)))
            i += 2
        else:
            sys.stderr.write("unknown option %s\n" % argv[i])
            return 2

    width, height, data, off, stride = read_tga(path)

    if any_colours:
        whole = {}
        for p in range(width * height):
            base = off + p * stride
            key = (data[base + 2], data[base + 1], data[base])
            whole[key] = whole.get(key, 0) + 1
        ranked = sorted(whole.items(), key=lambda kv: kv[1], reverse=True)[:10]
        print("%s: %d distinct colour(s)" % (path, len(whole)))
        for (r, g, b), n in ranked:
            if in_light:
                r, g, b = light_of(r), light_of(g), light_of(b)
            print("  rgb(%d, %d, %d) x%d" % (r, g, b, n))
        return 0

    counts = [0] * (LIGHT_CEILING if in_light else 256)
    total = 0
    for p in range(width * height):
        base = off + p * stride
        b = data[base]
        g = data[base + 1]
        r = data[base + 2]
        if r != g or g != b:
            continue
        if r == 0:
            continue
        counts[light_of(r) if in_light else r] += 1
        total += 1

    if total == 0:
        print("%s: no grey pixels at all" % path)
        return 1 if min_pixels else 0

    levels = [v for v in range(len(counts)) if counts[v]]
    clipped = counts[255] if not in_light else sum(counts[255:])
    top = sorted(range(len(counts)), key=lambda v: counts[v], reverse=True)[:8]

    print("%s: %d grey pixel(s), %d distinct level(s), range %d..%d, "
          "%d at 255 (%.1f%%)"
          % (path, total, len(levels), levels[0], levels[-1],
             clipped, 100.0 * clipped / total))
    print("  most common: %s"
          % ", ".join("%d x%d" % (v, counts[v]) for v in top if counts[v]))

    # A WINDOW IN LIGHT MODE, AND IT IS ONE LEVEL WIDE - measured in light, at
    # the brightness being asked about.
    #
    # A screen level is one of 256 values; the light behind it is a continuum.
    # Going out to light and back therefore lands a pixel somewhere inside the
    # band of light that whole level covers, and the tone curve makes that band
    # wider the brighter the pixel is, because the curve is flat up there. It is
    # not a small effect: one level is worth 0.7 of light down at 22 and 13.5 of
    # light up at 220.
    #
    # A fixed window is therefore either useless at the bottom or too tight at
    # the top. Measured on the physical lane, whose six roughness steps are
    # spread across the range: predicted 22, 62, 102, 141, 181, 220 and found
    # 22, 61, 101, 141, 180, 214. Every one of those is inside its own level and
    # the last is six away from its number.
    #
    # So the window is derived rather than chosen: put the wanted light through
    # the pipeline to find which level it lands on, then take the light that the
    # levels either side of it cover. That is the finest this measurement can
    # possibly be, and a defect this check exists to catch is nowhere near it -
    # a blendFunc not applied leaves the backdrop, and a packing read from the
    # wrong channel lands in a different part of the range entirely.
    def window_for(want):
        if not in_light:
            return 0
        level = tone.screen_byte(want / 255.0)
        lo = tone.light(max(0, level - 1) / 255.0) * 255.0
        hi = tone.light(min(255, level + 1) / 255.0) * 255.0
        return max(2.0, 0.5 * (hi - lo))

    rc = 0
    for level, least in expect:
        window = window_for(level)
        lo = max(0, int(level - window))
        hi = min(len(counts) - 1, int(level + window + 0.999))
        found = sum(counts[lo:hi + 1])

        # A LINE PER LEVEL, because each one is its own claim: this call
        # asks about several levels at once and a single number for the call
        # would hide the level that is nearly failing behind the one that is
        # not.
        say_margin("tga_grey_levels/%s/level%d"
                   % (path.rsplit("/", 1)[-1].replace(".tga", ""), level),
                   found, least, None)

        if found < least:
            print("  FAIL: level %d has %d pixel(s), wanted at least %d"
                  % (level, found, least))
            rc = 1
        else:
            print("  ok: level %d, %d pixel(s)" % (level, found))

    if min_pixels:
        say_margin("tga_grey_levels/%s/total"
                   % path.rsplit("/", 1)[-1].replace(".tga", ""),
                   total, min_pixels, None)

    if max_clipped is not None:
        say_margin("tga_grey_levels/%s/clipped"
                   % path.rsplit("/", 1)[-1].replace(".tga", ""),
                   clipped, None, max_clipped)

    if total < min_pixels:
        print("  FAIL: wanted at least %d grey pixel(s)" % min_pixels)
        rc = 1
    if max_clipped is not None and clipped > max_clipped:
        print("  FAIL: %d pixel(s) at 255, wanted at most %d - the lighting sum "
              "is running past the top of the range and the shading is gone "
              "where it does" % (clipped, max_clipped))
        rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv))
