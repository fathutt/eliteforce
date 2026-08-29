#!/usr/bin/env python3
"""Write the two textures a physically-based material needs, so that one exists.

This bench ran the physically-based renderer for weeks without ever drawing a
single physically-based DRAW. The lane was there, the pipeline was built, the
shader compiled - and none of it mattered, because no material in the fixture
named a normal map. A shader permutation is generated from what a material asks
for, so the permutation that reads the normal map, the physical map and the
lighting environment was never generated, and the code path that binds them for
it was never taken.

What that hid: the DrawItem path in tr_backend.cpp bound descriptor sets zero to
four and never pushed set five, which is the set those three textures live in.
Any Ghoul2 mesh with a normal map ran a pipeline that statically uses set five
against nothing. On lavapipe that is a segmentation fault in a rasteriser worker
thread; on hardware it is whatever the driver does with an unbound set. It took
a retail model with real maps to produce the first such draw, and this file is
what makes the bench able to produce one on its own.

    make_test_material.py <directory>
    make_test_material.py --check

Two files, both 64 by 64, both flat:

  jkx_flat_n.tga    a normal map that says "straight out" everywhere - 128, 128,
                    255, which unpacks to ( 0, 0, 1 ). Flat on purpose: a normal
                    map with a pattern in it would change the shading, and the
                    question this fixture asks is not what the shading is, it is
                    whether the draw happens at all. A pattern belongs in a lane
                    about tangents, and that lane wants a model with more than
                    one triangle facing more than one way.

  jkx_flat_rmo.tga  roughness, metalness and occlusion in red, green and blue.
                    Mid roughness, no metal, no occlusion - 128, 0, 255. Not all
                    zero and not all 255, so a channel read in the wrong order
                    produces a different picture rather than the same one.

Targa stores blue, green, red, and getting that backwards here would swap
roughness with occlusion silently, which is why the two values differ.
"""

import os
import struct
import sys

SIZE = 64

# ( 0, 0, 1 ) packed the way a normal map packs it: n * 0.5 + 0.5, times 255.
FLAT_NORMAL = (128, 128, 255)

# Roughness in red, metalness in green, occlusion in blue. See the docstring for
# why none of the three is equal to another.
FLAT_RMO = (128, 0, 255)

# The albedo a generated normal map is generated FROM.
#
# 128 by 128 rather than 64: the generator refuses anything smaller than 64 on
# both sides, and a texture that sits exactly on a limit is a check that passes
# for the wrong reason the day the limit moves by one.
#
# Its pattern is the whole point. A normal map computed from an albedo is
# computed from the albedo's BRIGHTNESS SLOPE, so a flat colour produces a flat
# normal and a frame that cannot tell the feature from a missing one - which is
# the trap this fixture has fallen into twice before, with the flat normal map
# above and with the menu model's constant colour. So: a grid of hard-edged
# squares, which has a slope at every edge and none inside them.
BUMPY_SIZE = 128
BUMPY_CELL = 16


def write_tga(path, colour):
    """Uncompressed 24-bit Targa, bottom-up, one flat colour."""
    header = struct.pack("<3B2HB4H2B",
                         0,         # no id field
                         0,         # no colour map
                         2,         # uncompressed true colour
                         0, 0, 0,   # colour map spec
                         0, 0, SIZE, SIZE,
                         24,        # bits per pixel
                         0)         # descriptor: bottom-up

    r, g, b = colour
    body = bytes((b, g, r)) * (SIZE * SIZE)

    with open(path, "wb") as f:
        f.write(header)
        f.write(body)


def write_bumpy_tga(path):
    """A checkerboard of hard-edged cells, 24-bit, bottom-up.

    Greys rather than colours: what is being fed to the normal generator is
    luminance, and a pattern in one channel only would make the result depend
    on how the generator weights them - a thing this fixture has no opinion
    about and should not accidentally assert.
    """
    body = bytearray()
    for y in range(BUMPY_SIZE):
        for x in range(BUMPY_SIZE):
            cell = ((x // BUMPY_CELL) + (y // BUMPY_CELL)) & 1
            v = 200 if cell else 60
            body += bytes((v, v, v))

    header = bytes((0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0))
    header += struct.pack("<HH", BUMPY_SIZE, BUMPY_SIZE) + bytes((24, 0))

    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))


