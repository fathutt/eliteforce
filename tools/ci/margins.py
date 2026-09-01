#!/usr/bin/env python3
"""How far every bounded check in a run was from failing, widest first.

The bench prints one `margin:` line per bounded measurement - see
tools/verify/margin.py for why, and for what the number means. This reads a run
log or a whole sweep log and ranks them.

WHAT IT IS FOR. A check with an enormous slack is not automatically wrong, and a
check with none is not automatically fragile - but both ends of this list are
where the two classes of dead check live, and neither is visible in a green log
any other way:

  the wide end    a bound so far from the measurement that the check has stopped
                  asserting what its name says and started asserting "something
                  changed". Two of these were found the day this was written:
                  an animation check that passed when the model was GONE, and a
                  tone-curve lane that measured frames drawn without the curve.
  the tight end   a check about to go red for no reason, which is where flaky
                  lanes come from.

IT DECIDES NOTHING AND FAILS NOTHING, deliberately. A ranking that could stop a
build would be a bound on bounds, chosen by the same hand that chose them.

    tools/ci/margins.py <log> [--top N] [--tight] [--unbounded]
"""

from __future__ import annotations

import re
import sys

LINE = re.compile(
    r'margin: label=(?P<label>\S+) measured=(?P<measured>\S+) '
    r'(?:unbounded|min=(?P<min>\S+) max=(?P<max>\S+) slack=(?P<slack>\S+))')


def read(path):
    rows = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = LINE.search(line)
            if not m:
                continue
            rows.append({
                "label": m.group("label"),
                "measured": m.group("measured"),
                "min": m.group("min"),
                "max": m.group("max"),
                "slack": m.group("slack"),
            })
    return rows


def _key(row):
    s = row["slack"]
    if s is None:
        return -1.0
    if s == "inf":
        return float("inf")
    return float(s)


def main():
    # The value after --top is not a positional argument, and forgetting that
    # is how the first version refused every command line it was given.
    args, skip = [], False
    for a in sys.argv[1:]:
        if skip:
            skip = False
            continue
        if a == "--top":
            skip = True
            continue
        if a.startswith("--"):
            continue
        args.append(a)

    if len(args) != 1:
        print(__doc__.strip().rsplit("\n", 1)[-1].strip(), file=sys.stderr)
        return 2

    top = 25
    if "--top" in sys.argv:
        top = int(sys.argv[sys.argv.index("--top") + 1])

    rows = read(args[0])
    if not rows:
        print("no margin lines in %s - either the run is older than "
              "tools/verify/margin.py or nothing bounded ran" % args[0])
        return 0

    # THE SAME CHECK APPEARS ONCE PER LANE THAT RUNS IT, and a sweep runs
    # ninety-odd lanes. Keeping the widest reading of each label is what makes
    # the list about checks rather than about lanes - and the widest is the one
    # that matters, because it is the run in which the check was furthest from
    # doing its job.
    widest = {}
    for row in rows:
        old = widest.get(row["label"])
        if old is None or _key(row) > _key(old):
            widest[row["label"]] = row

    unbounded = [r for r in widest.values() if r["slack"] is None]
    bounded = [r for r in widest.values() if r["slack"] is not None]

    if "--unbounded" in sys.argv:
        print("%d call(s) that passed no bound at all" % len(unbounded))
        for row in sorted(unbounded, key=lambda r: r["label"]):
            print("  %-56s measured %s" % (row["label"], row["measured"]))
        return 0

    bounded.sort(key=_key, reverse="--tight" not in sys.argv)

    print("%d bounded measurement(s), %d distinct, %d unbounded call(s)"
          % (len(rows), len(widest), len(unbounded)))
    print("%-9s %-56s %12s  %s" % ("slack", "label", "measured", "bounds"))
    for row in bounded[:top]:
        print("%-9s %-56s %12s  %s..%s"
              % (row["slack"], row["label"], row["measured"],
                 row["min"], row["max"]))

    return 0


if __name__ == "__main__":
    sys.exit(main())
