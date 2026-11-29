#!/usr/bin/env python3
"""Our file and folder names are snake_case, lower case, no hyphens (REPO-LAYOUT section 3).

The reason is two operating systems. On Linux Foo.h and foo.h are two files; on
NTFS they are one, and a checkout silently writes the second over the first -
check_case_collisions.py catches the pair once it exists, this keeps the
spellings that make pairs possible from coming back. It checks every component
of every tracked path outside third_party/ (whose names are the original's, so
that the next update can still be compared with its source).

A name passes if it is ^[a-z0-9_.]+$, or is one a tool or a convention demands
(ALLOWED below, each with its reason - our own convenience is not a reason).
Everything else must be in tools/ci/names_baseline.txt, which exists for the
move and ONLY SHRINKS: a listed path that now passes, or no longer exists, is a
failure too, so an entry cannot outlive its reason. What is in it today is
Raven's names (FX_*, AI_*, G2_*, CBounds.h - the open question of section 3, until the
owner decides) and fixtures that carry a retail file's name.

Usage:
    tools/ci/check_names.py [root]
"""

import os
import re
import subprocess
import sys

GOOD = re.compile(r"^[a-z0-9_.]+$")

# name -> why it may be spelled that way
ALLOWED = {
    "CMakeLists.txt": "CMake looks for exactly this name",
    "README.md": "the forge renders exactly this name",
    "LICENSE": "the forge and packagers look for exactly this name",
    "CREDITS.md": "convention shared with DF1 and DF2 (REPO-LAYOUT section 3)",
    "LICENSE_1_0.txt": "the Boost Software License's own file name",
}
PATTERNS = [
    (re.compile(r"^Find[A-Za-z0-9]+\.cmake$"), "find_package() looks for Find<Package>.cmake"),
    (re.compile(r"^\.[a-z0-9_.-]+$"), "dot files and folders are named by their tools (section 1)"),
    (re.compile(r"^[a-z0-9_]+(-[a-z0-9_]+)+\.cmake$"), "a toolchain file is named by its target triplet"),
]
TRIPLET_DIR = "cmake/toolchains/"


def tracked(root):
    out = subprocess.run(["git", "-C", root, "ls-files", "-z"], check=True,
                         capture_output=True, text=True).stdout
    return [p for p in out.split("\0") if p]


def bad_component(path):
    for i, part in enumerate(path.split("/")):
        if GOOD.match(part) or part in ALLOWED:
            continue
        ok = False
        for rx, _why in PATTERNS:
            if rx.match(part):
                # the triplet shape is only a reason inside cmake/toolchains
                if "triplet" in _why and not path.startswith(TRIPLET_DIR):
                    continue
                ok = True
                break
        if not ok:
            return part
    return None


def main(argv):
    root = os.path.abspath(argv[1] if len(argv) > 1 else ".")
    base_file = os.path.join(root, "tools", "ci", "names_baseline.txt")
    # third_party/ keeps upstream names; tasks/ is checked by tools/registry/taskops.py
    # (uppercase task IDs and hyphenated epic folders, OPS-06) + check_case_collisions.py.
    paths = [p for p in tracked(root)
             if not p.startswith(("third_party/", "tasks/"))]
    if not paths:
        print("check_names: no tracked path outside third_party/ - this is not "
              "the tree", file=sys.stderr)
        return 2
    try:
        listed = [l.strip() for l in open(base_file, encoding="utf-8")
                  if l.strip() and not l.startswith("#")]
    except OSError:
        print("check_names: %s is missing" % base_file, file=sys.stderr)
        return 2
    baseline = set(listed)
    have = set(paths)
    bad = {}
    for p in paths:
        c = bad_component(p)
        if c:
            bad[p] = c

    new = sorted(p for p in bad if p not in baseline)
    gone = sorted(p for p in baseline if p not in have)
    fixed = sorted(p for p in baseline if p in have and p not in bad)
    dup = len(listed) - len(baseline)

    if new or gone or fixed or dup:
        print("check_names: names outside REPO-LAYOUT section 3", file=sys.stderr)
        for p in new:
            print("  %s: '%s' is not snake_case - rename it, or say in ALLOWED "
                  "which tool demands it" % (p, bad[p]), file=sys.stderr)
        for p in gone:
            print("  %s: in the baseline but not in the tree - take it out"
                  % p, file=sys.stderr)
        for p in fixed:
            print("  %s: passes now - take it out of the baseline, it only shrinks"
                  % p, file=sys.stderr)
        if dup:
            print("  the baseline lists %d path(s) twice" % dup, file=sys.stderr)
        return 1

    by_tool = sum(1 for p in paths if p not in bad and
                  any(not GOOD.match(part) for part in p.split("/")))
    print("checked %d path(s): %d named as a tool demands, %d in the baseline, "
          "the rest snake_case" % (len(paths), by_tool, len(baseline)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