def write_half_tga(path, colour):
    """The same Targa, half black and half one colour, split down the middle.

    A texture with an EDGE in it, which the flat ones above deliberately are
    not. tcMod moves texture coordinates, and moving them across a flat texture
    changes nothing at all - so a fixture made of flat textures cannot see a
    single one of the six tcMod kinds, whatever it does with them.

    Half and half rather than a checkerboard, because the check is a count: how
    many pixels of the colour are on the square. A checkerboard of that colour
    keeps roughly half of them wherever it is scrolled to; one edge moves the
    count in proportion to how far the coordinates moved, which is a number
    rather than a coincidence.

    The u coordinate is what splits, so a scroll along u is the one that changes
    it most and a scroll along v changes it not at all. That is a property worth
    having: it means the lane can tell the two apart.
    """
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, SIZE, SIZE,
                         24, 0)

    r, g, b = colour
    row = bytes((0, 0, 0)) * (SIZE // 2) + bytes((b, g, r)) * (SIZE - SIZE // 2)

    with open(path, "wb") as f:
        f.write(header)
        f.write(row * SIZE)


def write_corner_tga(path, colour):
    """One quarter of the texture coloured, in a corner, off centre.

    For the ROTATING square, and it replaces a diagonal split that replaced a
    straight one. Both of those were wrong for the same reason and it took two
    runs and a red CI to see it: rotation is about the middle of the texture, and
    any region bounded by a line THROUGH the middle covers about half the square
    at every angle. Its pixel count barely moves - measured, a spread of eight
    and thirteen locally and two under load, below its own gate.

    A corner block is off centre, so rotation swings it around and what moves is
    not how much colour there is but WHERE it is. That is what the lane measures
    for this one, and the centroid of a block orbiting the middle moves a great
    deal for a rotation a count would hardly notice.
    """
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, SIZE, SIZE,
                         24, 0)

    r, g, b = colour
    body = bytearray()
    for v in range(SIZE):
        for u in range(SIZE):
            if u >= SIZE // 2 and v >= SIZE // 2:
                body += bytes((b, g, r))
            else:
                body += bytes((0, 0, 0))

    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))


def write_centre_block_tga(path, colour):
    """A block in the MIDDLE, touching no edge. For the stretching square.

    tcMod stretch is a uniform scale about the middle of the texture, and two
    different textures were tried against it before this one, both of which
    could not see it at all:

      - the half-and-half split. Its edge sits exactly on the fixed point of the
        transform, so the split does not move whatever the scale is. Measured
        with the clock fixed and the phase deterministic: 1512, 1512, 1512 -
        the REFERENCE square's own count, three times, while the stretch value
        at those three moments was 1.01, 0.54 and 1.02.

      - the corner block the rotating square uses. It touches two edges, and the
        sampler clamps: as the scale shrinks the block on screen, clamping
        extends the edge colour by exactly as much, and the count comes back
        729, 729, 732 at every phase.

    A block that touches no edge has neither problem. Its on-screen area scales
    with the square of the stretch, and nothing at the border is standing in for
    what the scale takes away. A quarter of the texture, centred: at a stretch
    of 1 it covers a quarter of the square, at 0.5 it covers all of it, at 1.5
    about a ninth.
    """
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, SIZE, SIZE,
                         24, 0)

    lo = SIZE // 4
    hi = SIZE - SIZE // 4

    r, g, b = colour
    body = bytearray()
    for v in range(SIZE):
        for u in range(SIZE):
            if lo <= u < hi and lo <= v < hi:
                body += bytes((b, g, r))
            else:
                body += bytes((0, 0, 0))

    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))


def write_diagonal_tga(path, colour):
    """The same Targa, split on the DIAGONAL rather than down the middle.

    For the rotating square, and the reason is that a straight split is nearly
    invariant under rotation: turn a half-and-half texture about its centre and
    about half of it is still coloured, so the count barely moves - measured, a
    spread of two pixels against a control of zero, which is a signal but a thin
    one. A diagonal edge sweeps a corner of the square in and out as it turns and
    moves the count by an order of magnitude more.
    """
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, SIZE, SIZE,
                         24, 0)

    r, g, b = colour
    body = bytearray()
    for v in range(SIZE):
        for u in range(SIZE):
            if u + v > SIZE:
                body += bytes((b, g, r))
            else:
                body += bytes((0, 0, 0))

    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))


# The colours the texture-coordinate lane paints its squares in. One per
# material, all different from each other and from everything else this fixture
# draws, so a count of one colour is a count of one square and needs no mask.
#
# NONE of them is red-dominant, and that is not taste. The seam check three
# hundred lines further on in smoke_headless.sh reads the red-dominant pixels of
# the frame - the fixture's light grid is red on purpose - so a red square
# standing in the same picture is measured as part of the model and reported as
# a shading step across a seam. It was, on the first run of this lane.
TC_COLOURS = (
    ("ref", (0, 255, 128)),
    ("scroll", (0, 128, 255)),
    ("rotate", (128, 0, 255)),
    ("stretch", (0, 200, 100)),
    ("scale", (100, 0, 200)),
)


