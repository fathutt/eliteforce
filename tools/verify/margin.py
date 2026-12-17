#!/usr/bin/env python3
"""How far a measurement is from the bound it was judged against."""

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
