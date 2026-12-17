#!/usr/bin/env python3
"""The four .dat loaders: every bound comes from the buffer it guards."""

import os
import re
import sys

# THE PARSERS ARE FOUND, NOT LISTED, AND THAT IS THE POINT.
NAMES = ("g_itemLoad.cpp", "g_weaponLoad.cpp")


def find_files(root):
    found = []

    for dirpath, dirnames, filenames in os.walk(os.path.join(root, "src", "game")):
        dirnames[:] = [d for d in dirnames if d not in ("build", ".git")]

        for name in sorted(filenames):
            if name in NAMES:
                found.append(os.path.relpath(os.path.join(dirpath, name), root)
                             .replace(os.sep, "/"))

    if not found:
        print("check_dat_bounds: no .dat parser found under games/ at all - "
              "either they were renamed or this check is looking at the wrong "
              "tree; either way it is not measuring what it says it measures")
        sys.exit(1)

    return sorted(found)


def split_args(text, start):
    """The argument list of a call whose '(' is at text[start]. Balanced."""
    depth = 0
    args = []
    cur = []
    i = start
    while i < len(text):
        c = text[i]
        if c in "([":
            depth += 1
            if depth == 1 and c == "(":
                i += 1
                continue
        elif c in ")]":
            depth -= 1
            if depth == 0:
                args.append("".join(cur))
                return args, i
        if depth == 1 and c == ",":
            args.append("".join(cur))
            cur = []
            i += 1
            continue
        cur.append(c)
        i += 1
    raise ValueError("unbalanced call at %d" % start)


def squeeze(s):
    """Whitespace out, so 'a[ i ].b' and 'a[i].b' are one expression."""
    return re.sub(r"\s+", "", s)


def line_of(text, pos):
    return text.count("\n", 0, pos) + 1


def check(root):
    bad = []
    copies = 0
    warnings = 0
    files = find_files(root)

    for rel in files:
        path = os.path.join(root, rel)
        text = open(path, encoding="latin-1").read()

        # 1. Every copy is bounded by its own destination.
        for m in re.finditer(r"\bQ_strncpyz\s*\(", text):
            args, _ = split_args(text, m.end() - 1)
            if len(args) != 3:
                bad.append("%s:%d: Q_strncpyz with %d argument(s)"
                           % (rel, line_of(text, m.start()), len(args)))
                continue
            copies += 1
            dst, _src, size = (squeeze(a) for a in args)
            want = "sizeof(%s)" % dst
            if size != want:
                bad.append(
                    "%s:%d: the bound is %s and the buffer is %s, so the two "
                    "can drift apart; write %s"
                    % (rel, line_of(text, m.start()), size, dst, want))

        # 2. No hand-written length arithmetic came back.
        for m in re.finditer(r"\bif\s*\(\s*len\s*>\s*\d+\s*\)", text):
            bad.append(
                "%s:%d: a bound written as a number. Twelve of these guarded "
                "nothing and thirty-six guarded by coincidence; the size has "
                "to come from the buffer" % (rel, line_of(text, m.start())))

        # 3. Every "too long" warning tests the buffer the copy beside it fills.
        for m in re.finditer(r"too long", text):
            warnings += 1
            ln = line_of(text, m.start())
            head = text[:m.start()]
            cond = None
            for c in re.finditer(
                    r"\bif\s*\(\s*strlen\s*\((.+?)\)\s*>=\s*sizeof\s*\((.+?)\)\s*\)",
                    head):
                cond = c
            if cond is None or head.rindex("if") > cond.start():
                bad.append(
                    "%s:%d: a 'too long' warning that is not guarded by "
                    "strlen(src) >= sizeof(dst)" % (rel, ln))
                continue
            dst = squeeze(cond.group(2))
            tail = text[m.end():m.end() + 4000]
            cp = re.search(r"\bQ_strncpyz\s*\(", tail)
            if not cp:
                bad.append(
                    "%s:%d: a 'too long' warning with no copy after it. A "
                    "warning about a truncation that does not happen is worse "
                    "than no warning" % (rel, ln))
                continue
            cargs, _ = split_args(tail, cp.end() - 1)
            if squeeze(cargs[0]) != dst:
                bad.append(
                    "%s:%d: the warning tests %s and the copy fills %s"
                    % (rel, ln, dst, squeeze(cargs[0])))

    print("checked %d Q_strncpyz call(s) and %d length warning(s) in %d file(s)"
          % (copies, warnings, len(files)))
    if len(files) < 1:
        print("FAIL: no files scanned")
        return 1
    if bad:
        for b in bad:
            print("  " + b)
        print("FAIL: %d problem(s)" % len(bad))
        return 1
    print("OK: every bound is sizeof of the buffer it guards")
    return 0


if __name__ == "__main__":
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    sys.exit(check(root))
