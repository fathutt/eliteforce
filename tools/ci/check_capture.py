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

HOW MUCH IT LOOKS AT, because it used to end by saying it had "checked every
capturing group in tools/" and that was a claim with no number behind it. It
judges SHELL FILES ONLY, and it now prints how many files and how many groups
that came to, so the sentence can be checked rather than believed.

THE SHELL-ONLY RESTRICTION IS REAL AND IT IS NOT FREE. In python's re a "\\("
is a LITERAL parenthesis, so this pattern means something entirely different
there: let loose on tools/*.py it currently marks seven perfectly honest
regexes, all of them the "one level of nesting" idiom (?:[^()]|\\([^()]*\\))*.
The note that used to be here said four. It was four, and three of my own scans
have been added since, which is the point - an exclusion nobody measures drifts.

So the exclusion is now WATCHED rather than assumed. A non-shell file is
reported if it carries the empty-capture shape AND shells out - mentions sed,
awk, subprocess, os.system or popen - because that combination is a sed pattern
living in a python file, which is exactly the case the restriction would
silently skip. Measured today: the sed-substitution-with-a-backreference shape
(s/.../\\1/) appears in three shell files and in this file's own prose, and in
no python file at all, and none of the seven honest regexes above sits in a
file that shells out. So the watch is quiet today and will not be quiet the day
somebody writes the thing it is watching for.
"""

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
