#!/usr/bin/env python3
"""R_SubdividePatchToGrid, in python, so the patch fixture can be COMPUTED.

WHY THIS EXISTS. The two-patch fixture in make_test_bsp.py has to produce a LoD
crack exactly ONE vertex deep, because that is the only kind
R_TryStitchingPatch closes - it says so in its own header. Twice now the bulge
that decides this was worked out by hand from tr_curve.cpp, and twice the hand
arithmetic was wrong in a way no reading caught:

  * the first attempt put the crack three vertices deep (bulge 280);
  * the second "corrected" it to 220 on the argument that the first patch keeps
    THREE vertices along the seam. It keeps TWO. Its column up z is dead
    straight, so the middle row measures an error of zero, the error table
    marks it 999, and the cull at the end of R_SubdividePatchToGrid removes it.
    A row that is perfectly flat is not subdivided - it is DELETED.

Both times the answer cost a forty-minute gate to find out. This file answers
it in a second, and - the part that matters - it can be checked against what
the engine actually printed rather than believed.

    patch_subdiv_model.py --check     reproduce the engine's own measurement
    patch_subdiv_model.py --window    print the usable range of the bulge
    patch_subdiv_model.py --bulge N   the two shapes at one bulge

THE CHECK IS THE POINT. Gate c21 run 3 printed, from the engine, on the real
fixture at bulge 220:

    df3_patchstitch: 2 patch grid(s), 5..9 wide and 2..5 high

and this model says 9x2 and 5x5 for the same input. A model that agrees with
the thing it models on a case nobody tuned it for is worth trusting for the
next case; one that has never been compared is arithmetic with extra steps.
"""

import math
import sys

MAX_GRID_SIZE = 65
R_SUBDIVISIONS = 4.0

# The fixture's own numbers, kept here rather than imported, because this file
# has to be readable on its own and make_test_bsp.py is 2400 lines.
PATCH_X = 256.0
PATCH_Y_EDGE = 200.0
PATCH_Y_MID = 120.0
PATCH_Z0 = -64.0
PATCH_Z1 = 64.0


def _lerp(a, b):
    return tuple((a[i] + b[i]) * 0.5 for i in range(3))


def subdivide(points, width, height, r_sub=R_SUBDIVISIONS, cap=MAX_GRID_SIZE):
    """Width and height of the grid the engine would build from these control
    points. Positions only - normals, tangents and texture coordinates do not
    change the shape."""
    ctrl = [[None] * cap for _ in range(cap)]
    for i in range(width):
        for j in range(height):
            ctrl[j][i] = points[j * width + i]
    err = [[0.0] * cap for _ in range(2)]

    for d in range(2):
        j = 0
        while j + 2 < width:
            max_len = 0.0
            for i in range(height):
                p0, p1, p2 = ctrl[i][j], ctrl[i][j + 1], ctrl[i][j + 2]
                mid = tuple((p0[l] + p1[l] * 2 + p2[l]) * 0.25 for l in range(3))
                m = tuple(mid[l] - p0[l] for l in range(3))
                dr = tuple(p2[l] - p0[l] for l in range(3))
                n = math.sqrt(sum(x * x for x in dr))
                dr = tuple(x / n for x in dr) if n > 0.0 else (0.0, 0.0, 0.0)
                dd = sum(m[l] * dr[l] for l in range(3))
                m = tuple(m[l] - dr[l] * dd for l in range(3))
                ln = sum(x * x for x in m)
                if ln > max_len:
                    max_len = ln
            max_len = math.sqrt(max_len)

            if max_len < 0.1:
                err[d][j + 1] = 999.0
                j += 2
                continue
            if width + 2 > cap or max_len <= r_sub:
                err[d][j + 1] = 1.0 / max_len
                j += 2
                continue

            err[d][j + 2] = 1.0 / max_len
            width += 2
            for i in range(height):
                prev = _lerp(ctrl[i][j], ctrl[i][j + 1])
                nxt = _lerp(ctrl[i][j + 1], ctrl[i][j + 2])
                mid = _lerp(prev, nxt)
                for k in range(width - 1, j + 3, -1):
                    ctrl[i][k] = ctrl[i][k - 2]
                ctrl[i][j + 1] = prev
                ctrl[i][j + 2] = mid
                ctrl[i][j + 3] = nxt
            # the C loop does j -= 2 and then j += 2: the same j is rechecked

        new = [[None] * cap for _ in range(cap)]
        for i in range(width):
            for k in range(height):
                new[i][k] = ctrl[k][i]
        ctrl = new
        width, height = height, width

    # cull rows and columns that measured zero error
    i = 1
    while i < width - 1:
        if err[0][i] == 999.0:
            for j in range(i + 1, width):
                for k in range(height):
                    ctrl[k][j - 1] = ctrl[k][j]
                err[0][j - 1] = err[0][j]
            width -= 1
        i += 1
    i = 1
    while i < height - 1:
        if err[1][i] == 999.0:
            for j in range(i + 1, height):
                for k in range(width):
                    ctrl[j - 1][k] = ctrl[j][k]
                err[1][j - 1] = err[1][j]
            height -= 1
        i += 1

    # flip for longest tristrips
    if height > width:
        width, height = height, width
    return width, height


