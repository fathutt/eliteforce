#!/usr/bin/env python3
"""src/game/common is one file for two games, and this keeps it that way.

ARC-03 moves gamecode that Academy and Outcast agree on into src/game/common, where
both builds compile the same file. Three ways that can quietly stop being true,
and each is a rule here.

ONE: THE COPY COMES BACK. Somebody adds cgame/cg_localents.cpp to src/game/ja again
- by hand, by a merge, by copying a file from an older checkout - and now two
files with the same name are compiled, one of them shared and one of them not.
Nothing fails: the game builds, and edits to the shared copy simply stop
arriving. So no basename under src/game/common may also exist under src/game/ja or
src/game/jo.

TWO: THE SHARED FILE LEARNS WHICH GAME IT IS. An include that reaches sideways -
"../ja/game/g_local.h", or anything naming games/ - makes the file compile only
for the game it names, which is not sharing, it is a copy with extra steps. The
legitimate form is a directory-qualified include like "cgame/cg_local.h", which
resolves through whichever game's include path is being used.

THREE: THE FILE IS ORPHANED. A source that no CMakeLists names is compiled by
neither game, and a file that nothing compiles is a file nobody notices is
wrong. Every .cpp under src/game/common has to appear in the shared list.

FOUR: THE INCLUDE NAMES NO DIRECTORY. This rule was stated in the paragraph for
TWO from the day this checker was written - "the legitimate form is a
directory-qualified include" - and was never checked. It cost a red lane on
15 September: FxTemplate.cpp moved here still saying #include "FxScheduler.h",
which had found the copy beside it in each game's own cgame directory and from
here finds nothing, and the gate passed it.

An unqualified quoted include is always wrong in this directory, in both
directions. If the target moved here too, the spelling has to be
"cgame/FxScheduler.h" so that it misses both game trees and lands beside the
file asking for it. If the target did NOT move, the unqualified spelling is how
a shared file silently picks up one game's copy - rule TWO with no path to
notice it by. Angle-bracket includes are somebody else's headers and are left
alone.

Usage:
    tools/ci/check_game_shared.py [root]
Exit code 1 on the first rule that fails.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

SUFFIXES = {".cpp", ".c", ".h", ".hpp", ".inl"}

# An include that names a path with a game in it, or that climbs out of the
# shared tree. Both mean the file has picked a side.
SIDEWAYS = re.compile(r'^[ \t]*#[ \t]*include[ \t]*["<]([^">]*)[">]', re.MULTILINE)
# The same line, but only the quoted form - <array> is not ours to qualify.
QUOTED = re.compile(r'^[ \t]*#[ \t]*include[ \t]*"([^"]*)"', re.MULTILINE)
COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/", re.DOTALL)


def main(argv):
    root = Path(argv[1] if len(argv) > 1 else ".").resolve()
    shared = root / "src" / "game" / "common"

    if not shared.is_dir():
        # A gate that guards this directory cannot pass when it is gone.
        # It used to return 0 here, which is the one answer it must not give:
        # on the moved tree (REPO-01) it went green while checking nothing.
        print("check_game_shared: src/game/common does not exist, so this "
              "check is looking at the wrong tree")
        return 1

    files = [p for p in sorted(shared.rglob("*"))
             if p.suffix in SUFFIXES and p.is_file()]

    if not files:
        print("check_game_shared: src/game/common holds no sources - the "
              "search found nothing rather than nothing being there")
        return 1

    bad = []

    # ONE: the copy came back.
    for game in ("ja", "jo"):
        tree = root / "src" / "game" / game
        if not tree.is_dir():
            continue
        elsewhere = {p.name: p for p in tree.rglob("*")
                     if p.suffix in SUFFIXES and p.is_file()}
        for p in files:
            if p.name in elsewhere:
                bad.append("%s is shared, and src/game/%s still has a %s: %s"
                           % (p.relative_to(root), game, p.name,
                              elsewhere[p.name].relative_to(root)))

    # TWO: the shared file names a game.
    # FOUR: the shared file names no directory at all.
    for p in files:
        text = COMMENTS.sub("", p.read_text(encoding="utf-8", errors="replace"))
        for inc in SIDEWAYS.findall(text):
            if inc.startswith("..") or "src/game/" in inc or "/ja/" in inc or "/jo/" in inc:
                bad.append("%s includes %s, which names one side of the two"
                           % (p.relative_to(root), inc))
        for inc in QUOTED.findall(text):
            if "/" not in inc:
                bad.append('%s includes "%s" with no directory in it - from '
                           "src/game/common that either finds nothing or finds one "
                           'game\'s copy. Qualify it ("cgame/%s", "sim/%s", or "script/%s")'
                           % (p.relative_to(root), inc, inc, inc, inc))

    # THREE: nothing compiles it.
    lists = "\n".join((root / name).read_text(encoding="utf-8", errors="replace")
                      for name in ("CMakeLists.txt",)
                      if (root / name).is_file())
    for p in files:
        if p.suffix in (".cpp", ".c") and p.name not in lists:
            bad.append("%s is not named in the shared list in CMakeLists.txt, so "
                       "neither game compiles it" % p.relative_to(root))

    if bad:
        print("check_game_shared: src/game/common is not shared any more", file=sys.stderr)
        for line in bad:
            print("  " + line, file=sys.stderr)
        return 1

    print("checked %d file(s) under src/game/common; both games compile all of them"
          % len(files))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