# The physical values the packing lane paints into its textures.
#
# A DIFFERENT roughness in every packing, and that is the stronger form of the
# check rather than a weaker one. Six packings carrying the same value and a
# seventh carrying another was the first design; six carrying six different
# values needs no separate control at all, because six exact numbers cannot come
# out right by accident and a renderer that ignored the texture would collapse
# them all onto one.
#
# The bytes below are the file contents. What lands on the screen is
# mix( 0.01, 1.0, v/255 ) * 255, because that is what the shader does with
# roughness, and the expected levels are worked out from it in
# smoke_headless.sh.
#
# Metalness zero and occlusion one everywhere: they are not what this lane
# measures, and a value that darkened every square equally would measure
# nothing.
PHYS_METAL = 0
PHYS_OCCL = 255
PHYS_SPEC = 128

# name -> the byte in each of the four file channels, in R G B A order.
# Read this against textureMapTypes[] in vk_local.h: that table is the image
# view swizzle which turns the file back into occlusion, roughness, metalness
# and specular, and this is the same permutation written forwards.
PHYS_PACKINGS = {
    "rmo":  (20, PHYS_METAL, PHYS_OCCL, 255),
    "rmos": (60, PHYS_METAL, PHYS_OCCL, PHYS_SPEC),
    "moxr": (PHYS_METAL, PHYS_OCCL, 0, 100),
    "mosr": (PHYS_METAL, PHYS_OCCL, PHYS_SPEC, 140),
    "orm":  (PHYS_OCCL, 180, PHYS_METAL, 255),
    "orms": (PHYS_OCCL, 220, PHYS_METAL, PHYS_SPEC),
}


def write_rgba_tga(path, rgba):
    """Uncompressed 32-bit Targa, bottom-up, one flat colour with alpha.

    Thirty-two bits because half the physical packings carry a base specular in
    the alpha channel, and a 24-bit file has no alpha for the image view to
    swizzle out of.
    """
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, SIZE, SIZE,
                         32,        # bits per pixel
                         8)         # descriptor: eight alpha bits, bottom-up

    r, g, b, a = rgba
    body = bytes((b, g, r, a)) * (SIZE * SIZE)

    with open(path, "wb") as f:
        f.write(header)
        f.write(body)


def build_phys(directory):
    os.makedirs(directory, exist_ok=True)
    written = []
    for name, rgba in PHYS_PACKINGS.items():
        path = os.path.join(directory, "jkx_phys_%s.tga" % name)
        write_rgba_tga(path, rgba)
        written.append(path)
    return written


def write_striped_tga(path, colour, stripes=16):
    """Bands across the texture, for a surface that something else distorts.

    A featureless floor cannot show refraction: bending the sample of a flat
    colour lands on the same flat colour, and the picture is identical whether
    the bend happened or not. That is the fixture-shares-the-defect trap in its
    purest form, and it is why this exists - the water lane needs a bottom with
    an EDGE in it, so that moving where a pixel is sampled from moves what is
    sampled.

    Bands rather than a checkerboard, and across rather than along: the pool is
    seen nearly edge-on, so bands running across the view stay many pixels wide
    on screen where a checkerboard would alias into mush at the far end.

    Three white bands to one dark, and the white one is pure white, because this
    floor still has to satisfy the check every lane shares - that most of the
    frame below the horizon is floor, which is how a culled floor is caught. An
    even split of two greys passes every water check in this file and fails that
    one, which is the correct outcome and cost a run to see.
    """
    size = 64
    rows = []
    for y in range(size):
        band = (y * stripes) // size
        c = (16, 16, 16) if (band % 4 == 0) else colour
        rows.append(bytes([c[2], c[1], c[0]]) * size)

    with open(path, "wb") as f:
        f.write(bytes([0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0]))
        f.write(struct.pack("<HH", size, size))
        f.write(bytes([24, 0]))
        for row in rows:
            f.write(row)


def build_pool(directory):
    os.makedirs(directory, exist_ok=True)
    path = os.path.join(directory, "jkx_pool_floor.tga")
    write_striped_tga(path, (255, 255, 255))
    return [path]


