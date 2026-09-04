#!/usr/bin/env python3
"""Bake the water normal maps the liquid shader reads.

THREE BANDS, AND THEY ARE THREE PHYSICAL SCALES OF ONE SEA rather than one
picture at three zooms. Each is its own draw from the Phillips spectrum with its
own patch size and its own wind, so the swell in the first has nothing to do with
the ripple in the third - which is what makes them beat against each other at
runtime instead of moving in step.

    swell    2048 units across   the shape of the surface
    chop      768 units          what breaks the shape up
    ripple    256 units          the detail near the eye

Two numbers per band, and both are constrained from both ends - see check_band in
oceanfft.py. The patch has to hold at least a dozen of the wind's longest waves
or the tile visibly repeats; that longest wave has to be at least sixteen texels
across or the band has no range of wavelengths in it and comes out a sine. Every
band here lands at thirty-two texels per wave and sixteen waves per tile, which
is the middle of that window and is why the tiles are 512 and not 256.

The wind directions are deliberately unrelated - 24, 137 and 291 degrees. Two
bands a simple fraction of a turn apart build a visible lattice, and the eye
finds a lattice in water immediately. That was true of the four sines this
replaces and it is still true here.

Checked in rather than built by the build, for the same reason the fonts and the
icon sheets are: it would put numpy and pillow between somebody and a working
game for the sake of three files that change when the water does. CI runs this
with --check.
"""

from __future__ import annotations

import argparse
import filecmp
import os
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
OUT = ROOT / "assets" / "textures" / "df3"

sys.path.insert(0, str(HERE))

import oceanfft                                          # noqa: E402

#        name          texels  patch   wind  direction  steepness  seed
#
# The winds are not chosen; they are solved for. Each band wants its longest wave
# about thirty-two texels across - far enough above the three-texel cut to leave
# the spectrum somewhere to live, far enough below the tile to fit sixteen of
# them - and the wind that raises a wave of a given length is fixed by physics:
# V = sqrt( L g ). So the numbers below are what that arithmetic gives for each
# patch, rounded.
BANDS = (
    ("water_swell",     512,   2048.0,  5.60,     24.0,      0.30,     11),
    ("water_chop",      512,    768.0,  3.43,    137.0,      0.30,     12),
    ("water_ripple",    512,    256.0,  1.98,    291.0,      0.30,     13),
)


def build_one(name, size, patch, wind, direction, steepness, seed, out_dir,
              quiet=False):
    wrong = oceanfft.check_band(size, patch, wind)

    if wrong:
        raise SystemExit("%s: %s" % (name, wrong))

    normal, _ = oceanfft.build(size, patch, wind, direction, steepness, seed)
    oceanfft.write_png(str(Path(out_dir) / (name + ".png")), normal)

    if not quiet:
        biggest = oceanfft.largest_wave(wind)
        print("%-14s %4d texels  %6.0f units  wind %.1f  "
              "largest wave %5.1f units (%.1f texels, %.0f per tile)"
              % (name, size, patch, wind, biggest,
                 biggest / (patch / size), patch / biggest))


def main(argv):
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--check", action="store_true",
                   help="rebuild into a temporary directory and compare rather "
                        "than writing: this is what CI runs, so the checked-in "
                        "tiles cannot drift from the tool that made them")
    args = p.parse_args(argv[1:])

    if args.check:
        with tempfile.TemporaryDirectory() as tmp:
            for band in BANDS:
                build_one(*band, out_dir=tmp, quiet=True)

            stale = [b[0] for b in BANDS
                     if not (OUT / (b[0] + ".png")).is_file()
                     or not filecmp.cmp(OUT / (b[0] + ".png"),
                                        Path(tmp) / (b[0] + ".png"), shallow=False)]

            if stale:
                print("out of date, regenerate with tools/watergen/build_water.py:")
                for name in stale:
                    print("  " + name + ".png")
                return 1

            print("%d water tile(s) match the generator" % len(BANDS))
            return 0

    OUT.mkdir(parents=True, exist_ok=True)

    for band in BANDS:
        build_one(*band, out_dir=OUT)

    print("\nwrote %d tile(s) to %s" % (len(BANDS), OUT.relative_to(ROOT)))

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
