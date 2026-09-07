#!/usr/bin/env python3
"""A capture that can match nothing, in front of a greedy .*

Three checks in this bench went blind on one day in September and all three
failed the same way. The shape is:

    sed -n 's/.*SOMETHING \\([0-9]*\\) WORDS.*/\\1/p'

\\([0-9]*\\) matches the EMPTY STRING quite happily, so a greedy .* in front of
it will walk straight past the number, hand back an empty capture, and the
script that reads it decides the line was not there at all. Nothing errors.
The lane says "no count at all" about a run that printed a perfectly good one,
or compares an empty string with an empty string and announces that two numbers
agree.

The three:

  - the savegame size, which stopped matching the moment a second line with the
    same prefix was added ("df3: savegame ja sets: ...") - the new line matched
    with zero digits and tail -1 preferred it;
  - the same pattern again in the gate runner, comparing "" with "" and
    reporting that the file size did not move;
  - the patch stitch count, which stopped matching when the message it reads
    grew two numbers in the middle of it.

None of these wants an empty number. None of them ever did. So the rule is
simply that a capturing group in this tree may not be able to match nothing:
write \\([0-9][0-9]*\\), which is the same thing minus the failure mode.

WHAT THIS DOES NOT CATCH, and it is the bigger half: a pattern that stops
matching because the MESSAGE changed. Nothing here can know that. What it can do
is take away the way that failure hides - an empty capture that reads as
"absent" - so the next one shows up as a pattern that matches nothing at all,
which is loud.
"""

import os
import re
import sys


ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCAN = os.path.join(ROOT, "tools")

# \( ... * \) where the whole body is one bracket expression or one atom with a
# star - the cases that can match the empty string.
EMPTY_CAPTURE = re.compile(r"\\\((?:\[[^\]]*\]|\\?.)\*\\\)")


def main():
    bad = []

    for dirpath, dirnames, filenames in os.walk(SCAN):
        dirnames[:] = [d for d in dirnames
                       if d not in (".git", "__pycache__", "fixtures")]

        for name in sorted(filenames):
            # SHELL ONLY. In python's re a "\\(" is a LITERAL parenthesis and
            # the groups are bare "(...)", so this pattern means nothing there
            # and matches four honest regexes if it is let loose on them.
            if not name.endswith(".sh"):
                continue

            path = os.path.join(dirpath, name)

            if os.path.abspath(path) == os.path.abspath(__file__):
                continue

            with open(path, encoding="utf-8", errors="replace") as f:
                for number, line in enumerate(f, 1):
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

    print("checked every capturing group in tools/")
    print("OK: none of them can match the empty string")
    return 0


if __name__ == "__main__":
    sys.exit(main())
