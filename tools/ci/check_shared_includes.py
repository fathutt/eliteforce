#!/usr/bin/env python3
"""An include inside src/game/common must name its directory.

THE THIRD TIME IN ONE EVENING, which is why this exists. Every file under
src/game/common is compiled into BOTH game modules, and each module's include
roots are its own:

    ${JODir}   ${GameSharedDir}   ${JODir}/game
    ${JADir}   ${GameSharedDir}   ${JADir}/game

so a shared file that writes #include "cg_local.h" is asking for a file that
sits beside it, and nothing sits beside it - the per-game copies are one
directory up and one across. It fails to compile, and the failure names a file
that plainly exists, which is what makes it slow to read:

    src/game/common/cgame/FxSystem.h:24:18:
      fatal error: cg_local.h: No such file or directory

Written "cgame/cg_local.h" it misses both game directories, lands on
${JODir}/cgame or ${JADir}/cgame, and each game gets its own - which is the
whole mechanism src/game/common is built on.

WHAT THIS ALSO CATCHES, and it is the reason the rule is "always qualify"
rather than "qualify when it breaks": "objectives.h" and "b_public.h" in two
shared files DID resolve, through the ${JODir}/game root, by luck. A spelling
that works because of the third root and not the second is a spelling that
stops working the day the roots are tidied.

A RELATIVE include is refused outright. "../game/wp_saber.h" resolved to the
copy beside the including file until that copy moved, and then ten of them
broke at once.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHARED = os.path.join(ROOT, "src", "game", "common")
SUFFIXES = (".h", ".cpp", ".hpp", ".c")

INCLUDE_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)


def main():
    if not os.path.isdir(SHARED):
        print("check_shared_includes: %s is not there, so this check is "
              "looking at the wrong tree" % os.path.relpath(SHARED, ROOT))
        return 1

    bad = []
    checked = 0

    for dirpath, dirnames, filenames in os.walk(SHARED):
        for name in sorted(filenames):
            if not name.endswith(SUFFIXES):
                continue

            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
            checked += 1

            with open(path, encoding="utf-8", errors="replace") as f:
                text = f.read()

            for match in INCLUDE_RE.finditer(text):
                spelling = match.group(1)
                line = text.count("\n", 0, match.start()) + 1

                if spelling.startswith("../") or spelling.startswith("./"):
                    bad.append((rel, line, spelling, "relative"))
                elif "/" not in spelling:
                    bad.append((rel, line, spelling, "unqualified"))

    if bad:
        print("check_shared_includes: an include under src/game/common does not "
              "name its directory")
        print("  Each game module has its own include roots, so a bare name "
              "asks for a file beside the shared one, and there is none.")
        for rel, line, spelling, why in bad:
            print('    %s:%d  %s  #include "%s"' % (rel, line, why, spelling))
        return 1

    if checked == 0:
        print("check_shared_includes: src/game/common holds no sources - the "
              "search found nothing rather than nothing being there")
        return 1
    print("checked %d file(s) under src/game/common" % checked)
    print("OK: every include names its directory")
    return 0


if __name__ == "__main__":
    sys.exit(main())
