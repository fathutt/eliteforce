#!/usr/bin/env python3
"""How many pixels of one exact colour a frame has.

tga_has_colour.py asks whether there are at least N of something and
tga_colour_where.py asks where they are. Neither answers "how many", and there
is a question that needs the number rather than a threshold: a screen where some
of the switches are ALREADY on.

The lit track of a toggle is a colour nothing else paints, so its presence is
the state - but several settings are on by default, so the colour is present
before anybody clicks anything. What says a switch followed its value is that
the count went up by one switch. A threshold cannot express that; a subtraction
can, and it does not have to be told how many rows are on today.

    tga_count_colour.py <file.tga> R,G,B

Prints the count and nothing else, so a shell can do arithmetic with it.
Targa stores blue, green, red; handled below.
"""

import struct
import sys


def read_tga(path):
    with open(path, "rb") as handle:
        data = handle.read()

    idlen, cmaptype, imgtype = data[0], data[1], data[2]
    width, height = struct.unpack_from("<HH", data, 12)
    depth = data[16]

    if cmaptype != 0 or imgtype != 2 or depth not in (24, 32):
        raise SystemExit(f"{path}: not an uncompressed true-colour targa")

    stride = depth // 8
    start = 18 + idlen
    pixels = data[start:start + width * height * stride]

    if len(pixels) < width * height * stride:
        raise SystemExit(f"{path}: truncated")

    return width, height, stride, pixels


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)

    path = sys.argv[1]
    r, g, b = (int(v) for v in sys.argv[2].split(","))

    width, height, stride, pixels = read_tga(path)

    count = 0
    for i in range(0, width * height * stride, stride):
        if pixels[i] == b and pixels[i + 1] == g and pixels[i + 2] == r:
            count += 1

    print(count)
    return 0


if __name__ == "__main__":
    sys.exit(main())
