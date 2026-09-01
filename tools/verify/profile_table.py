#!/usr/bin/env python3
"""The frame profile's own table, read back out of a run log.

The unit test in tests/profile_test.cpp checks the percentile arithmetic against
its definition, and that is the half that can be checked without an engine. This
is the other half: that the numbers reaching the table came from a running game
rather than from an uninitialised array.

The distinction matters because the failure mode is quiet. A profiler wired to
the wrong place, or switched off, or reading a clock that returns milliseconds
rounded to nought, prints a perfectly well-formed table of zeroes - and a table
of zeroes is also what a genuinely fast engine looks like.

    profile_table.py <run.log> [--min-frames N] [--nonzero ZONE ...]
                     [--at-most OUTER:INNER ...] [--calls ZONE:N] [--empty]

--nonzero  says a zone must have a median above nought: it ran, and it took
           measurable time. Naming the zones rather than requiring it of all of
           them is deliberate - a zone that never runs on the fixture is not a
           defect, and demanding otherwise would make the lane a list of things
           the test map happens to draw.

--at-most  says the inner zone's median is no larger than the outer one's. This
           is the invariant that catches a mis-wired zone: every frame's `scene`
           is inside that frame's `frame`, so it is pointwise smaller, and a
           pointwise smaller sequence has a smaller median however the frames
           are sorted. A zone accidentally timing the whole process breaks it.

--calls    the median number of entries per frame, exactly. `frame:1` is the
           one worth asserting: the frame zone is entered once per frame by
           construction, so any other answer means the boundary moved - and the
           column would still print a plausible number.

--empty    the opposite question: the table says nothing was recorded. It is the
           control for the switch, and without it "the numbers are plausible"
           could be satisfied by a profiler that ignores its cvar entirely.
"""

import re
import sys


def parse(path):
    """The last table in the log, as {zone: {p50, p95, p99, worst, mean}}."""
    rows = {}
    frames = None
    header = re.compile(r"^frames:\s+(\d+)\s")
    # zone p50 p95 p99 worst mean, each of them milliseconds with three decimals
    # [\w/] and not \w: the card's own rows are called gpu/main, gpu/ao and so
    # on, and \w+ silently skipped every one of them - so a lane asking about a
    # gpu zone would have said "no such zone" rather than reading its numbers.
    #
    # A SLASH is what those rows are named with rather than a colon, because
    # this file's own arguments are ZONE:N and OUTER:INNER: "--calls g:main:1"
    # is three fields and the lane died in a traceback on the first run.
    row = re.compile(r"^([\w/]+)\s+"
                     r"(\d+\.\d{3})\s+(\d+\.\d{3})\s+"
                     r"(\d+\.\d{3})\s+(\d+\.\d{3})\s+(\d+\.\d{3})\s+"
                     r"(\d+)\s+(\d+\.\d{2})\s*$")

    with open(path, "r", errors="replace") as fh:
        for line in fh:
            # The engine stamps every console line with a date, and the table
            # goes through the console like everything else.
            line = re.sub(r"^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d ", "", line.rstrip())

            m = header.match(line)
            if m:
                # A second table replaces the first rather than merging with it:
                # a lane that dumps twice is asking two questions, and the later
                # one is the one it asked last.
                frames = int(m.group(1))
                rows = {}
                continue

            m = row.match(line)
            if m and frames is not None:
                rows[m.group(1)] = {
                    "p50": float(m.group(2)),
                    "p95": float(m.group(3)),
                    "p99": float(m.group(4)),
                    "worst": float(m.group(5)),
                    "mean": float(m.group(6)),
                    "calls": int(m.group(7)),
                    "per_frame": float(m.group(8)),
                }

    return frames, rows


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2

    path = argv[1]
    args = argv[2:]

    min_frames = 0
    nonzero = []
    at_most = []
    calls = []
    want_empty = False

    i = 0
    while i < len(args):
        if args[i] == "--min-frames":
            min_frames = int(args[i + 1]); i += 2
        elif args[i] == "--nonzero":
            nonzero.append(args[i + 1]); i += 2
        elif args[i] == "--at-most":
            outer, inner = args[i + 1].split(":")
            at_most.append((outer, inner)); i += 2
        elif args[i] == "--calls":
            zone, want = args[i + 1].split(":")
            calls.append((zone, int(want))); i += 2
        elif args[i] == "--empty":
            want_empty = True; i += 1
        else:
            print("unknown argument %r" % args[i])
            return 2

    frames, rows = parse(path)
    bad = 0

    if want_empty:
        if frames is not None:
            print("the profile reported %d frame(s) with the switch off; "
                  "com_profile is not deciding anything" % frames)
            return 1
        print("profile: nothing recorded with the switch off, as it should be")
        return 0

    if frames is None:
        print("no profile table in %s at all - profiledump printed nothing, "
              "or printed something this reader does not recognise" % path)
        return 1

    if frames < min_frames:
        print("the profile holds %d frame(s), wanted at least %d"
              % (frames, min_frames))
        bad += 1

    for zone in nonzero:
        if zone not in rows:
            print("zone %r is not in the table" % zone)
            bad += 1
        elif rows[zone]["p50"] <= 0.0:
            print("zone %r has a median of %.3f ms - it either never ran or "
                  "the clock it read has no resolution"
                  % (zone, rows[zone]["p50"]))
            bad += 1

    for outer, inner in at_most:
        if outer not in rows or inner not in rows:
            print("cannot compare %r against %r: one of them is not in the "
                  "table" % (inner, outer))
            bad += 1
            continue
        if rows[inner]["p50"] > rows[outer]["p50"]:
            print("%r has a median of %.3f ms inside %r at %.3f - the inner "
                  "zone cannot be larger than the one containing it"
                  % (inner, rows[inner]["p50"], outer, rows[outer]["p50"]))
            bad += 1

    for zone, want in calls:
        if zone not in rows:
            print("zone %r is not in the table" % zone)
            bad += 1
        elif rows[zone]["calls"] != want:
            print("zone %r was entered %d time(s) a frame, wanted %d"
                  % (zone, rows[zone]["calls"], want))
            bad += 1

    # The percentiles of every zone have to climb. This is not asserted per
    # zone by the caller because it is true of all of them by construction, and
    # it is exactly what a rank computed off by one breaks.
    for zone, v in sorted(rows.items()):
        if not ( v["p50"] <= v["p95"] <= v["p99"] <= v["worst"] ):
            print("zone %r: %.3f %.3f %.3f %.3f do not climb"
                  % (zone, v["p50"], v["p95"], v["p99"], v["worst"]))
            bad += 1

    if bad:
        return 1

    print("profile: %d frame(s), %d zone(s), percentiles climb, "
          "nesting holds, %s" % (frames, len(rows),
          ", ".join("%s entered %d/frame" % (z, rows[z]["calls"])
                    for z, _ in calls) or "no call counts asserted"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