# A BASELINE JPEG, WRITTEN BY HAND, BECAUSE THIS BENCH HAD NEVER DECODED ONE.
#
# build_rain names its file rain.jpg and writes a Targa into it, and that is not
# a cheat - R_LoadImage tries the named extension first and then every other
# loader on the extensionless name, so the engine finds it. The consequence went
# unnoticed until libjpeg came up for replacement: NOTHING IN THIS FIXTURE HAS
# EVER RUN THE JPEG DECODER. A library about to be swapped had no check over it
# at all.
#
# Hand-written rather than embedded as a blob for the reason everything else here
# is generated: a blob is a picture nobody can read, and the day its colours need
# to change somebody has to find an encoder. This one is short because the images
# it has to make are: every 8x8 block is ONE colour, so every block is its DC
# coefficient and nothing else, and the whole entropy-coded segment is a DC
# difference plus an end-of-block per block per component.
#
# Two more simplifications, both deliberate and both legal:
#
#   * The quantisation table is all ones. Standard tables would round the
#     coefficients and put the decoded colour a few counts away from the one
#     asked for; at one there is no quantisation loss, and what comes back
#     differs from the input only by the rounding in the colour conversion.
#     That is one count, which is what makes a colour check possible.
#   * No chroma subsampling - all three components at 1x1. Subsampling averages
#     colour across two blocks, which is exactly what a banded picture must not
#     have done to it.
#
# The Huffman tables are the standard ones from Annex K of the specification, and
# the codes are DERIVED from them here rather than written out, because they have
# to be emitted into the file as BITS and HUFFVAL anyway - one source, so the
# table in the file and the table used to encode cannot drift.

JPEG_DC_BITS = (0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0)
JPEG_DC_VALS = tuple(range(12))
JPEG_AC_BITS = (0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d)
JPEG_AC_VALS = (
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06,
    0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08,
    0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72,
    0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45,
    0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75,
    0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3,
    0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6,
    0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9,
    0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4,
    0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa)


def jpeg_codes(bits, vals):
    """BITS and HUFFVAL into {symbol: (code, length)}, canonically."""
    out = {}
    code = 0
    k = 0
    for length in range(1, 17):
        for _ in range(bits[length - 1]):
            out[vals[k]] = (code, length)
            k += 1
            code += 1
        code <<= 1
    return out


class JpegBits(object):
    """The entropy-coded segment, with byte stuffing.

    A 0xFF byte inside the scan is followed by a 0x00, because 0xFF starts a
    marker everywhere else in the file and a decoder that met one here would
    stop reading the picture.
    """

    def __init__(self):
        self.buf = bytearray()
        self.acc = 0
        self.n = 0

    def put(self, code, length):
        for i in range(length - 1, -1, -1):
            self.acc = (self.acc << 1) | ((code >> i) & 1)
            self.n += 1
            if self.n == 8:
                self.buf.append(self.acc)
                if self.acc == 0xFF:
                    self.buf.append(0)
                self.acc = 0
                self.n = 0

    def flush(self):
        # Padded with ones, which is what the specification asks for: a run of
        # zeroes could be read as the start of another code.
        while self.n:
            self.put(1, 1)


def jpeg_magnitude(value):
    """A coefficient difference as (amplitude bits, category), per Annex F."""
    if value == 0:
        return 0, 0
    size = abs(value).bit_length()
    return (value if value > 0 else value + (1 << size) - 1), size


def write_block_jpeg(path, size, colour_at):
    """A baseline JPEG whose every 8x8 block is one colour.

    colour_at(x, y) is asked once per block, at its top left corner, and must
    return the same colour for every pixel of that block - the encoder writes
    only the DC coefficient, so anything else in the block would be discarded
    silently rather than badly.
    """
    if size % 8:
        raise ValueError("a JPEG written a block at a time needs a multiple of 8")

    dc = jpeg_codes(JPEG_DC_BITS, JPEG_DC_VALS)
    ac = jpeg_codes(JPEG_AC_BITS, JPEG_AC_VALS)
    eob = ac[0x00]

    out = bytearray()
    out += b"\xFF\xD8"                                          # SOI
    out += b"\xFF\xDB" + struct.pack(">H", 67) + b"\x00" + bytes([1] * 64)
    out += (b"\xFF\xC0" + struct.pack(">H", 8 + 3 * 3) + b"\x08"
            + struct.pack(">HH", size, size) + b"\x03")
    for component in (1, 2, 3):
        out += bytes([component, 0x11, 0])                      # 1x1, table 0
    for table_class, bits, vals in ((0x00, JPEG_DC_BITS, JPEG_DC_VALS),
                                    (0x10, JPEG_AC_BITS, JPEG_AC_VALS)):
        out += (b"\xFF\xC4" + struct.pack(">H", 2 + 1 + 16 + len(vals))
                + bytes([table_class]) + bytes(bits) + bytes(vals))
    out += b"\xFF\xDA" + struct.pack(">H", 6 + 2 * 3) + b"\x03"
    for component in (1, 2, 3):
        out += bytes([component, 0x00])
    out += bytes([0, 63, 0])

    bits = JpegBits()
    previous = [0, 0, 0]

    for by in range(0, size, 8):
        for bx in range(0, size, 8):
            r, g, b = colour_at(bx, by)

            # JFIF's conversion, and the numbers are the specification's rather
            # than a rounded version of them: the decoder inverts these, and a
            # colour check downstream is only as tight as the pair agree.
            y = 0.299 * r + 0.587 * g + 0.114 * b
            cb = -0.168736 * r - 0.331264 * g + 0.5 * b + 128.0
            cr = 0.5 * r - 0.418688 * g - 0.081312 * b + 128.0

            for i, value in enumerate((y, cb, cr)):
                # A uniform block level-shifted by 128 has DC = 8 * level and
                # every other coefficient zero. Quantisation is by one, so this
                # is the coefficient the decoder will read back.
                coefficient = int(round((value - 128.0) * 8.0))
                diff = coefficient - previous[i]
                previous[i] = coefficient

                amplitude, category = jpeg_magnitude(diff)
                code, length = dc[category]
                bits.put(code, length)
                if category:
                    bits.put(amplitude, category)
                bits.put(eob[0], eob[1])

    bits.flush()
    out += bits.buf
    out += b"\xFF\xD9"                                          # EOI

    with open(path, "wb") as f:
        f.write(bytes(out))

    return len(out)