def patch1():
    rows = []
    for z in (PATCH_Z0, 0.0, PATCH_Z1):
        rows += [(-PATCH_X, PATCH_Y_EDGE, z),
                 (0.0, PATCH_Y_MID, z),
                 (PATCH_X, PATCH_Y_EDGE, z)]
    return rows


def patch2(bulge):
    x0, x1, x2 = PATCH_X, PATCH_X + 128.0, PATCH_X + 256.0
    return [
        (x0, PATCH_Y_EDGE, PATCH_Z0), (x1, PATCH_Y_EDGE, PATCH_Z0),
        (x2, PATCH_Y_EDGE, PATCH_Z0),
        (x0, PATCH_Y_EDGE, 0.0), (x1, PATCH_Y_EDGE, 0.0), (x2, bulge, 0.0),
        (x0, PATCH_Y_EDGE, PATCH_Z1), (x1, PATCH_Y_EDGE, PATCH_Z1),
        (x2, PATCH_Y_EDGE, PATCH_Z1),
    ]


def shapes(bulge, cap=MAX_GRID_SIZE):
    return (subdivide(patch1(), 3, 3, cap=cap),
            subdivide(patch2(bulge), 3, 3, cap=cap))


def window():
    """Every bulge at which the seam is one vertex deep, to a tenth."""
    good = []
    for step in range(0, 1200):
        b = PATCH_Y_EDGE + step * 0.1
        (w1, h1), (w2, h2) = shapes(b)
        if h2 == h1 + 1:
            good.append(round(b, 1))
    return good


def main(argv):
    if "--check" in argv:
        # what gate c21 run 3 printed, from the engine, at bulge 220
        (w1, h1), (w2, h2) = shapes(220.0)
        want = (9, 2, 5, 5)
        got = (w1, h1, w2, h2)
        print("engine said: 2 patch grid(s), 5..9 wide and 2..5 high")
        print("model  says: %dx%d and %dx%d" % got)
        if got != want:
            print("THE MODEL DOES NOT AGREE WITH THE ENGINE, so nothing it "
                  "says about any other bulge is worth acting on",
                  file=sys.stderr)
            return 1
        print("OK: the model reproduces the engine on the case it was not "
              "tuned for")
        return 0

    if "--window" in argv:
        good = window()
        if not good:
            print("no bulge in 200..320 leaves a one-vertex crack",
                  file=sys.stderr)
            return 1
        print("a one-vertex seam crack for bulge %.1f .. %.1f" %
              (good[0], good[-1]))
        seen = None
        for b in good:
            (w1, h1), (w2, h2) = shapes(b)
            if (w1, h1, w2, h2) != seen:
                print("  from %6.1f : patch1 %dx%d, patch2 %dx%d" %
                      (b, w1, h1, w2, h2))
                seen = (w1, h1, w2, h2)
        return 0

    if "--bulge" in argv:
        b = float(argv[argv.index("--bulge") + 1])
        for cap in (MAX_GRID_SIZE, 5):
            (w1, h1), (w2, h2) = shapes(b, cap=cap)
            print("MAX_GRID_SIZE %2d: patch1 %dx%d, patch2 %dx%d, seam %d "
                  "against %d" % (cap, w1, h1, w2, h2, h1, h2))
        return 0

    print(__doc__)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
