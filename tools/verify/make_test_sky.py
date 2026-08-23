#!/usr/bin/env python3
"""Six sky faces, each one identifiable on sight.

A skybox is six images and a set of conventions about which way up each of them
goes. The conventions are not written down anywhere in the engine; they are
implied by a table of axis swaps in tr_sky.cpp and by whatever the original
artists happened to do. Anyone changing how the sky is sampled - to a cubemap,
say - is changing exactly those conventions, and a flat blue sky cannot tell
them whether they got it right.

So these faces are not flat. Each carries:

  - its own base colour, so which face is on screen is a colour count;
  - a marker square in one corner, in a second colour, so which way the face is
    rotated is a position;
  - a stripe along one edge, so a mirrored face is not mistaken for a rotated
    one - a mirror and a rotation can put the marker in the same corner.

The base colours are far apart in RGB and none of them is a colour the fixture
uses elsewhere. The marker is white and the stripe is black, which no base
colour comes near.

    make_test_sky.py <dir> <basename>     writes <basename>_{rt,bk,lf,ft,up,dn}.tga
    make_test_sky.py --mask <path.tga>    writes one greyscale ramp
    make_test_sky.py --clouds <path.tga>  writes a tiling cloud layer with alpha

The mask is not a sky face. It is the screen-wipe mask the renderer looks for at
textures/common/dissolve, and it lives here because it is the same Targa writer
and because the wipe is what the sky-less half of the fixture needed: without
that file the engine prints "no screen wipe" and the whole dissolve path - which
is where a 5120-wide monitor found a copy sixteen times larger than its
destination - never runs at all.

The suffix order is ParseSkyParms's. Which face you actually see looking in a
given direction is NOT that order: DrawSkyBox indexes the images through
sky_texorder = { 0, 2, 1, 3, 4, 5 }, so the second and third are swapped. Read
off the code and then confirmed by looking at the picture:

    +X -> rt    -X -> lf    +Y -> bk    -Y -> ft    +Z -> up    -Z -> dn

so the fixture's player, who starts at the origin looking along +Y, sees "bk".
Which is the sort of thing this fixture exists to pin down: the first guess here
was that the suffixes lined up with the axes, and the picture said otherwise.
"""

import os
import struct
import sys

SIZE = 64                   # power of two: R_FindImageFile refuses anything else
MARKER = 12                 # side of the corner square
STRIPE = 6                  # thickness of the edge stripe

# suffix, base colour, and the direction you have to look to see it
FACES = [
    ("rt", (204, 0, 0)),      # +X
    ("bk", (0, 153, 0)),      # +Y   <- straight ahead in the fixture
    ("lf", (0, 51, 255)),     # -X
    ("ft", (255, 204, 0)),    # -Y
    ("up", (153, 0, 204)),    # +Z
    ("dn", (0, 204, 204)),    # -Z
]

WHITE = (255, 255, 255)
BLACK = (0, 0, 0)


def face_pixels(base):
    """Base colour, a white square in the top-left, a black stripe down the left.

    Top-left and left are in image space - row 0 is the top row of the picture
    as an artist sees it. Where that lands on screen is the question the bench
    asks; it is not assumed here.
    """
    rows = []
    for y in range(SIZE):
        row = []
        for x in range(SIZE):
            if x < MARKER and y < MARKER:
                row.append(WHITE)
            elif x < STRIPE:
                row.append(BLACK)
            else:
                row.append(base)
        rows.append(row)
    return rows


def write_tga_size(path, rows, width, height):
    """The same Targa, at a size the caller chooses."""
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, width, height,
                         24, 0)

    body = bytearray()
    for y in range(height - 1, -1, -1):
        for r, g, b in rows[y]:
            body += bytes((b, g, r))

    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))


def write_tga(path, rows):
    """Uncompressed 24-bit Targa, bottom-up.

    Targa stores blue, green, red. Getting that backwards produces an image
    that looks plausible and tests the wrong thing, which is why the colours
    above are chosen so that a channel swap is obvious: (204,0,0) read
    backwards is (0,0,204), and the bench asks for both.
    """
    header = struct.pack("<3B2HB4H2B",
                         0,      # no id field
                         0,      # no colour map
                         2,      # uncompressed true colour
                         0, 0, 0,
                         0, 0, SIZE, SIZE,
                         24, 0)  # bits per pixel, descriptor: origin at bottom

    body = bytearray()
    for y in range(SIZE - 1, -1, -1):       # bottom-up
        for r, g, b in rows[y]:
            body += bytes((b, g, r))

    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))


def mask_pixels():
    """A left-to-right ramp: the wipe uses it as an order, not as a picture."""
    return [[(v, v, v) for v in
             (int(x * 255 / (SIZE - 1)) for x in range(SIZE))]
            for _ in range(SIZE)]