WALL_SIZE = 64


def build_wall(directory):
    """A wall for a reflection to have something to be OF.

    Its own material rather than the pool floor's, and the colour is the whole
    reason. The floor is three parts pure white to one part near black, because
    it has to satisfy the check every lane shares - that most of the frame below
    the horizon is floor. Put that on four walls and the check finds white
    everywhere, its centroid moves to the middle of the frame, and the crosshair
    pair goes blind as well: the crosshair is white and so is what is behind it.

    So: dark bands over a mid blue. Dark enough that the floor stays the bright
    thing in the picture and the crosshair stays visible, banded because a
    reflection of one flat colour is one flat colour whatever the ray does - and
    a check on it could not tell a working march from a broken one.

    """
    os.makedirs(directory, exist_ok=True)
    path = os.path.join(directory, "jkx_wall.jpg")

    # AND IT IS A JPEG, WHICH IS THE OTHER HALF OF WHY THIS FILE EXISTS.
    #
    # Nothing on this bench had ever decoded one - see the note over
    # write_block_jpeg - so libjpeg came up for replacement with no check over
    # it. This wall is the check: it is loaded by the ordinary image path, and
    # the mirror lane measures its colour in the frame against the floor's,
    # which is a Targa. A decoder that failed would give the default shader; one
    # that swapped red and blue would give the same two numbers the other way
    # round.
    #
    # BANDS OF EIGHT, AND THE EIGHT IS THE ENCODER'S.
    #
    # write_striped_tga makes bands of four, one dark in every four. Written that
    # way here the pattern would be sampled once per 8x8 block, at the block's
    # top left - so what actually reached the wall was alternating eight-pixel
    # bands, arrived at by aliasing rather than by choosing. The reflection count
    # in the mirror lane duly went from 7823 to 21982 and nobody would have known
    # why. Said out loud instead: a block is the unit here, and the pattern is in
    # blocks.
    def wall_colour(x, y):
        return (16, 16, 16) if ((y // 8) % 2 == 0) else (32, 96, 176)

    write_block_jpeg(path, WALL_SIZE, wall_colour)
    return [path]


def write_alphacut_tga(path, colour):
    """32-bit, one colour, and an ALPHA CHANNEL cut on the diagonal.

    Written because this bench had never drawn an alpha-tested surface. Not one
    material in the fixture and not one in the shipped assets says alphaFunc -
    grepped, zero hits in the whole tree - so frag_spec_data.alpha_test_func was
    zero for every pipeline ever built here, the shader permutation that
    discards a fragment on its alpha had never been compiled, and everything
    that depends on it was unmeasurable. In the retail games that is grates,
    fences, foliage, ladders and half the glass.

    THE CUT IS DIAGONAL, and that is the whole reason this is not a half-and-half
    split. What alpha-to-coverage does is spread the in-or-out decision over the
    samples of a pixel, which changes nothing along an edge that runs down a
    column of pixels and everything along one that crosses them at an angle. A
    vertical cut would produce two frames that are identical and a check that
    reports the setting does nothing.

    Hard 0 and 255 rather than a ramp: the test is a threshold, so a ramp would
    put the cut wherever the ramp crosses it and the edge's position would
    depend on the filtering. The intermediate alphas that alpha-to-coverage
    needs come from magnifying this over a quad, which is what the fixture does
    with it.
    """
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, SIZE, SIZE,
                         32,        # bits per pixel: blue, green, red, alpha
                         8)         # descriptor: eight bits of alpha

    r, g, b = colour
    body = bytearray()
    for v in range(SIZE):
        for u in range(SIZE):
            body += bytes((b, g, r, 255 if u + v > SIZE else 0))

    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))


