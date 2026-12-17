#!/usr/bin/env python3
"""A backslash continuation followed by a comment line, which is not one."""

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
