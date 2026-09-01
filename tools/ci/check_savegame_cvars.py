#!/usr/bin/env python3
"""Every CVAR_SAVEGAME name, checked against a list that is edited on purpose.

WHY A NAME IS NOT A DETAIL HERE.

sv_savegame.cpp writes every cvar carrying CVAR_SAVEGAME into the save file by
name, and reads them back by name.  A save is therefore a promise about a set of
strings: a build where one of those names is not created cannot read a save
written by a build where it was.  Nothing in the compiler or the linker knows
that, and nothing in a running game says so - the value simply comes back as the
default and the character is somebody else.

The list below is what the promise currently is.  Renaming or deleting one of
these is a decision about save compatibility and has to look like a decision,
which is what editing this file makes it.  Adding one is cheaper - old saves
just do not carry it - but it still belongs here so that the set is readable in
one place.

Nineteen of these were created by code/ui, which has now been removed.  That is
what made this worth writing: deleting the old interface without noticing them
would have broken every existing save, silently, in a commit about menus.  It
did not, and this is why.
"""

import re
import sys
from pathlib import Path

# A build tree beside the source is not the source. .gitignore says "/build*/",
# so the directory is called build, or build-msvc, or build-san; what is inside
# it is fetched dependencies with their own rules and their own upstream. A
# prefix rather than a name, because the name is not fixed - and this was found
# by a full sweep on a machine that has one and a sandbox that does not.
IGNORED_PREFIXES = ("build", "cmake-build", "third_party", ".git", "out",
                    "node_modules", "__pycache__")


def in_build_tree(path, root) -> bool:
    rel = path.relative_to(root)
    return any(part.startswith(IGNORED_PREFIXES) for part in rel.parts[:-1])



# The set as it stands. Sorted, one per line, so a diff reads as a sentence.
EXPECTED = {
    "g_char_color_blue",
    "g_char_color_green",
    "g_char_color_red",
    "g_char_model",
    # Outcast's force loadout as a floor rather than an assignment. In the save
    # because a person who turned it on has a character whose levels only make
    # sense with it on: loading that save with it off would let the next map's
    # start script write those levels back down.
    "g_forceManual",
    "g_char_skin_head",
    "g_char_skin_legs",
    "g_char_skin_torso",
    "g_gravity",
    "g_saber",
    "g_saber2",
    "g_saber2_color",
    "g_saber_color",
    "g_saber_type",
    "g_spskill",
    "handicap",
    "sex",
    "snd",
    "tier_storyinfo",
    "tiers_complete",
    "ui_forcepower_inc",
    "ui_prisonerobj_currtotal",
    "ui_prisonerobj_maxtotal",
    "ui_prisonerobj_mintotal",
}

# The registration calls this tree actually uses. Both games register through
# their own name for the same engine call, and the interface used a function
# pointer with a third name again; all of them take the cvar's name first.
CALL = re.compile(
    r"(?:Cvar_Register|Cvar_Get|gi\.cvar|cgi_Cvar_Get|trap_Cvar_Register)"
    r"\s*\(([^;]*?)\)\s*;",
    re.S,
)
FIRST_STRING = re.compile(r'"([^"]*)"')


def scan(root: Path):
    """Names registered with CVAR_SAVEGAME, and where each one is."""
    found = {}

    for path in sorted(root.rglob("*")):
        if path.suffix not in (".cpp", ".c"):
            continue
        if in_build_tree(path, root):
            continue

        rel = path.relative_to(root)
        text = path.read_text(encoding="utf-8", errors="replace")

        for match in CALL.finditer(text):
            body = match.group(1)
            if "CVAR_SAVEGAME" not in body:
                continue

            name = FIRST_STRING.search(body)
            if not name:
                # A registration whose name is not a literal. There are none
                # today; if one appears it has to be listed by hand, and saying
                # so is better than passing over it.
                line = text.count("\n", 0, match.start()) + 1
                print(
                    f"{rel}:{line}: a CVAR_SAVEGAME registration whose name is "
                    f"not a literal - add it to EXPECTED by hand",
                    file=sys.stderr,
                )
                continue

            line = text.count("\n", 0, match.start()) + 1
            found.setdefault(name.group(1), f"{rel}:{line}")

    return found


def main() -> int:
    root = Path(__file__).resolve().parents[2]
    found = scan(root)

    missing = sorted(EXPECTED - set(found))
    extra = sorted(set(found) - EXPECTED)

    if not missing and not extra:
        print(f"savegame cvars: {len(found)} name(s), all accounted for")
        return 0

    for name in missing:
        print(
            f"ERROR: no build-time registration of CVAR_SAVEGAME cvar "
            f'"{name}". A save written by any earlier build carries it, and '
            f"this build would read the default instead. If the name is meant "
            f"to go, take it out of EXPECTED in {Path(__file__).name} in the "
            f"same commit and say in the message what happens to old saves.",
            file=sys.stderr,
        )

    for name in extra:
        print(
            f'ERROR: new CVAR_SAVEGAME cvar "{name}" at {found[name]} is not '
            f"in EXPECTED. Adding one is cheap - old saves simply do not carry "
            f"it - but the set belongs in one readable place, so add it there.",
            file=sys.stderr,
        )

    return 1


if __name__ == "__main__":
    sys.exit(main())
