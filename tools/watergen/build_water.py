#!/usr/bin/env python3
"""Bake the water normal maps the liquid shader reads."""

from __future__ import annotations

import argparse
import filecmp
import os
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
OUT = ROOT / "assets" / "texture"

sys.path.insert(0, str(HERE))

import oceanfft                                          # noqa: E402

#        name          texels  patch   wind  direction  steepness  seed
BANDS = (
    ("water_swell",     512,   2048.0,  5.60,     24.0,      0.30,     11),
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
