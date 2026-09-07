#!/usr/bin/env python3
"""R_SubdividePatchToGrid AND R_StitchPatches, in python, so the patch fixture
can be COMPUTED instead of guessed.

WHY THIS EXISTS. The two-patch fixture in make_test_bsp.py has to produce a LoD
crack exactly ONE vertex deep, because that is the only kind
R_TryStitchingPatch closes - it says so in its own header. Three times now the
shape that decides this was worked out by hand, and three times the hand
arithmetic was wrong in a way no reading caught:

  * the first attempt put the crack three vertices deep (bulge 280);
  * the second "corrected" it to 220 on the argument that the first patch keeps
    THREE vertices along the seam. It keeps TWO. Its column up z is dead
    straight, so the middle row measures an error of zero, the error table
    marks it 999, and the cull at the end of R_SubdividePatchToGrid removes it.
    A row that is perfectly flat is not subdivided - it is DELETED;
  * the third, at 212, produced the right VERTEX COUNTS and still stitched
    nothing, and the reason was invisible to a model that returned only a
    width and a height. See THE THIRD MISTAKE below.

THE THIRD MISTAKE, and the reason this file now carries positions.

R_SubdividePatchToGrid ends with a step called "flip for longest tristrips as
an optimization", whose comment promises "the results should be visually
identical with or without this step". They are. What is NOT identical is the
ORDER the vertices sit in: when the grid comes out taller than it is wide the
engine transposes it AND calls InvertCtrl, which reverses every row.

Patch 1 comes out 9x2 and is left alone. Patch 2 came out 3 wide and 5 high,
was flipped, and its seam edge - the shared column - therefore ran from z=+64
down to z=-64 while patch 1's ran from z=-64 up to z=+64.

R_StitchPatches matches grid1's vertices k and k+2 against grid2's ADJACENT
vertices l and l+1, in that order and no other. Two edges traversed in
opposite directions never match, whatever their vertex counts. Gate c23 said
so out loud - four pairs past the LoD group filter and nought stitches - and
the corner lines it printed are what this file is now checked against.

    patch_subdiv_model.py --check      reproduce the engine's own corner print
    patch_subdiv_model.py --fixture    the seam edges, and whether they stitch
    patch_subdiv_model.py --constants  the numbers here match make_test_bsp.py

THE CHECK IS THE POINT. A model that agrees with the thing it models on a case
nobody tuned it for is worth trusting for the next case; one that has never
been compared is arithmetic with extra steps.
"""

import math
import os
import re
import sys

MAX_GRID_SIZE = 65
R_SUBDIVISIONS = 4.0

# The fixture's own numbers. Duplicated rather than imported, because this file
# has to be readable on its own and make_test_bsp.py is 2400 lines - and then
# checked against it by --constants, because the previous copy of this file had
# PATCH_X at 256 while the fixture had 128 and nothing noticed for two gates.
PATCH_X = 128.0
PATCH_Y_EDGE = 200.0
PATCH_Y_MID = 120.0
PATCH_Z0 = -64.0
PATCH_Z1 = 64.0
PATCH2_X1 = PATCH_X + 128.0
PATCH2_X2 = PATCH_X + 256.0
PATCH2_Y_MID = 160.0
PATCH2_Y_FAR = 204.0

CONSTANTS = ("PATCH_X", "PATCH_Y_EDGE", "PATCH_Y_MID", "PATCH_Z0", "PATCH_Z1",
             "PATCH2_Y_MID", "PATCH2_Y_FAR")


def _lerp(a, b):
    return tuple((a[i] + b[i]) * 0.5 for i in range(3))


def _put_points_on_curve(ctrl, width, height):
    for i in range(width):
        for j in range(1, height, 2):
            prev = _lerp(ctrl[j][i], ctrl[j + 1][i])
            nxt = _lerp(ctrl[j][i], ctrl[j - 1][i])
            ctrl[j][i] = _lerp(prev, nxt)
    for j in range(height):
        for i in range(1, width, 2):
            prev = _lerp(ctrl[j][i], ctrl[j][i + 1])
            nxt = _lerp(ctrl[j][i], ctrl[j][i - 1])
            ctrl[j][i] = _lerp(prev, nxt)


