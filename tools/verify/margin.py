#!/usr/bin/env python3
"""How far a measurement is from the bound it was judged against.

WHY THIS EXISTS, AND IT IS NOT TIDINESS.

This bench prints the MEASUREMENT and hides the BOUND. "wanted at least 1600"
is written on the way out of a FAILING tool and nowhere else, so a green log
says what was seen and never what had to be beaten. That is exactly the half of
the report you need to tell a working check from one that cannot fail.

The tree has paid for it twice, and both finds were luck rather than method: the
goggles gate passed with about forty-three bound-widths to spare and not one of
them came from the goggles - a quarter of its box was saturated - and the first
"eight-bit path" forbid in smokegridhot could not fire at all.

So every bounded measurement prints one line, on EVERY run, green or red:

    margin: label=<what> measured=<m> min=<lo|-> max=<hi|-> slack=<x|inf>

THE SLACK IS IN WIDTHS OF THE BOUND ITSELF, |measured - bound| / |bound|. That
is dimensionless, so a run that measures levels, light, fractions and pixel
counts sorts into ONE list. The goggles numbers give 42.91 against a bound of
-8; the same goggles after the fix give 1.00 against the same bound. A ratio of
the two quantities would have said 43.9 and then 0.00 - and nought is the wrong
end of the list to be at.

A BOUND OF NOUGHT HAS NO WIDTH. The slack against it is inf unless the
measurement sits exactly on it, which is the honest reading of "at least
nothing". Pairs asked with --same sit on their bound by construction - nought
against a ceiling of nought - and that is the strictest form of check there is,
not fragility.

AND THE LINE IS PRINTED FOR THE BOUND THE CALLER PASSED, and for no other. Tools
compute more than they are asked about, and the first version of this printed
everything: the top of every ranking was quantities nobody had set out to judge.
A separate `unbounded` line is kept for a call that passed no bound at all,
because "this call judges nothing" is itself worth seeing in the ranking.

Used by the tools, read by tools/ci/margins.py.
"""

from __future__ import annotations


def _slack(measured, lo, hi):
    """Widths of the tightest bound the measurement is inside of.

    None when there is no bound at all, float('inf') when the only bound is a
    nought the measurement is not sitting on.
    """
    best = None

    for bound in (lo, hi):
        if bound is None:
            continue
        if bound == 0:
            here = 0.0 if measured == 0 else float("inf")
        else:
            here = abs(measured - bound) / abs(bound)
        if best is None or here < best:
            best = here

    return best


def say(label, measured, minimum=None, maximum=None):
    """One line about one bounded measurement. Never fails, never returns."""
    if minimum is None and maximum is None:
        print("margin: label=%s measured=%s unbounded" % (label, _fmt(measured)))
        return

    slack = _slack(float(measured), minimum, maximum)

    print("margin: label=%s measured=%s min=%s max=%s slack=%s"
          % (label, _fmt(measured),
             _fmt(minimum) if minimum is not None else "-",
             _fmt(maximum) if maximum is not None else "-",
             "inf" if slack == float("inf") else "%.4f" % slack))


def _fmt(v):
    if v is None:
        return "-"
    if isinstance(v, int):
        return str(v)
    f = float(v)
    if f == int(f) and abs(f) < 1e15:
        return str(int(f))
    return "%.4f" % f


def _selftest():
    """The four shapes the slack has, asserted rather than eyeballed."""
    assert _slack(66430, 1600, None) == (66430 - 1600) / 1600
    assert abs(_slack(66430, 1600, None) - 40.52) < 0.01

    # Two bounds: the tighter one is the answer.
    assert _slack(0.5, 0.4, 1.0) == abs(0.5 - 0.4) / 0.4

    # A bound of nought has no width.
    assert _slack(5, 0, None) == float("inf")
    assert _slack(0, None, 0) == 0.0

    # No bound at all is not a slack of nought.
    assert _slack(5, None, None) is None


_selftest()


if __name__ == "__main__":
    say("selftest", 66430, minimum=1600)
    say("selftest-zero", 0, maximum=0)
    say("selftest-none", 5)
