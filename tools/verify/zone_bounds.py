#!/usr/bin/env python3
"""The two bounds on four zone readings, in one place that can be RUN."""

import sys

# BOTH ENDS OF BOTH BOUNDS ARE MEASURED, NOT FELT.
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
