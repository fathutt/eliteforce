#!/usr/bin/env python3
"""The six weapon tables in each game are indexed by weapon_t. Say so, and check.

g_weaponLoad.cpp holds defaultDamage, defaultAltDamage, the two splash damages and
the two splash radii. Every read of them is table[weaponNum], and what keeps entry
and weapon lined up is a comment at the end of each line naming the weapon. A
comment is not a check: Academy's own defaultAltDamage said WP_CONCUSION, with one
S, for as long as anyone can remember.

A static_assert in the file already refuses a table of the wrong LENGTH. Nothing
refused a table of the right length in the wrong ORDER - which is precisely the
mistake ARC-12 makes possible, because it reorders all twelve of them.

So this reads weapon_t out of weapons.h and demands that each table name exactly
those weapons, in exactly that order, in its comments.

And one more thing, which is the point of ARC-12 rather than a property of these
tables: the two games' weapon_t must be the SAME LIST. Once they are, a function
naming a weapon can be shared; if they drift apart again, everything built on that
stops being true and nothing else would notice.

Usage:
    tools/ci/check_weapon_tables.py [root]
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

GAMES = ("ja", "jo")
TABLES = ("defaultDamage", "defaultAltDamage", "defaultSplashDamage",
          "defaultSplashRadius", "defaultAltSplashDamage", "defaultAltSplashRadius")

# "typedef enum //# weapon_e" - the trailing comment is part of the line.
ENUM = re.compile(r"typedef enum[^\n]*\n\s*\{(.*?)\}\s*weapon_t\s*;", re.S)
TABLE = re.compile(r"const (?:int|float) (\w+)\[\] = \{\n(.*?)\n\};", re.S)


def weapons(header: Path) -> list[str]:
    m = ENUM.search(header.read_text(encoding="utf-8", errors="replace"))
    if not m:
        return []
    names = []
    for line in m.group(1).split("\n"):
        line = re.sub(r"//.*", "", line).strip().rstrip(",").strip()
        if line and line != "WP_NUM_WEAPONS":
            names.append(line)
    return names


def find(root: Path, game: str, name: str) -> Path | None:
    for d in (root / "src" / "game" / game / "game",
              root / "src" / "game" / "common" / "game"):
        if (d / name).is_file():
            return d / name
    return None


def main(argv) -> int:
    root = Path(argv[1] if len(argv) > 1 else ".").resolve()
    bad = []
    lists = {}

    for game in GAMES:
        # Per-game first, then src/game/common - the same order the include
        # roots give the compiler. Since ARC-03 both files live only in common,
        # and this loop used to "continue" past a game whose per-game copy was
        # missing: from 15.09 it checked 12 tables against 0 weapons and passed.
        # A file that is in neither place is now a failure, not a skip.
        header = find(root, game, "weapons.h")
        source = find(root, game, "g_weaponLoad.cpp")
        if header is None or source is None:
            bad.append("%s: %s not found per-game or in src/game/common" % (
                game, "weapons.h" if header is None else "g_weaponLoad.cpp"))
            continue
        order = weapons(header)
        lists[game] = order
        if not order:
            bad.append("%s: no weapon_t in weapons.h" % game)
            continue

        found = dict((m.group(1), m.group(2))
                     for m in TABLE.finditer(source.read_text(encoding="utf-8",
                                                              errors="replace")))
        for name in TABLES:
            if name not in found:
                bad.append("%s: %s is not in g_weaponLoad.cpp" % (game, name))
                continue
            named = []
            for line in found[name].split("\n"):
                if not line.strip():
                    continue
                c = re.search(r"//\s*(WP_\w+)", line)
                named.append(c.group(1) if c else "(no comment)")
            if named != order:
                for i, (got, want) in enumerate(zip(named, order)):
                    if got != want:
                        bad.append("%s: %s entry %d says %s where weapon_t has %s"
                                   % (game, name, i, got, want))
                        break
                else:
                    bad.append("%s: %s has %d entries, weapon_t has %d"
                               % (game, name, len(named), len(order)))

    if len(lists) == 2 and lists["ja"] != lists["jo"]:
        a, b = lists["ja"], lists["jo"]
        for i, (x, y) in enumerate(zip(a, b)):
            if x != y:
                bad.append("the two games disagree at weapon %d: Academy %s, "
                           "Outcast %s - ARC-12 made these one list" % (i, x, y))
                break
        else:
            bad.append("the two games' weapon_t are different lengths: "
                       "Academy %d, Outcast %d" % (len(a), len(b)))

    if bad:
        print("check_weapon_tables: a table and its weapons have drifted apart",
              file=sys.stderr)
        for line in bad:
            print("  " + line, file=sys.stderr)
        return 1

    if len(lists) != len(GAMES) or not all(lists.values()):
        print("check_weapon_tables: read weapon_t for %d of %d game(s)"
              % (len(lists), len(GAMES)), file=sys.stderr)
        return 1
    print("checked %d weapon table(s) against %d weapon(s), both games agree"
          % (len(GAMES) * len(TABLES), len(lists["ja"])))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
