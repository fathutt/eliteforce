#!/usr/bin/env python3
"""How many of these pictures are actually different from each other.

Written for the lighting debug views, where the failure that matters is not a
black frame but a frame that is the SAME as the one before it. r_debugView picks
one term of the lighting instead of their sum, so a mode that never reaches the
shader, or a term that comes out constant, draws exactly what its neighbour
draws - and every single-frame check in this bench passes on it, because each
frame on its own is a perfectly good picture.

Two frames are the same here if their pixels are the same. That is stricter than
it needs to be and deliberately so: a debug view is a diagnostic, and two
diagnostics that cannot be told apart are one diagnostic.

Usage:
    tga_distinct.py [--want N] [--min N] FILE...

Prints one line per group of identical files, then the count. --want pins the
number exactly; --min asks only for a floor, which is what to use when the
grouping is known to depend on something not yet understood and the claim being
made is "these are not all one picture".
"""

from __future__ import annotations

import hashlib
import sys


def content(path: str) -> bytes:
    with open(path, "rb") as handle:
        data = handle.read()
    if len(data) < 18:
        raise SystemExit("%s: too short to be a targa" % path)
    # Past the header and any identification field. Two files written by the
    # same engine at the same size differ in nothing else, but skipping it keeps
    # the answer about pixels.
    return data[18 + data[0]:]


def main() -> int:
    want = None
    least = None
    files = []
    args = sys.argv[1:]
    i = 0
    while i < len(args):
        if args[i] == "--want":
            want = int(args[i + 1])
            i += 2
            continue
        if args[i] == "--min":
            least = int(args[i + 1])
            i += 2
            continue
        files.append(args[i])
        i += 1

    if not files:
        print("usage: tga_distinct.py [--want N] FILE...", file=sys.stderr)
        return 2

    groups: dict[str, list[str]] = {}
    for path in files:
        key = hashlib.sha256(content(path)).hexdigest()
        groups.setdefault(key, []).append(path)

    for key in sorted(groups, key=lambda k: (-len(groups[k]), groups[k][0])):
        names = [n.rsplit("/", 1)[-1] for n in groups[key]]
        if len(names) > 1:
            print("  same picture: %s" % ", ".join(sorted(names)))
        else:
            print("  on its own:   %s" % names[0])

    print("%d file(s), %d distinct picture(s)" % (len(files), len(groups)))

    if want is not None and len(groups) != want:
        print("wanted %d distinct picture(s), got %d" % (want, len(groups)),
              file=sys.stderr)
        return 1
    if least is not None and len(groups) < least:
        print("wanted at least %d distinct picture(s), got %d" % (least, len(groups)),
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
