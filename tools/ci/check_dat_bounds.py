#!/usr/bin/env python3
"""The four .dat loaders: every bound comes from the buffer it guards.

WHY THIS FILE EXISTS. WEAPONS.DAT and ITEMS.DAT are read by four loaders that
between them held forty-eight hand-written bounds of the shape

    len = strlen(tokenStr);
    len++;
    if (len > 64)
    {
        len = 64;
        gi.Printf("WARNING: weaponMdl too long ...");
    }
    Q_strncpyz(weaponData[n].weaponMdl, tokenStr, len);

Thirty-six of those were safe, and safe BY COINCIDENCE: the literal 64 in the
loader happened to equal the size of the array declared in bg_public.h. Nothing
tied the two together. Shrink the array by a byte and the overflow arrives with
no compiler warning of any kind, because the loader never mentions the array's
size - it mentions a number that used to be the array's size.

The other twelve did not guard anything at all. They computed a length, clamped
it, printed "too long", and then handed the WHOLE string to G_NewString or to a
table search. The warning reported a truncation that had not happened.

So the rule here is not "the number is right". It is that THE LOADER MAY NOT
NAME A NUMBER: the third argument of every Q_strncpyz in these files has to be
sizeof of its own first argument, and the warning beside it has to test the
same buffer. That is the only form in which the bound cannot drift from the
thing it bounds - and it is also the form that catches the worse mistake, a
sizeof of the wrong buffer, which reads perfectly and is wrong in exactly the
way the literal was.

Run from the repo root, or with the root as the first argument.
"""

import os
import re
import sys

# THE PARSERS ARE FOUND, NOT LISTED, AND THAT IS THE POINT.
#
# This used to build four paths out of a format string - games/<game>/game/
# g_<kind>Load.cpp for two games and two kinds - and when g_itemLoad.cpp moved
# into src/game/common at ARC-03 this file did not fail, it CRASHED, with a
# FileNotFoundError out of open(). Worse, CI-30 did not see it coming:
# check_tool_paths.py looks for LITERAL source paths inside tools, and a path
# assembled by a format string is not a literal. A gate that guards spelled-out
# paths cannot guard computed ones.
#
# So this asks a property instead of remembering a list: every parser of an
# ext_data .dat file under games/, wherever it lives. CI-25's lesson, applied
# to a checker rather than to the code it checks.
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
