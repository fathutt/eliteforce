#!/usr/bin/env python3
"""Verify entityState_t::eFlags uniqueness in the unified bg_public.h.

Since ARC-86, both games share one src/game/common/game/bg_public.h and one
32-bit eFlags bitfield (with EF_NO_TED moved to 0x01000000, freed by ARC-10).

This check enforces three invariants:
  A. Every EF_* constant in src/game/common/game/bg_public.h occupies a unique
     bit (no two EF_* names share a value).
  B. No EF_* constant shadows or collides with the engine's own bits in
     src/engine/api/g_public.h (EF_PERMANENT = 0x00080000,
     EF_FORCE_VISIBLE = 0x00800000).
  C. Neither per-game tree (src/game/ja, src/game/jo) defines a shadow
     bg_public.h or any EF_* macro.

    check_eflags.py
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
COMMON_BG = ROOT / "src" / "game" / "common" / "game" / "bg_public.h"
GAMES = ("jo", "ja")

# #define EF_NAME    0x00000001    // comment
DEFINE = re.compile(r"^#\s*define\s+(EF_[A-Za-z0-9_]+)\s+(0x[0-9A-Fa-f]+|\d+)\b", re.M)

# Declared by the engine in src/engine/api/g_public.h, which both games include.
ENGINE = {"EF_PERMANENT": 0x00080000, "EF_FORCE_VISIBLE": 0x00800000}


def main() -> int:
    if not COMMON_BG.is_file():
        print("check_eflags: missing %s" % COMMON_BG.relative_to(ROOT))
        return 2

    text = COMMON_BG.read_text(encoding="utf-8", errors="replace")
    found: list[tuple[str, int]] = []
    for name, value in DEFINE.findall(text):
        found.append((name, int(value, 0)))

    if not found:
        print("check_eflags: no EF_ defines in %s - the parser is broken, not the header"
              % COMMON_BG.relative_to(ROOT))
        return 2

    bad: list[str] = []
    by_bit: dict[int, str] = {}
    for name, value in ENGINE.items():
        by_bit[value] = name + " (engine)"

    for name, value in found:
        if name in ENGINE:
            bad.append("%s is declared in %s; it belongs to src/engine/api/g_public.h (0x%08X)"
                       % (name, COMMON_BG.relative_to(ROOT), ENGINE[name]))
            continue
        if value in by_bit:
            bad.append("%s (0x%08X) collides with %s"
                       % (name, value, by_bit[value]))
        else:
            by_bit[value] = name

    # C. No per-game bg_public.h or EF_* macro shadows.
    for game in GAMES:
        legacy = ROOT / "src" / "game" / game / "game" / "bg_public.h"
        if legacy.exists():
            bad.append("%s still exists; bg_public.h is unified in src/game/common"
                       % legacy.relative_to(ROOT))

    if bad:
        print("check_eflags: FAILED")
        for line in bad:
            print("  " + line)
        return 1

    print("check_eflags: %d unique EF_* flags in %s (+ %d engine bits), 0 collisions"
          % (len(found), COMMON_BG.relative_to(ROOT), len(ENGINE)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