def build_alphacut(directory):
    """The one alpha-tested texture in the fixture.

    Teal, because the six sky faces, the two props, the floor and the shadow
    blob have the rest of the palette and a colour that collides with one of
    them is a check that passes for the wrong reason.
    """
    os.makedirs(directory, exist_ok=True)
    cut = os.path.join(directory, "jkx_alphacut.tga")
    write_alphacut_tga(cut, (0, 255, 204))
    return [cut]


def build_beam(directory):
    """A hand-built light beam, and a floor with dark bands to see it against.

    The beam's own texture is white: the colour comes from rgbGen in the
    material, so the picture says what the material said and nothing else.

    The floor is the striped one, and it is striped for a reason that is not
    the water lane's. The beam is ADDITIVE - one of the six things the
    renderer's classifier reads - and additive light on the fixture's usual
    white floor is white whether it was drawn or dropped, which is a check that
    cannot fail. The dark bands are where it can be measured, and the white
    ones are what keeps this lane passing the check every lane shares: that
    most of the frame below the horizon is floor.

    A floor that was dark all over satisfies the first requirement and fails
    the second. That is written above write_striped_tga, it cost a run there,
    and it cost another one here.
    """
    os.makedirs(directory, exist_ok=True)
    beam = os.path.join(directory, "jkx_beam.tga")
    floor = os.path.join(directory, "jkx_beam_floor.tga")
    write_tga(beam, (255, 255, 255))
    write_striped_tga(floor, (255, 255, 255))
    return [beam, floor]


def build_rain(directory):
    """The one texture the retail rain preset asks for, gfx/world/rain.jpg.

    Written as a .tga: R_LoadImage tries the named extension first and then
    every other loader on the extensionless name, so the file the engine asks
    for by one name is found under another. That is worth knowing here and not
    only here - it is why a fixture never has to produce a JPEG.

    Solid white, no alpha ramp. The particle carries its own colour and fade;
    a texture with structure in it would put that structure into a measurement
    that is about whether anything was drawn at all.
    """
    os.makedirs(directory, exist_ok=True)
    path = os.path.join(directory, "rain.tga")
    write_tga(path, (255, 255, 255))
    return [path]


def build_tc(directory):
    os.makedirs(directory, exist_ok=True)
    written = []
    for name, colour in TC_COLOURS:
        path = os.path.join(directory, "jkx_tc_%s.tga" % name)
        # THE STRETCH SQUARE NEEDS A TEXTURE OF ITS OWN, and the two it had
        # before could not see a stretch at all. The whole argument is in
        # write_centre_block_tga; the short version is that a scale about the
        # middle cannot move a split that runs through the middle, and cannot
        # change the area of a block that the sampler's clamp keeps extending
        # from the edge.
        if name == "stretch":
            write_centre_block_tga(path, colour)
        elif name == "rotate":
            write_corner_tga(path, colour)
        else:
            write_half_tga(path, colour)
        written.append(path)
    return written


def build(directory):
    os.makedirs(directory, exist_ok=True)
    normal = os.path.join(directory, "jkx_flat_n.tga")
    rmo = os.path.join(directory, "jkx_flat_rmo.tga")
    write_tga(normal, FLAT_NORMAL)
    write_tga(rmo, FLAT_RMO)
    return normal, rmo


def build_bumpy(directory):
    """The albedo for the generated-normal-map lane. See BUMPY_SIZE."""
    os.makedirs(directory, exist_ok=True)
    path = os.path.join(directory, "jkx_bumpy.tga")
    write_bumpy_tga(path)
    return [path]



# The pair for the suffix lane: an albedo, and a normal map named after it.
#
# The renderer looks for <albedo>_n beside every stage's own image and takes it
# if it is there. That is the only way to give a retail surface a normal map
# without owning its shader, which is the whole of what putting detail on a
# retail map means - and the path had never run here, because every material in
# this fixture names its normal map outright and the search is skipped when one
# is already set.
#
# The normal map is NOT flat, unlike jkx_flat_n. Flat is right for the lane that
# asks whether the draw happens at all; here the question will eventually be
# whether the shading changed, and a map that says "straight out" everywhere
# changes nothing by design.
SUFFIX_ALBEDO_SIZE = 128


