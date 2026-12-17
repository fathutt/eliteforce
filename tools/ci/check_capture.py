#!/usr/bin/env python3
"""A capture that can match nothing, in front of a greedy .*"""

import os
import re
import sys


ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCAN = os.path.join(ROOT, "tools")

# \( ... * \) where the whole body is one bracket expression or one atom with a
# star - the cases that can match the empty string.
EMPTY_CAPTURE = re.compile(r"\\\((?:\[[^\]]*\]|\\?.)\*\\\)")

# Every shell capture, empty-matching or not - only so the coverage line can
# say how many were looked at.
ANY_CAPTURE = re.compile(r"\\\(.*?\\\)")


# A file that hands a pattern to a shell. The empty-capture shape means one
# thing in a shell and another in python, so what makes it dangerous outside a
# .sh file is not the shape alone - it is the shape in a file that shells out.
SHELLS_OUT = re.compile(r"\b(?:sed|awk|subprocess|os\.system|popen)\b")


def main():
    bad = []
    smuggled = []
    shell_files = 0
    groups = 0
    skipped = 0

    for dirpath, dirnames, filenames in os.walk(SCAN):
        dirnames[:] = [d for d in dirnames
                       if d not in (".git", "__pycache__", "fixtures")]

        for name in sorted(filenames):
            path = os.path.join(dirpath, name)

            if os.path.abspath(path) == os.path.abspath(__file__):
                continue

            if not name.endswith(".sh"):
                # Not judged - but watched. See the note at the top.
                skipped += 1
                with open(path, encoding="utf-8", errors="replace") as f:
                    text = f.read()
                if SHELLS_OUT.search(text):
                    for number, line in enumerate(text.split("\n"), 1):
                        for match in EMPTY_CAPTURE.finditer(line):
                            smuggled.append((os.path.relpath(path, ROOT),
                                             number, match.group(0),
                                             line.strip()))
                continue

            shell_files += 1

            with open(path, encoding="utf-8", errors="replace") as f:
                for number, line in enumerate(f, 1):
                    groups += len(ANY_CAPTURE.findall(line))
                    for match in EMPTY_CAPTURE.finditer(line):
                        bad.append((os.path.relpath(path, ROOT), number,
                                    match.group(0), line.strip()))

    if bad:
        print("check_capture: a capture that can match NOTHING, which is how a")
        print("               reader goes blind without erroring:")

        for path, number, what, line in bad:
            print("  %s:%d  %s" % (path, number, what))
            print("      %s" % line[:120])

        print("  Write \\([0-9][0-9]*\\) instead - the same thing without the")
        print("  failure mode. See the note at the top of this file.")
        return 1

    if smuggled:
        print("check_capture: a shell capture that can match NOTHING, in a file")
        print("               this check does not judge but does watch - a sed")
        print("               pattern in a script that shells out:")

        for path, number, what, line in smuggled:
            print("  %s:%d  %s" % (path, number, what))
            print("      %s" % line[:120])

        return 1

    print("checked %d capturing group(s) in %d shell file(s); %d non-shell "
          "file(s) not judged, none of them smuggling one out to a shell"
          % (groups, shell_files, skipped))
    if shell_files < 5:
        print("FAIL: only %d shell file(s) scanned (expected >= 5)" % shell_files)
        return 1
    print("OK: none of them can match the empty string")
    return 0


if __name__ == "__main__":
    sys.exit(main())
