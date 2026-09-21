#!/usr/bin/env python3
"""Which lock actually holds each remaining ARC-03 pair, measured in LINES.

WHY THIS EXISTS. The map of ARC-03 blockers is built by asking which diffs
MENTION a lock's names. That is a cheap and useful ruler for deciding what to
read first, and it is a terrible ruler for deciding what not to work on. On
15 September it had g_misc_model.cpp filed under the animation lock, where it
had been sitting untouched; the pair was 21 disagreeing lines of 855, five of
them about the animation set, and one four-line hook in each game took it off
the list. The animation lock is MENTIONED by sixteen pairs and HOLDS two.

So this tool answers the second question. For every pair the two game trees
still have in common it counts, of the lines that actually disagree, how many
match each lock's names - and how many match none of them, which is the number
that says how much of ARC-03 the locks do not explain.

IT ALSO SEPARATES THE PAIRS THAT ARE THE MECHANISM. src/game/common works by
spelling an include "game/x.h" and letting each game's own directory answer it.
Those per-game headers are pairs by any file-name ruler and must never be
merged: merging them is breaking the method. A pair is counted as mechanism when
something under src/game/common includes it as game/... or cgame/... and there is
no copy in src/game/common. Fifteen of them on the day this was written, carrying
2436 disagreeing lines that are not work.

WHAT IT DOES NOT ANSWER, said plainly because the ruler above was trusted too
far once already: a line that matches a lock's names is not necessarily held by
it, and a line that matches nothing may still be. Habit ten - the ruler picks
what to open, the reading decides the price. This one is narrower than the name
ruler, not exact.

    python3 tools/audit/pair_locks.py [--csv]
"""

import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# The four named locks, as the patterns a line about them would carry. Each is
# the SYMBOLS of that subsystem and not the English word for it, because the
# English word appears in comments about everything.
LOCKS = (
    ("nav", re.compile(r"\bNAV_|\bNAV::|navigator|CNavigator|STEER::|navInfo_t|"
                       r"g_navigator|waypoint|WAYPOINT_", re.I)),
    ("veh", re.compile(r"Vehicle_t|g_vehicles|m_pVehicle|\bVEH_|NPC_VehicleSpawn|"
                       r"m_iVehicleNum|vehTurnaround|riding", re.I)),
    ("anim", re.compile(r"G_ParseAnimFileSet|animFileIndex|animation\.cfg|"
                        r"skeletonName|animFileSet", re.I)),
    ("cust", re.compile(r"G_SetG2PlayerModel|customSkin|torsoSkin|playerModel", re.I)),
)


def mechanism_pairs():
    """Per-game headers that src/game/common reaches through the include path."""
    inc = re.compile(r'#include\s+"(game|cgame)/([^"]+)"')
    wanted = set()

    shared = os.path.join(ROOT, "src", "game", "common")
    for dirpath, _dirs, names in os.walk(shared):
        for name in names:
            if not name.endswith((".cpp", ".h", ".c", ".hpp")):
                continue
            text = open(os.path.join(dirpath, name), encoding="utf-8",
                        errors="replace").read()
            for m in inc.finditer(text):
                wanted.add((m.group(1), m.group(2)))

    out = set()
    for sub, name in wanted:
        if os.path.exists(os.path.join(shared, sub, name)):
            continue  # there IS a shared copy; the per-game ones are leftovers
        if all(os.path.exists(os.path.join(ROOT, "src", "game", g, sub, name))
               for g in ("jo", "ja")):
            out.add("%s/%s" % (sub, name))
    return out


def changed_lines(a, b):
    out = subprocess.run(["diff", "-u", a, b], capture_output=True, text=True).stdout
    return [l for l in out.splitlines()
            if l[:1] in "+-" and not l.startswith(("+++", "---"))]


def main(argv):
    as_csv = "--csv" in argv
    mech = mechanism_pairs()

    rows = []
    for sub in ("game", "cgame"):
        jo_dir = os.path.join(ROOT, "src", "game", "jo", sub)
        if not os.path.isdir(jo_dir):
            continue
        for name in sorted(os.listdir(jo_dir)):
            a = os.path.join(jo_dir, name)
            b = os.path.join(ROOT, "src", "game", "ja", sub, name)
            if not (os.path.isfile(a) and os.path.isfile(b)):
                continue
            lines = changed_lines(a, b)
            if not lines:
                continue
            counts = []
            for _key, pat in LOCKS:
                counts.append(sum(1 for l in lines if pat.search(l)))
            free = len(lines) - sum(counts)
            # The counts partition the lines only if no line matches two locks.
            # It can, so free is a LOWER bound and is allowed to go negative;
            # say so rather than clamping it, because a negative free is itself
            # information - that pair's lines are about more than one lock.
            rows.append((len(lines), tuple(counts), free,
                         "%s/%s" % (sub, name), "%s/%s" % (sub, name) in mech))

    rows.sort(key=lambda r: r[0])

    total = sum(r[0] for r in rows)
    mech_rows = [r for r in rows if r[4]]
    work_rows = [r for r in rows if not r[4]]

    if as_csv:
        print("lines,%s,free,file,mechanism" % ",".join(k for k, _ in LOCKS))
        for n, c, free, f, m in rows:
            print("%d,%s,%d,%s,%d" % (n, ",".join(str(x) for x in c), free, f, int(m)))
        return 0

    head = "%6s %5s %5s %5s %5s %6s  %s" % (
        "lines", LOCKS[0][0], LOCKS[1][0], LOCKS[2][0], LOCKS[3][0], "free", "file")
    print(head)
    print("-" * len(head))
    for n, c, free, f, m in work_rows:
        print("%6d %5d %5d %5d %5d %6d  %s" % (n, c[0], c[1], c[2], c[3], free, f))

    print()
    print("MECHANISM - per-game by design, never to be merged:")
    for n, _c, _free, f, _m in mech_rows:
        print("%6d  %s" % (n, f))

    mech_lines = sum(r[0] for r in mech_rows)
    lock_lines = [sum(r[1][i] for r in work_rows) for i in range(len(LOCKS))]
    free_lines = sum(r[2] for r in work_rows)

    print()
    print("%d pair(s), %d disagreeing line(s) in all" % (len(rows), total))
    print("  %d pair(s) / %d line(s) are the MECHANISM and are not work"
          % (len(mech_rows), mech_lines))
    print("  %d pair(s) / %d line(s) are the board"
          % (len(work_rows), total - mech_lines))
    for (key, _pat), n in zip(LOCKS, lock_lines):
        share = (100.0 * n / (total - mech_lines)) if total > mech_lines else 0.0
        held = sum(1 for r in work_rows if r[1][LOCKS.index((key, _pat))])
        print("    %-5s %6d line(s), %4.1f%% of the board, mentioned by %d pair(s)"
              % (key, n, share, held))
    print("    %-5s %6d line(s), %4.1f%% - no named lock touches them"
          % ("none", free_lines,
             (100.0 * free_lines / (total - mech_lines)) if total > mech_lines else 0.0))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