def subdivide(points, width, height, r_sub=R_SUBDIVISIONS, cap=MAX_GRID_SIZE):
    """The grid the engine would build: width, height and every position.

    Positions only - normals, tangents and texture coordinates do not change
    the shape or the order, and the order is what the stitcher reads.
    """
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

    _put_points_on_curve(ctrl, width, height)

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

    # flip for longest tristrips - a transpose AND a reversal of every row.
    # The reversal is the half nobody remembers and the half the stitcher can
    # see. See THE THIRD MISTAKE at the top of this file.
    if height > width:
        new = [[None] * cap for _ in range(cap)]
        for i in range(width):
            for k in range(height):
                new[i][k] = ctrl[k][i]
        ctrl = new
        width, height = height, width
        for i in range(height):
            for j in range(width // 2):
                ctrl[i][j], ctrl[i][width - 1 - j] = \
                    ctrl[i][width - 1 - j], ctrl[i][j]

    verts = [ctrl[j][i] for j in range(height) for i in range(width)]
    return width, height, verts


class Grid(object):
    def __init__(self, name, width, height, verts):
        self.name = name
        self.width = width
        self.height = height
        self.verts = verts

    def corners(self):
        """The four R_StitchAllPatches prints, in the order it prints them."""
        return (self.verts[0],
                self.verts[self.width - 1],
                self.verts[self.width * (self.height - 1)],
                self.verts[self.width * self.height - 1])

    def row(self, last):
        off = (self.height - 1) * self.width if last else 0
        return [self.verts[off + i] for i in range(self.width)]

    def column(self, last):
        off = self.width - 1 if last else 0
        return [self.verts[self.width * j + off] for j in range(self.height)]

    def edges(self):
        return (("row 0", self.row(False)), ("row last", self.row(True)),
                ("column 0", self.column(False)),
                ("column last", self.column(True)))

    def shape(self):
        return "%dx%d" % (self.width, self.height)


def _same(a, b, tol):
    return all(abs(a[i] - b[i]) <= tol for i in range(3))


def would_stitch(grid1, grid2):
    """Every place R_StitchPatches would insert a vertex, as text.

    The same test the C makes, and made in the same order: grid1's vertices k
    and k+2 against grid2's ADJACENT vertices l and l+1, with .1 of slack, and
    grid2's pair refused if it is a degenerate point.
    """
    hits = []
    for e1name, e1 in grid1.edges():
        if len(e1) < 3:
            continue
        for k in range(0, len(e1) - 2, 2):
            for e2name, e2 in grid2.edges():
                for l in range(len(e2) - 1):
                    if not _same(e1[k], e2[l], 0.1):
                        continue
                    if not _same(e1[k + 2], e2[l + 1], 0.1):
                        continue
                    if _same(e2[l], e2[l + 1], 0.01):
                        continue
                    hits.append("%s %s[%d..%d] fills %s %s between %s[%d] "
                                "and [%d] with %s" %
                                (grid1.name, e1name, k, k + 2, grid2.name,
                                 e2name, e2name, l, l + 1, _p(e1[k + 1])))
    return hits


def _p(v):
    return "%.1f %.1f %.1f" % (v[0], v[1], v[2])


def patch1_points():
    rows = []
    for z in (PATCH_Z0, 0.0, PATCH_Z1):
        rows += [(-PATCH_X, PATCH_Y_EDGE, z),
                 (0.0, PATCH_Y_MID, z),
                 (PATCH_X, PATCH_Y_EDGE, z)]
    return rows


def patch2_points():
    """The neighbour, rows bottom to top, columns near to far.

    Column 0 is the seam and is DEAD STRAIGHT, because patch 1's seam is dead
    straight and a shared edge that bows on one side only is a fixture that
    describes two different maps. Column 1 bows towards the camera exactly as
    patch 1's middle column does, and that is what makes this patch subdivide
    along x. Column 2 bows a little in z at the middle row - PATCH2_Y_FAR -
    and that is the whole trick: it measures more than 0.1 so the middle row
    is not culled, and less than r_subdivisions so the row is not split
    either. Three vertices up z where patch 1 has two: a one-vertex crack.
    """
    x0, x1, x2 = PATCH_X, PATCH2_X1, PATCH2_X2
    return [
        (x0, PATCH_Y_EDGE, PATCH_Z0), (x1, PATCH2_Y_MID, PATCH_Z0),
        (x2, PATCH_Y_EDGE, PATCH_Z0),
        (x0, PATCH_Y_EDGE, 0.0), (x1, PATCH2_Y_MID, 0.0),
        (x2, PATCH2_Y_FAR, 0.0),
        (x0, PATCH_Y_EDGE, PATCH_Z1), (x1, PATCH2_Y_MID, PATCH_Z1),
        (x2, PATCH_Y_EDGE, PATCH_Z1),
    ]


def grids(cap=MAX_GRID_SIZE):
    return (Grid("patch1", *subdivide(patch1_points(), 3, 3, cap=cap)),
            Grid("patch2", *subdivide(patch2_points(), 3, 3, cap=cap)))


# What the engine itself printed, gate c23, on the fixture AS IT WAS THEN -
# patch 2 bulging 212 at its far column and nowhere else. Kept verbatim so the
# model is checked against a measurement rather than against a belief.
C23_POINTS = [
    (128.0, 200.0, -64.0), (256.0, 200.0, -64.0), (384.0, 200.0, -64.0),
    (128.0, 200.0, 0.0), (256.0, 200.0, 0.0), (384.0, 212.0, 0.0),
    (128.0, 200.0, 64.0), (256.0, 200.0, 64.0), (384.0, 200.0, 64.0),
]
C23_SAID = [
    ("9x2", "-128.0 200.0 -64.0", "128.0 200.0 -64.0",
     "-128.0 200.0 64.0", "128.0 200.0 64.0"),
    ("5x3", "128.0 200.0 64.0", "128.0 200.0 -64.0",
     "384.0 200.0 64.0", "384.0 200.0 -64.0"),
]


def main(argv):
    if "--check" in argv:
        got = [Grid("patch1", *subdivide(patch1_points(), 3, 3)),
               Grid("patch2", *subdivide(C23_POINTS, 3, 3))]
        bad = 0
        for g, said in zip(got, C23_SAID):
            mine = [g.shape()] + [_p(c) for c in g.corners()]
            print("engine c23 %-7s %s  corners %s | %s | %s | %s"
                  % (g.name, said[0], said[1], said[2], said[3], said[4]))
            print("model      %-7s %s  corners %s | %s | %s | %s"
                  % (g.name, mine[0], mine[1], mine[2], mine[3], mine[4]))
            if mine != list(said):
                bad += 1
        if bad:
            print("THE MODEL DOES NOT AGREE WITH THE ENGINE, so nothing it "
                  "says about any other shape is worth acting on",
                  file=sys.stderr)
            return 1
        print("OK: the model reproduces the engine's own corner print, "
              "the tristrip flip included")
        return 0

    if "--constants" in argv:
        here = os.path.dirname(os.path.abspath(__file__))
        src = open(os.path.join(here, "make_test_bsp.py")).read()
        bad = 0
        for name in CONSTANTS:
            m = re.search(r"^%s\s*=\s*(-?[0-9.]+)" % name, src, re.M)
            if not m:
                print("make_test_bsp.py has no %s" % name, file=sys.stderr)
                bad += 1
                continue
            if float(m.group(1)) != globals()[name]:
                print("%s: fixture %s, model %s"
                      % (name, m.group(1), globals()[name]), file=sys.stderr)
                bad += 1
        if bad:
            print("%d constant(s) differ - the model is describing a shape "
                  "the fixture does not build" % bad, file=sys.stderr)
            return 1
        print("OK: %d constant(s) match make_test_bsp.py" % len(CONSTANTS))
        return 0

    if "--fixture" in argv:
        rc = 0
        for cap in (MAX_GRID_SIZE, 5):
            g1, g2 = grids(cap=cap)
            print("MAX_GRID_SIZE %d" % cap)
            for g in (g1, g2):
                print("  %s %s, corners %s | %s | %s | %s"
                      % ((g.name, g.shape()) +
                         tuple(_p(c) for c in g.corners())))
            for g, other in ((g1, g2), (g2, g1)):
                for name, e in g.edges():
                    if abs(e[0][0] - PATCH_X) > 0.1:
                        continue
                    if any(abs(v[0] - PATCH_X) > 0.1 for v in e):
                        continue
                    print("  %s seam %s: %s"
                          % (g.name, name, ", ".join(_p(v) for v in e)))
                    break
            hits = would_stitch(g1, g2) + would_stitch(g2, g1)
            if hits:
                for h in hits:
                    print("  STITCH: %s" % h)
            else:
                print("  NO STITCH: no edge of one grid has k and k+2 sitting "
                      "on an adjacent pair of the other")
                if cap == MAX_GRID_SIZE:
                    rc = 1
        return rc

    print(__doc__)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
