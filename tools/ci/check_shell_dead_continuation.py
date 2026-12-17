#!/usr/bin/env python3
"""A backslash continuation followed by a comment line, which is not one.

WHAT THIS CATCHES, and it was found by running a lane rather than by reading it.

    if ! python3 "$HERE/tga_has_colour.py" \\
            # what this check is for, at length
            "$SHOT/a.tga" "$( tone 0,153,0 ):20000"; then

That reads like a command split over lines with a note in the middle. It is not.
The backslash removes the newline, so the '#' lands ON the command line and
comments out everything after it - including the rest of the spliced line. The
command therefore runs with NO ARGUMENTS. Bash then takes the following line as
a command of its own and tries to execute a .tga file, which fails with
"Permission denied"; that failure is the last status in the if-list, so the
condition is false, so the report in the else branch is never reached.

The result is a check that has never once run, inside a lane that has been green
for weeks. It cost nothing to write and it measured nothing, which is the exact
failure mode the rule "a check that has not been seen to fail is not a check"
exists to stop - except that this one could not be seen to fail even by mutating
what it looks at.

THE FIX IS A SHAPE, NOT A LINE: comments go above the command. That form cannot
splice into anything, so this whole class stops existing rather than being found
again by someone running a lane and reading its output closely.

WHAT IS NOT AN ERROR. A continuation inside a comment BLOCK - where the line
carrying the backslash is itself a comment - is documentation showing a long
command line, and there are four of those in this tree. The check looks at the
continued line, not at the line after it, so those are untouched.
"""

import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SUFFIXES = (".sh", ".bash")
SKIP_DIRS = {".git", "build", "node_modules"}


def offenders(root):
    bad = []
    checked = 0
    for base, dirs, files in os.walk(root):
        dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
        for name in files:
            if not name.endswith(SUFFIXES):
                continue
            checked += 1
            path = os.path.join(base, name)
            try:
                with open(path, encoding="utf-8", errors="replace") as fh:
                    lines = fh.read().split("\n")
            except OSError:
                continue
            for i in range(len(lines) - 1):
                line = lines[i].rstrip()
                # An escaped backslash at the end is a literal backslash, not a
                # continuation.
                if not line.endswith("\\") or line.endswith("\\\\"):
                    continue
                # The line carrying the continuation is itself a comment: this
                # is a documented command line inside a comment block.
                if line.lstrip().startswith("#"):
                    continue
                if lines[i + 1].lstrip().startswith("#"):
                    bad.append((os.path.relpath(path, root), i + 1, line.strip()))
    return bad, checked


def main():
    bad, checked = offenders(ROOT)
    if checked < 5:
        print("FAIL: only %d shell file(s) scanned (expected >= 5)" % checked)
        return 1
    if bad:
        print("FAIL: a line continuation is followed by a comment, which silently")
        print("      swallows the rest of the command. Move the comment above the")
        print("      command - see the note at the top of this file.")
        for path, lineno, text in bad:
            print("  %s:%d" % (path, lineno))
            print("      %s" % text[:100])
        return 1
    print("checked %d shell file(s); OK: no continuation is followed by a comment" % checked)
    return 0


if __name__ == "__main__":
    sys.exit(main())
