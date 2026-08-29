#!/usr/bin/env python3
"""An effect that appears, fades and ends, measured across a run of frames.

Some effects are half a second long and this bench renders about ten frames a
second, so "photograph it while it is up" is a coin toss dressed as a check. The
usual answer - slow the clock down with timescale - buys frames but does not
tell you WHERE the effect will be, because the client sees the state that
triggers it several hundred milliseconds of game time after the server sets it,
and that lag is multiplied by the same timescale. Three rounds of guessing wait
counts against that produced three lanes that photographed the wrong moment and
reported "nothing was drawn".

So this stops guessing. Give it a base frame with the effect absent, a series of
frames spanning more than the effect's lifetime, and the box it happens in, and
it asserts the SHAPE rather than any one moment:

  - at least --min-frames of them differ from the base by more than --floor,
    measured as the mean absolute luminance difference per pixel inside the
    box, and they are consecutive - an effect is a thing that lasts, not a
    single frame of noise;
  - from the first such frame onward the counts never rise - it FADES. This is
    the assertion that catches a ramp written backwards, which is what the
    retail personal shield had: it brightened over its half second and was
    switched off at full strength;
  - the last frame is back under the floor - it ends.

    tga_fade_sequence.py <base.tga> <box> <frame.tga> [frame.tga ...]
        [--floor N] [--min-frames N] [--drew-only] [--light|--light-ui]

--drew-only keeps the first clause and drops the other two. It is for an effect
whose shape this bench cannot honestly assert - the retail personal shield needs
a material that is not here, and the default one the engine substitutes darkens
the model instead of adding light, so its mean difference GROWS as the effect
fades. Measuring that would be measuring the substitute.

The box is fractions of the frame, x0,y0,x1,y1, 0,0 top left, and only pixels
inside it are counted - a head-up display that redraws a number every frame is
not the effect being measured.

Every count is printed whether the run passes or not. The numbers are usually
worth more than the verdict.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tone  # noqa: E402


# --light: THE FADE IS IN THE LIGHT, NOT IN THE LEVELS. An alpha going down is a
# quantity of light going down, and how many levels that is worth depends
# entirely on how bright the thing behind it is - a tone curve is steep in the
# darks and flat in the brights. The shield lane's ramp - 0.79, 0.77, 0.74, 0.70
# - was measured before there was a curve, and read as levels afterwards it came
# back as no effect at all.
# Two tables: --light for something IN the world, --light-ui for something drawn
# over it. The shield's shell is world geometry; a line of script text is not.
_LIGHT = {}


def light_of(level, curve):
    table = _LIGHT.get(curve)
    if table is None:
        table = [tone.light(v / 255.0, tonemap=curve) * 255.0 for v in range(256)]
        _LIGHT[curve] = table
    return table[level]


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
    return width, height, data, 18 + id_len, bpp // 8, bool(descriptor & 0x20)


def delta_inside(base, other, box, in_light=None):
    """Mean absolute luminance difference per pixel inside the box.

    A COUNT of changed pixels was the first instrument here and it was the
    wrong one. What fades is how far each pixel has moved, not how many have
    moved at all: measured on the personal shield, the count sat between 7620
    and 7132 across the whole half second - flat to within noise, and rising
    between some neighbouring frames - while the mean ran 0.79, 0.77, 0.74,
    0.70, 0.65, 0.60, 0.45, which is the ramp itself. A silhouette either
    differs from the background or it does not; a threshold cannot see an alpha
    going down.
    """
    bw, bh, bdata, boff, bstride, btop = base
    ow, oh, odata, ooff, ostride, otop = other

    if (bw, bh) != (ow, oh):
        raise ValueError("frames are different sizes: %dx%d and %dx%d"
                         % (bw, bh, ow, oh))

    x0 = int(box[0] * (bw - 1))
    x1 = int(box[2] * (bw - 1))
    y0 = int(box[1] * (bh - 1))
    y1 = int(box[3] * (bh - 1))

    total = 0.0
    pixels = 0
    for row in range(bh):
        y = row if btop else (bh - 1 - row)
        if y < y0 or y > y1:
            continue
        brow = boff + row * bw * bstride
        orow = ooff + row * ow * ostride
        for x in range(x0, x1 + 1):
            i = brow + x * bstride
            j = orow + x * ostride
            # Targa stores blue, green, red.
            if in_light is not None:
                bl = ( 0.299 * light_of(bdata[i + 2], in_light)
                       + 0.587 * light_of(bdata[i + 1], in_light)
                       + 0.114 * light_of(bdata[i], in_light) )
                ol = ( 0.299 * light_of(odata[j + 2], in_light)
                       + 0.587 * light_of(odata[j + 1], in_light)
                       + 0.114 * light_of(odata[j], in_light) )
            else:
                bl = 0.299 * bdata[i + 2] + 0.587 * bdata[i + 1] + 0.114 * bdata[i]
                ol = 0.299 * odata[j + 2] + 0.587 * odata[j + 1] + 0.114 * odata[j]
            total += abs(bl - ol)
            pixels += 1

    return total / max(pixels, 1)


def write_tga(path, width, height, rows):
    """A 24-bit bottom-up Targa whose every pixel in a row is one grey."""
    body = bytearray()
    for row in range(height):
        y = height - 1 - row
        v = rows(y)
        body += bytes((v, v, v)) * width
    header = bytes((0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0))
    header += struct.pack("<HH", width, height) + bytes((24, 0))
    with open(path, "wb") as f:
        f.write(header + bytes(body))


def selftest():
    """The three shapes this tool exists to tell apart.

    Written down here rather than trusted to a lane, because the lane can only
    ever show one of them: the one the code currently produces. The ramp that
    ran backwards - the defect this was built for - looked exactly like a
    working effect in every frame taken on its own.
    """
    import tempfile

    failures = []

    def check(condition, what):
        print(("ok   " if condition else "FAIL ") + what)
        if not condition:
            failures.append(what)

    with tempfile.TemporaryDirectory() as tmp:
        base = os.path.join(tmp, "base.tga")
        write_tga(base, 8, 8, lambda y: 100)

        def frame(name, value):
            path = os.path.join(tmp, name + ".tga")
            write_tga(path, 8, 8, lambda y: 100 + value)
            return path

        box = "0.0,0.0,1.0,1.0"

        fading = [frame("f%d" % i, v) for i, v in enumerate([0, 9, 7, 5, 3, 0])]
        growing = [frame("g%d" % i, v) for i, v in enumerate([0, 3, 5, 7, 9, 0])]
        blinking = [frame("b%d" % i, v) for i, v in enumerate([0, 9, 0, 7, 5, 0])]
        endless = [frame("e%d" % i, v) for i, v in enumerate([0, 9, 7, 5, 3, 3])]

        check(main(["x", base, box] + fading) == 0,
              "an effect that appears, fades and ends passes")
        check(main(["x", base, box] + growing) != 0,
              "an effect that grows over its life fails")
        check(main(["x", base, box] + blinking) != 0,
              "an effect with a gap in the middle fails")
        check(main(["x", base, box] + endless) != 0,
              "an effect that never ends fails")
        check(main(["x", base, box] + growing + ["--drew-only"]) == 0,
              "--drew-only asks only whether it drew")
        check(main(["x", base, box, base, base, base]) != 0,
              "frames identical to the base fail: nothing drew")

    if failures:
        print("%d selftest failure(s)" % len(failures), file=sys.stderr)
        return 1
    return 0


def main(argv):
    if len(argv) == 2 and argv[1] == "--selftest":
        return selftest()

    args = list(argv[1:])

    floor = 0.2
    min_frames = 3
    drew_only = False
    in_light = None
    if "--light" in argv:
        in_light = tone.DEFAULT_TONEMAP
    elif "--light-ui" in argv:
        in_light = 0

    def take(name, default, kind):
        if name in args:
            i = args.index(name)
            value = kind(args[i + 1])
            del args[i:i + 2]
            return value
        return default

    floor = take("--floor", floor, float)
    min_frames = take("--min-frames", min_frames, int)
    if "--drew-only" in args:
        args.remove("--drew-only")
        drew_only = True

    for flag in ("--light", "--light-ui"):
        if flag in args:
            args.remove(flag)

    if len(args) < 3:
        print("usage: %s <base.tga> <x0,y0,x1,y1> <frame.tga> [...]" % argv[0],
              file=sys.stderr)
        return 2

    base_path = args[0]
    box = tuple(float(v) for v in args[1].split(","))
    frames = args[2:]

    base = read_tga(base_path)
    counts = []
    for path in frames:
        counts.append(delta_inside(base, read_tga(path), box, in_light))

    print("%s: %s" % (os.path.basename(base_path),
                      ", ".join("%s %.2f" % (os.path.basename(p), c)
                                for p, c in zip(frames, counts))))

    failures = []

    above = [i for i, c in enumerate(counts) if c > floor]

    if len(above) < min_frames:
        failures.append("the effect is in %d frame(s) of %d, wanted at least %d "
                        "above %.2f - it did not draw, or it did not last"
                        % (len(above), len(counts), min_frames, floor))
    elif drew_only:
        pass
    elif above != list(range(above[0], above[-1] + 1)):
        failures.append("the effect comes and goes: frames %s are above the "
                        "floor and the ones between them are not"
                        % ",".join(str(i) for i in above))
    else:
        run = counts[above[0]:above[-1] + 1]
        for i in range(1, len(run)):
            if run[i] > run[i - 1]:
                failures.append("the effect grew between frame %d and frame %d "
                                "(%.2f then %.2f): it is not fading out, it is "
                                "fading IN and then stopping"
                                % (above[0] + i - 1, above[0] + i,
                                   run[i - 1], run[i]))
                break

    if not drew_only and counts[-1] > floor:
        failures.append("the last frame is still at %.2f: the effect did not end"
                        % counts[-1])

    for f in failures:
        print(f, file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
