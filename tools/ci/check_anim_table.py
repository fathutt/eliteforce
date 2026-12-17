#!/usr/bin/env python3
"""The animation table is a LIST, not an array indexed by the enumerator.

animTableOutcast and animTableAcademy are stringID_table_t[MAX_ANIMATIONS+1],
filled with one {name, id} entry per animation and terminated by a null name.
GetIDForString and GetStringForID walk them and compare; neither assumes the
entry's position means anything.

Plenty of code did assume it:

    Com_Printf( "anim = %s\n", animTableOutcast[pm->ps->torsoAnim].name );

That is correct exactly while the table is DENSE and IN ENUM ORDER. Both hold
today because each game's table lists every one of its own animations in the
order they are declared. Neither survives ARC-03: the day the two anims.h
become one union, Outcast's table still holds only Outcast's 1226 entries while
the enumerators run to about 1850, so entry k stops being animation k. The
reads slide onto the wrong row, and past the filled part they find the
terminator's null name and hand it to %s.

Seventeen such reads existed when this was written and all of them were inside
a Com_Printf or gi.Printf, which is why nothing ever noticed: a debug line
prints the wrong animation name and the game carries on.

THE RULE: no source may subscript an animation table and take a field from the
result. Use Anim_NameForID( DF3_ANIM_TABLE, id ), which walks like every other
reader and never returns NULL. Declaring the array is naturally still allowed -
that is what a stringID_table_t[MAX_ANIMATIONS+1] is - and so is the definition
in animtable.cpp.

Usage:
    tools/ci/check_anim_table.py [root]
Exit code 1 on the first offending read.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

SUFFIXES = {".cpp", ".c", ".h", ".hpp", ".inl"}
COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.DOTALL)

# Subscript the table and take a field from it. The declaration
# "animTableOutcast [MAX_ANIMATIONS+1];" has no field access after it and is
# therefore not matched - which is the distinction the first count of these
# missed, reporting 24 where the honest number was 17.
READ = re.compile(
    r"\b(animTable(?:Outcast|Academy)|DF3_ANIM_TABLE)\s*\[[^;]*?\]\s*\.")


def keep_lines(match):
    return re.sub(r"[^\n]", " ", match.group(0))


def main(argv):
    root = Path(argv[1] if len(argv) > 1 else ".").resolve()
    bad = []
    checked = 0

    for path in sorted(root.rglob("*")):
        if ".git" in path.parts or not path.is_file():
            continue
        if path.suffix not in SUFFIXES:
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        if "animTable" not in text and "DF3_ANIM_TABLE" not in text:
            continue
        checked += 1
        masked = COMMENT.sub(keep_lines, text)
        lines = text.splitlines()
        for m in READ.finditer(masked):
            no = masked[:m.start()].count("\n") + 1
            bad.append("%s:%d: %s"
                       % (path.relative_to(root), no,
                          lines[no - 1].strip()[:120]))

    if bad:
        print("check_anim_table: the animation table is subscripted by an "
              "enumerator", file=sys.stderr)
        for line in bad:
            print("  " + line, file=sys.stderr)
        print("  use Anim_NameForID( DF3_ANIM_TABLE, id ) instead",
              file=sys.stderr)
        return 1

    if checked < 5:
        print("check_anim_table: only %d file(s) scanned (expected >= 5)" % checked,
              file=sys.stderr)
        return 1

    print("checked %d file(s) naming an animation table; none subscripts it"
          % checked)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