def suffix_normal_pixels():
    """A normal map of facets, packed the way a normal map packs one.

    Four quadrants tilted in four directions, so whichever way the light comes
    from, some of them face it and some do not. A gradient would be prettier and
    would leave the mean of the picture where it started.
    """
    tilt = 0.6
    out = []
    for y in range(SUFFIX_ALBEDO_SIZE):
        row = []
        for x in range(SUFFIX_ALBEDO_SIZE):
            half = SUFFIX_ALBEDO_SIZE // 2
            nx = tilt if x < half else -tilt
            ny = tilt if y < half else -tilt
            nz = 1.0
            length = ( nx * nx + ny * ny + nz * nz ) ** 0.5
            row.append(tuple(
                int(round((c / length) * 0.5 + 0.5) * 255) if False else
                int(round((((c / length) * 0.5) + 0.5) * 255))
                for c in (nx, ny, nz)))
        out.append(row)
    return out


def write_rows_tga(path, rows):
    size = len(rows)
    header = struct.pack("<3B2HB4H2B",
                         0, 0, 2,
                         0, 0, 0,
                         0, 0, size, size,
                         24, 0)
    body = bytearray()
    for y in range(size - 1, -1, -1):
        for r, g, b in rows[y]:
            body += bytes((b, g, r))
    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(body))


def build_suffix(directory, with_normal=True):
    """jkx_sfx.tga, and jkx_sfx_n.tga beside it unless told otherwise.

    The switch exists so the lane can be mutated by leaving the second file out,
    which is the only mutation that separates "the search found it" from "the
    search ran".
    """
    os.makedirs(directory, exist_ok=True)
    albedo = os.path.join(directory, "jkx_sfx.tga")
    write_bumpy_tga(albedo)
    written = [albedo]
    if with_normal:
        normal = os.path.join(directory, "jkx_sfx_n.tga")
        write_rows_tga(normal, suffix_normal_pixels())
        written.append(normal)
    return written

def check():
    """The header the loader will read, and the byte order inside it.

    R_LoadTGA refuses a file whose header disagrees with its length, and a
    generator that writes the size or the depth wrong produces a texture that
    either fails to load - which this lane would notice - or loads at the wrong
    stride, which it would not.
    """
    import tempfile

    failures = []
    with tempfile.TemporaryDirectory() as tmp:
        for path, colour in zip(build(tmp), (FLAT_NORMAL, FLAT_RMO)):
            data = open(path, "rb").read()
            expected = 18 + SIZE * SIZE * 3

            if len(data) != expected:
                failures.append("%s is %d bytes, not %d"
                                % (os.path.basename(path), len(data), expected))
                continue

            if data[2] != 2 or data[16] != 24:
                failures.append("%s is not an uncompressed 24-bit Targa"
                                % os.path.basename(path))

            width, height = struct.unpack_from("<HH", data, 12)
            if (width, height) != (SIZE, SIZE):
                failures.append("%s says it is %dx%d"
                                % (os.path.basename(path), width, height))

            # Blue, green, red on disk. If this reads back as the colour that
            # was asked for, the order is right; if it reads back reversed, a
            # normal map would point sideways and nobody would see why.
            r, g, b = colour
            if bytes(data[18:21]) != bytes((b, g, r)):
                failures.append("%s: first texel is %s, wanted %s in BGR"
                                % (os.path.basename(path),
                                   tuple(data[18:21]), (b, g, r)))

    # THE ALPHA-TESTED ONE, and its alpha rather than its header.
    #
    # A 32-bit Targa whose alpha is 255 everywhere loads, draws and passes every
    # header check here - and an alpha test against it keeps every pixel, so the
    # surface it is on looks exactly like an untested one and the lane that
    # measures it reports that alpha to coverage does nothing. The thing worth
    # checking is therefore that BOTH answers are in the file, in quantity.
    with tempfile.TemporaryDirectory() as tmp:
        path = build_alphacut(tmp)[0]
        data = open(path, "rb").read()
        expected = 18 + SIZE * SIZE * 4

        if len(data) != expected:
            failures.append("%s is %d bytes, not %d"
                            % (os.path.basename(path), len(data), expected))
        elif data[16] != 32 or ( data[17] & 0x0f ) != 8:
            failures.append("%s is %d bits per pixel with %d of alpha, wanted "
                            "32 and 8" % (os.path.basename(path), data[16],
                                          data[17] & 0x0f))
        else:
            alpha = data[18 + 3::4]
            opaque = sum(1 for a in alpha if a == 255)
            clear = sum(1 for a in alpha if a == 0)

            if opaque + clear != SIZE * SIZE:
                failures.append("%s has %d texel(s) that are neither opaque nor "
                                "clear; the cut is meant to be hard"
                                % (os.path.basename(path),
                                   SIZE * SIZE - opaque - clear))

            # A quarter each way is loose on purpose: what matters is that
            # neither side is a sliver, not where exactly the diagonal falls.
            if opaque < SIZE * SIZE // 4 or clear < SIZE * SIZE // 4:
                failures.append("%s is %d opaque and %d clear texel(s) out of "
                                "%d: one side of the cut is too small to see"
                                % (os.path.basename(path), opaque, clear,
                                   SIZE * SIZE))

    for f in failures:
        print("error: %s" % f, file=sys.stderr)
    if failures:
        return 1

    print("material textures: %dx%d, normal %s, rmo %s, byte order checked"
          % (SIZE, SIZE, FLAT_NORMAL, FLAT_RMO))
    print("alpha cut: %dx%d, 32-bit, hard 0/255 alpha on the diagonal"
          % (SIZE, SIZE))
    return 0