# Wider than the renderer used to be willing to keep. 4096 is past the old
# ceiling of 2048, so the same file measures the cap from both sides: before the
# ceiling was lifted the loader halved this to 2048 and said nothing, and
# imagelist is where that shows.
#
# A power of two, because the loader refuses anything else outright - "Refusing
# to load non-power-2-dims" - which is worth knowing before spending an
# afternoon on a texture that never reaches the code being tested.
#
# White, because it is the floor of the room the sky fixture stands in and the
# checks there are about the sky. A texture that changed the picture would be
# testing two things at once.
WIDE_W = 4096
WIDE_H = 64


def wide_pixels():
    return [[(255, 255, 255)] * WIDE_W for _ in range(WIDE_H)]



# The cloud layer, and it is the first thing in this fixture with an alpha
# channel that means anything.
#
# skyParms takes a cloud height, and a sky shader with STAGES draws them on a
# dome above the box - R_BuildCloudData, then the ordinary stage iterator, which
# means any tcMod animates them. That whole path had never executed on this
# bench, because the fixture sky is a box with no stages at all. Jedi Outcast
# ships twenty-three sky shaders and not one of them has a stage, which is
# exactly the complaint: its sky does not move.
#
# WHAT THIS HAS TO SURVIVE, and each answers a way the lane could pass on
# nothing:
#
#   it tiles. The layer scrolls, so a pattern that does not meet itself at the
#   edge shows a seam crossing the sky, and a seam is a moving feature - the
#   movement check would pass on a defect. The period divides the size, by
#   construction rather than by eye;
#
#   it has hard edges. What the lane measures is how many pixels changed
#   between two frames a known time apart, and a soft cloud moving one texel
#   changes every pixel a little and none of them enough;
#
#   it is half transparent. A layer that covers the box completely is
#   indistinguishable from a box painted with clouds, and the marks on the
#   fixture's faces - which is how every other sky check knows which face it is
#   looking at - would disappear underneath it;
#
#   and its colour is its own. Orange is on none of the six faces, so counting
#   that one colour says the LAYER drew rather than that the sky did.
CLOUD_SIZE = 64
CLOUD_RGB = (255, 128, 0)
CLOUD_BANDS = 4         # divides CLOUD_SIZE, so the diagonal meets itself


def cloud_pixels():
    """Diagonal bands, opaque where they fall and clear between them."""
    period = CLOUD_SIZE // CLOUD_BANDS
    rows = []
    for y in range(CLOUD_SIZE):
        row = []
        for x in range(CLOUD_SIZE):
            # (x + y) rather than x, so the bands run diagonally and a scroll in
            # either axis moves them. A vertical band and a vertical scroll
            # produce a picture that does not change at all.
            lit = ((x + y) % period) < (period // 2)
            row.append(CLOUD_RGB + (255,) if lit else (0, 0, 0, 0))
        rows.append(row)
    return rows


def write_tga32(path, rows):
    """Uncompressed 32-bit Targa, bottom-up, blue-green-red-alpha."""
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, CLOUD_SIZE, CLOUD_SIZE,
                         32, 8)      # 8 bits of it are alpha
    body = bytearray()
    for y in range(CLOUD_SIZE - 1, -1, -1):
        for r, g, b, a in rows[y]:
            body += bytes((b, g, r, a))
    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))

def main(argv):
    if len(argv) >= 3 and argv[1] == "--wide":
        path = argv[2]
        os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
        write_tga_size(path, wide_pixels(), WIDE_W, WIDE_H)
        print("%s: %dx%d, past the old 2048 ceiling" % (path, WIDE_W, WIDE_H))
        return 0

    if len(argv) >= 3 and argv[1] == "--clouds":
        path = argv[2]
        os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
        write_tga32(path, cloud_pixels())
        print("%s: %dx%d cloud layer, rgb%s, %d bands"
              % (path, CLOUD_SIZE, CLOUD_SIZE, CLOUD_RGB, CLOUD_BANDS))
        return 0

    if len(argv) >= 3 and argv[1] == "--mask":
        path = argv[2]
        os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
        write_tga(path, mask_pixels())
        print("%s: dissolve mask" % path)
        return 0

    if len(argv) < 3:
        print("usage: %s <dir> <basename> | --mask <path.tga> "
              "| --wide <path.tga> | --clouds <path.tga>" % argv[0],
              file=sys.stderr)
        return 2

    directory, base = argv[1], argv[2]
    os.makedirs(directory, exist_ok=True)

    for suffix, colour in FACES:
        path = os.path.join(directory, "%s_%s.tga" % (base, suffix))
        write_tga(path, face_pixels(colour))
        print("%s: rgb%s" % (path, colour))

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
