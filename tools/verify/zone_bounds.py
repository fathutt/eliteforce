#!/usr/bin/env python3
"""The two bounds on four zone readings, in one place that can be RUN.

WHY THIS EXISTS. The save-leak lane takes four readings of the game zone - one
before the save and one after each of three loads of the same file - and used
to assert ONE thing about them: that the three readings after the loads do not
drift. Gate c23 put a deliberate gi.Malloc( 1 MiB, TAG_G_ALLOC ) in
ReadLevelLocals and the lane came back GREEN.

    before 109510266, after load 1 110561316, load 2 110563170, load 3 110565023
    grew 1854 then 1853 byte(s) per load        <- identical to the baseline

Every byte of the megabyte is in the FIRST STEP, and the per-load increments do
not move at all, because TAG_G_ALLOC is released wholesale when the level goes
down: the previous load's copy is freed as the next one is made, so exactly one
is outstanding at any moment. A leak like that does not walk. It PLATEAUS, and
a drift test cannot see a plateau.

The assumption that failed, named: "a leak in the load path adds the same amount
every time". A tagged allocation freed by tag on teardown does not.

So there are two bounds now - the drift and the step - and they live here rather
than inside nineteen thousand lines of shell, because a bound that cannot be run
against the numbers that beat it is a bound nobody has tested.

    zone_bounds.py BEFORE LOAD1 LOAD2 LOAD3   the two lines and the verdict
    zone_bounds.py --check                    every case, including the one
                                              that went green when it should
                                              not have

Output contract for the lane: the readable lines go to stdout as they always
did, every failure is one more line beginning "REPORT: ", and the exit code is
non-zero when there is at least one.
"""

import sys

# BOTH ENDS OF BOTH BOUNDS ARE MEASURED, NOT FELT.
#
# DRIFT: 8192, against 3707 measured across two loads (gate c21 run 3, gate
# c23). That is 2.2 times the measurement, so ordinary variation between two
# loads does not turn it red.
#
# STEP: 8192, against 2474 - and this ruler is the better of the two, because
# 2474 came back THE SAME TO THE BYTE on two gates a day apart. That is 3.3
# times the measurement, and the megabyte of mutation U is 128 times over it.
DRIFT_MAX = 8192
STEP_MAX = 8192

DRIFT_MEASURED = 3707
STEP_MEASURED = 2474


def judge(before, one, two, three):
    """The lines to print and the failures to report."""
    lines = [
        "df3: zone before the save %d, after load 1 %d, after load 2 %d, "
        "after load 3 %d bytes" % (before, one, two, three),
        "df3: zone grew %d then %d byte(s) per load" % (two - one, three - two),
        "df3: zone stepped %d byte(s) from before the save to the first load"
        % (one - before),
    ]
    bad = []

    drift = abs(three - one)
    if drift > DRIFT_MAX:
        bad.append(
            "the zone moved %d bytes between the first load and the third of "
            "the SAME save file, against a measured %d - that is what a leak "
            "which SURVIVES the teardown looks like: %d then %d then %d"
            % (drift, DRIFT_MEASURED, one, two, three))

    step = abs(one - before)
    if step > STEP_MAX:
        bad.append(
            "the zone stepped %d bytes between the reading before the save and "
            "the reading after the first load, against a measured %d on two "
            "gates a day apart - a leak that does NOT survive the teardown "
            "looks exactly like this, and the drift cannot see it because such "
            "a leak plateaus instead of walking: %d then %d"
            % (step, STEP_MEASURED, before, one))

    return lines, bad


# Every case here is four numbers a gate actually printed, except the last,
# which is constructed and says so.
CASES = [
    ("gate c21 run 3 and gate c23, the baseline",
     (109510230, 109512704, 109514558, 109516411), []),
    ("gate c23 mutation U - THE ONE THAT WENT GREEN",
     (109510266, 110561316, 110563170, 110565023), ["step"]),
    ("constructed: a leak of 1 MiB per load that survives the teardown",
     (109510230, 110561316, 111612402, 112663488), ["drift", "step"]),
    ("constructed: a drift just over the bound, with a clean first step",
     (109510230, 109512704, 109517000, 109521000), ["drift"]),
]


def main(argv):
    if "--check" in argv:
        bad = 0
        for name, nums, want in CASES:
            lines, failures = judge(*nums)
            got = []
            if any("moved" in f for f in failures):
                got.append("drift")
            if any("stepped" in f for f in failures):
                got.append("step")
            ok = got == want
            print("%-62s expected %-12s got %-12s %s"
                  % (name, ",".join(want) or "green",
                     ",".join(got) or "green", "OK" if ok else "WRONG"))
            if not ok:
                bad += 1
        if bad:
            print("%d case(s) came out wrong, so the bounds are not the bounds "
                  "this file documents" % bad, file=sys.stderr)
            return 1
        print("OK: %d case(s), and the one that beat the old lane is red here"
              % len(CASES))
        return 0

    if len(argv) != 5:
        print(__doc__)
        return 2

    lines, bad = judge(*[int(x) for x in argv[1:5]])
    for line in lines:
        print(line)
    for b in bad:
        print("REPORT: " + b)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