def main(argv):
    args = argv[1:]

    if "--check" in args:
        return check()

    if "--phys" in args:
        args = [a for a in args if a != "--phys"]
        if len(args) != 1:
            print("usage: %s --phys <directory>" % argv[0], file=sys.stderr)
            return 2
        written = build_phys(args[0])
        print("%d physical texture(s) in %s, %dx%d, 32-bit"
              % (len(written), args[0], SIZE, SIZE))
        return 0

    if "--suffix" in args:
        with_normal = "--no-normal" not in args
        args = [a for a in args if a not in ("--suffix", "--no-normal")]
        if len(args) != 1:
            print("usage: %s --suffix [--no-normal] <directory>" % argv[0],
                  file=sys.stderr)
            return 2
        written = build_suffix(args[0], with_normal)
        print("%d file(s) in %s: %s"
              % (len(written), args[0],
                 ", ".join(os.path.basename(w) for w in written)))
        return 0

    if "--bumpy" in args:
        args = [a for a in args if a != "--bumpy"]
        if len(args) != 1:
            print("usage: %s --bumpy <directory>" % argv[0], file=sys.stderr)
            return 2
        written = build_bumpy(args[0])
        print("%d albedo(s) in %s, %dx%d, %d-unit cells"
              % (len(written), args[0], BUMPY_SIZE, BUMPY_SIZE, BUMPY_CELL))
        return 0

    if "--alphacut" in args:
        args = [a for a in args if a != "--alphacut"]
        if len(args) != 1:
            print("usage: %s --alphacut <directory>" % argv[0], file=sys.stderr)
            return 2
        written = build_alphacut(args[0])
        print("%d alpha-tested texture(s) in %s, %dx%d, 32-bit"
              % (len(written), args[0], SIZE, SIZE))
        return 0

    if "--rain" in args:
        args = [a for a in args if a != "--rain"]
        if len(args) != 1:
            print("usage: %s --rain <directory>" % argv[0], file=sys.stderr)
            return 2
        written = build_rain(args[0])
        print("%d rain texture(s) in %s" % (len(written), args[0]))
        return 0

    if "--beam" in args:
        args = [a for a in args if a != "--beam"]
        if len(args) != 1:
            print("usage: %s --beam <directory>" % argv[0], file=sys.stderr)
            return 2
        written = build_beam(args[0])
        for path in written:
            print(path)
        return 0

    if "--wall" in args:
        args = [a for a in args if a != "--wall"]
        if len(args) != 1:
            print("usage: %s --wall <directory>" % argv[0], file=sys.stderr)
            return 2
        written = build_wall(args[0])
        print("%d striped texture(s) in %s" % (len(written), args[0]))
        return 0

    if "--pool" in args:
        args = [a for a in args if a != "--pool"]
        if len(args) != 1:
            print("usage: %s --pool <directory>" % argv[0], file=sys.stderr)
            return 2
        written = build_pool(args[0])
        print("%d striped texture(s) in %s" % (len(written), args[0]))
        return 0

    if "--tc" in args:
        args = [a for a in args if a != "--tc"]
        if len(args) != 1:
            print("usage: %s --tc <directory>" % argv[0], file=sys.stderr)
            return 2
        written = build_tc(args[0])
        print("%d half-and-half texture(s) in %s, %dx%d"
              % (len(written), args[0], SIZE, SIZE))
        return 0

    if len(args) != 1:
        print("usage: %s <directory> | %s --tc <directory>"
              % (argv[0], argv[0]), file=sys.stderr)
        return 2

    normal, rmo = build(args[0])
    print("%s and %s: %dx%d" % (normal, rmo, SIZE, SIZE))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
