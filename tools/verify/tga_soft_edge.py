#!/usr/bin/env python3
"""Is the screen wipe's boundary a ramp, or a step?"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402
from margin import say as say_margin  # noqa: E402


# --light-ui: THE RAMP IS LINEAR IN LIGHT AND NOT IN LEVELS.
_LIGHT = None


def light_of(level):
    global _LIGHT
    if _LIGHT is None:
        _LIGHT = [tone.light(v / 255.0, tonemap=0) * 255.0 for v in range(256)]
    return _LIGHT[level]


# How many pixels of no change a run may carry before it is two runs. The wipe's
# band is a tenth of the screen and the two things it blends differ by most of
# the range, so its own flat stretches are a pixel or two; anything longer than
# this is scenery, and bridging it joins ramps that have nothing to do with each
# other.
MAX_FLAT = 4


def longest_monotonic_run(path, in_light=False):
    with open(path, "rb") as handle:
        data = handle.read()

    idlen, cmaptype, imgtype = data[0], data[1], data[2]
    width, height = struct.unpack_from("<HH", data, 12)
    depth, descriptor = data[16], data[17]

    if cmaptype != 0 or imgtype != 2 or depth not in (24, 32):
        raise SystemExit(f"{path}: not an uncompressed true-colour targa")

    stride = depth // 8
    start = 18 + idlen
    top_down = bool(descriptor & 0x20)

    # EVERY ROW, AND THE BEST OF THEM.
    best_overall = 0
    for scan in range(height):
        row = scan if top_down else height - 1 - scan
        base = start + row * width * stride

        if in_light:
            row_values = [ light_of(data[base + col * stride + 0])
                         + light_of(data[base + col * stride + 1])
                         + light_of(data[base + col * stride + 2])
                         for col in range(width) ]
        else:
            row_values = [ data[base + col * stride + 0]
                         + data[base + col * stride + 1]
                         + data[base + col * stride + 2] for col in range(width) ]

        run_here = _longest_in_row(row_values)
        if run_here > best_overall:
            best_overall = run_here

    return best_overall


def _longest_in_row(row_values):
    best = 0
    run = 1
    flat = 0
    direction = 0

    for i in range(1, len(row_values)):
        delta = row_values[i] - row_values[i - 1]

        if delta == 0:
            # A short flat stretch extends a ramp rather than breaking one: the
            # ramp is quantised to bytes, so a gentle one repeats values as it
            # goes. A long one is a wall, a floor or a sky, and joining two
            # unrelated ramps across it is how a flat frame measures as a ramp.
            flat += 1
            if flat > MAX_FLAT:
                run = 1
                direction = 0
            else:
                run += 1
            continue

        flat = 0
        step = 1 if delta > 0 else -1
        if step == direction:
            run += 1
        else:
            direction = step
            run = 2

        if run > best:
            best = run

    return best


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)


    args = [a for a in sys.argv[1:] if a != "--light-ui"]
    in_light = "--light-ui" in sys.argv

    want = int(args[0])
    best = 0
    best_path = None

    for path in args[1:]:
        try:
            run = longest_monotonic_run(path, in_light)
        except FileNotFoundError:
            continue
        print(f"{path}: longest one-way run is {run} pixel(s)")
        # best_path marks "a frame was read", so it is set on the first readable
        # one rather than on the first improvement. A frame measuring zero used
        # to leave it unset and report the file as missing, which sent the reader
        # looking for a screenshot that was sitting right there.
        if best_path is None or run > best:
            best, best_path = run, path

    if best_path is None:
        print("none of those frames exist")
        return 1

    say_margin("tga_soft_edge/%s/run"
               % best_path.rsplit("/", 1)[-1].replace(".tga", ""),
               best, want, None)

    if best < want:
        print(f"the longest one-way run in those frames is {best} pixel(s), "
              f"wanted at least {want}")
        print("  A boundary that is one pixel wide has no run: every pixel either")
        print("  side of it is one screen or the other. That is what an alpha test")
        print("  produces, and what the alpha ramp replaced.")
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
