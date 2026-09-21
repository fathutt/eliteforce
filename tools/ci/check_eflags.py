#!/usr/bin/env python3
"""The two games may not spell one eFlags name with two different bits.

eFlags is a bitfield in entityState_t and playerState_t, and each game declares
its own list in games/<game>/game/bg_public.h. The lists were never the same.
That is survivable while every file that reads a flag belongs to one game, and
it stops being survivable the moment a file moves into src/game/common: the shared
file is compiled once per game, each time against that game's header, so one
name silently becomes two different bits and the code reads whichever flag the
other game happened to put there.

That is not a hypothetical. Before ARC-09, Outcast spent 0x00002000 on
EF_CONNECTION and Academy spent it on EF_USE_ANGLEDELTA, and the shared
FX_Blaster.cpp reads EF_USE_ANGLEDELTA - so giving the name Academy's number in
Outcast would have made a blaster bolt take its direction from the entity's
angles whenever the connection-trouble sprite was up.

Two rules, and the first is the one that matters:

  A. A name declared in BOTH games must have the SAME value. This is the
     failure that compiles. Nothing catches it but this.

  B. A name declared in only ONE game may not appear under src/game/common. That
     one would fail to compile in the other game anyway, but it fails there
     with an undeclared-identifier error a long way from the cause, and only if
     somebody builds the other game.

    check_eflags.py
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
GAMES = ("jo", "ja")
SHARED = ROOT / "src" / "game" / "common"

# #define EF_NAME    0x00000001    // comment
DEFINE = re.compile(r"^#define\s+(EF_[A-Za-z0-9_]+)\s+(0x[0-9A-Fa-f]+|\d+)\b", re.M)
USE = re.compile(r"\b(EF_[A-Za-z0-9_]+)\b")

# Declared by the engine in src/engine/api/g_public.h, which both games include. A
# game header that redeclares one of these shadows the engine's number.
ENGINE = {"EF_PERMANENT": 0x00080000, "EF_FORCE_VISIBLE": 0x00800000}


def flags(game: str) -> dict[str, int]:
    path = ROOT / "src" / "game" / game / "game" / "bg_public.h"
    text = path.read_text(encoding="utf-8", errors="replace")
    found = {}
    for name, value in DEFINE.findall(text):
        found[name] = int(value, 0)
    if not found:
        print("check_eflags: no EF_ defines in %s - the parser is broken, not the header"
              % path.relative_to(ROOT))
        sys.exit(2)
    return found


def main() -> int:
    tables = {g: flags(g) for g in GAMES}
    bad = []

    # A. one name, two bits
    common = set(tables["jo"]) & set(tables["ja"])
    for name in sorted(common):
        a, b = tables["jo"][name], tables["ja"][name]
        if a != b:
            bad.append("%s is 0x%08X in jo and 0x%08X in ja" % (name, a, b))

    # A'. a game shadowing the engine's own bits
    for game in GAMES:
        for name, value in ENGINE.items():
            if name in tables[game]:
                bad.append("%s is declared in games/%s/game/bg_public.h; it belongs to "
                           "src/engine/api/g_public.h (0x%08X)" % (name, game, value))

    # B. a per-game name in shared code
    per_game = (set(tables["jo"]) ^ set(tables["ja"]))
    if SHARED.is_dir():
        for path in sorted(SHARED.rglob("*")):
            if path.suffix not in (".c", ".cpp", ".h", ".inl"):
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            for line_no, line in enumerate(text.splitlines(), 1):
                code = line.split("//", 1)[0]
                for name in USE.findall(code):
                    if name in per_game:
                        where = "jo" if name in tables["jo"] else "ja"
                        bad.append("%s:%d names %s, which only %s declares"
                                   % (path.relative_to(ROOT), line_no, name, where))

    if bad:
        print("check_eflags: FAILED")
        for line in bad:
            print("  " + line)
        return 1

    print("check_eflags: %d flags in jo, %d in ja, %d shared names agree"
          % (len(tables["jo"]), len(tables["ja"]), len(common)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
