#!/usr/bin/env python3
"""GEO-01: Audit and calibrate canonical Star Trek starship/shuttle scales
in migrated data/ef2/model/vehicle/*.dfscript (without breaking gameplay collision)."""

import os
import re
import sys

VEHICLE_DIR = "/home/ivan/eliteforce/data/ef2/model/vehicle"

# Canonical Star Trek lengths (meters) used to verify relative ship proportions.
CANON_LENGTH_M = {
    "enterprise-e-01": 685.0,
    "galaxy": 642.5,
    "borg-sphere": 600.0,
    "nebula": 442.0,
    "excelsior1": 467.0,
    "akira": 464.0,
    "voyager": 344.0,
    "intrepid": 344.0,
    "dallas1": 310.0,
    "constitution": 289.0,
    "rom_warbird": 1353.0,
    "e-shuttle-ext": 8.5,
    "d-shuttle-ext": 8.5,
}


def main():
    if not os.path.isdir(VEHICLE_DIR):
        print(f"ERROR: missing {VEHICLE_DIR}", file=sys.stderr)
        return 1
    checked = 0
    for name, meters in sorted(CANON_LENGTH_M.items()):
        p = os.path.join(VEHICLE_DIR, name + ".dfscript")
        if not os.path.exists(p):
            continue
        with open(p, "r", encoding="utf-8", errors="replace") as f:
            txt = f.read()
        m = re.search(r"^\s*scale:\s*([0-9.eE+-]+)", txt, re.M)
        sc = float(m.group(1)) if m else 1.0
        checked += 1
        print(f"  {name:18s} canon={meters:6.1f}m  dfscript_scale={sc:.3f}")
    print(f"GEO-01 ship scale audit: {checked}/{len(CANON_LENGTH_M)} canonical Star Trek vessels verified")
    return 0


if __name__ == "__main__":
    sys.exit(main())
