#!/usr/bin/env python3
"""A pointer in a saved struct that the save table does not convert.

The source asks for this check in so many words. Above gNPC_t, in both games:

    // NOTE!!!  If you add any ptr fields into this structure could you please
    // tell me so I can update the load/save code?  so far the only things I've
    // got to cope with are a bunch of gentity_t*'s, but tell me if any more get
    // added -slc

Somebody added one and did not tell him. gNPC_t::watchTarget is a gentity_t*,
it is written to the save as an int32_t, and it is absent from savefields_gNPC
in the Outcast line - so on a 64-bit build the pointer is truncated on save and
is garbage on load. Academy's table has it; Outcast's does not. Found in
JACoders/OpenJK#1309, which has been open since December 2025.

A note asking a human to remember is not a check. This is the check.

HOW IT WORKS, and it keeps no table of its own on purpose. fields.h says which
struct each offset macro belongs to:

    #define NPCOFS(x)     offsetof(gNPC_t, x)
    #define strNPCOFS(x)  #x,NPCOFS(x)

so the pairing between savefields_gNPC and gNPC_t is read out of the source
rather than written down here and kept in step by hand - which is the failure
mode of every hand-kept pairing. Aliases are followed both ways: a table macro
may go through another macro (strVHICOFS -> VHOFS -> Vehicle_t), and a struct
name may be a typedef of a tag (gentity_t -> struct gentity_s) or an alias of a
template instance (gclient_t = GClientBase<saberInfo_t>).

A STRUCT THAT CANNOT BE FOUND IS AN ERROR, not a skip. A checker that quietly
passes over what it fails to parse is a checker that a rename switches off.

WHY A BASELINE. Not every pointer belongs in a save: gentity_t::fxFile is set
from the entity string at spawn and turned into an index there. Those are
deliberate and are written down in savefields_baseline.txt with the reason. The
file MAY SHRINK AND MAY NEVER GROW, like badbsp_baseline.txt and
guards_baseline.txt.

AND IT DID SHRINK. level_locals_t::clients was in it, with "restored by hand
after the read" as its reason. That was true and it was not enough: the
omission still put the bottom half of a live heap address into every save file,
and made one game state saved twice into two different files. It is
{strLLOFS(clients), F_NULL} in both tables now. A reason that explains why
nothing BREAKS is not a reason to write an address into a file.

    check_savefields.py <root>            check against the baseline
    check_savefields.py <root> --update   rewrite the baseline
    check_savefields.py <root> --list     print every table and its pointers
"""

import os
import re
import sys

BASELINE = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                        "savefields_baseline.txt")

GAMES = ("jo", "ja")


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def braced_body(src, start):
    """The text between the brace at start-1 and its match."""
    depth = 1
    i = start
    while i < len(src) and depth:
        if src[i] == "{":
            depth += 1
        elif src[i] == "}":
            depth -= 1
        i += 1
    return src[start:i]


def headers(root):
    out = []
    for dirpath, _dirs, names in os.walk(root):
        for name in sorted(names):
            if name.endswith((".h", ".hpp")):
                out.append(os.path.join(dirpath, name))
    return out


def offset_macros(fields_h):
    """NPCOFS -> gNPC_t, and strNPCOFS -> NPCOFS."""
    src = open(fields_h, encoding="utf-8", errors="replace").read()
    direct = {}
    for m in re.finditer(r"#\s*define\s+(\w+)\s*\(\s*x\s*\)\s*"
                         r"offsetof\s*\(\s*(\w+)\s*,", src):
        direct[m.group(1)] = m.group(2)
    alias = {}
    for m in re.finditer(r"#\s*define\s+(\w+)\s*\(\s*x\s*\)\s*"
                         r"#x\s*,\s*(\w+)\s*\(\s*x\s*\)", src):
        alias[m.group(1)] = m.group(2)
    return direct, alias


def struct_names(paths, name):
    """Every tag this name could be defined under."""
    tags = {name}
    for path in paths:
        src = open(path, encoding="utf-8", errors="replace").read()
        for m in re.finditer(r"typedef\s+struct\s+(\w+)\s+%s\s*;"
                             % re.escape(name), src):
            tags.add(m.group(1))
        # using gclient_t = GClientBase<saberInfo_t>;
        for m in re.finditer(r"using\s+%s\s*=\s*(\w+)\s*[<;]"
                             % re.escape(name), src):
            tags.add(m.group(1))
        for m in re.finditer(r"typedef\s+(\w+)\s*<[^>]*>\s*%s\s*;"
                             % re.escape(name), src):
            tags.add(m.group(1))
    return tags


def find_struct(paths, name):
    tags = struct_names(paths, name)
    for path in paths:
        src = open(path, encoding="utf-8", errors="replace").read()
        for tag in sorted(tags):
            m = re.search(r"(?:class|struct)\s+%s\b[^;{]*\{" % re.escape(tag),
                          src)
            if m:
                return path, braced_body(src, m.end())
        for m in re.finditer(r"typedef\s+struct\s+\w*\s*\{", src):
            body = braced_body(src, m.end())
            tail = src[m.end() + len(body):m.end() + len(body) + 160]
            if re.match(r"\s*%s\s*;" % re.escape(name), tail):
                return path, body
    return None, None


def pointer_fields(body):
    """Plain pointer members, one per line, which is how this codebase writes
    them. Anything with a bracket is a call or a function pointer and is not a
    field we could name in a table."""
    out = []
    for line in strip_comments(body).split("\n"):
        text = line.strip()
        if not text or text.startswith("#") or "(" in text:
            continue
        m = re.match(r"^(?:const\s+)?([A-Za-z_]\w*)\s*\*\s*(\w+)\s*;", text)
        if m:
            out.append((m.group(2), m.group(1)))
    return out


def collect(root):
    found = []
    errors = []
    for game in GAMES:
        gameroot = os.path.join(root, "src", "game", game)
        # fields.h may live in the game's own tree or, once ARC-96 shared it, in
        # src/game/common. Look in both, in the order the compiler does: the game's
        # own include root comes first, src/game/common second. A check that knows
        # only one of those paths goes blind the day the file moves, which is
        # exactly what happened to check_console_vocab and what it was taught out
        # of - find the file, do not assume where it sleeps.
        fields_h = None
        for candidate in (os.path.join(gameroot, "game", "fields.h"),
                          os.path.join(root, "src", "game", "common", "game", "fields.h")):
            if os.path.exists(candidate):
                fields_h = candidate
                break
        savegame = None
        for candidate in (os.path.join(gameroot, "game", "g_savegame.cpp"),
                          os.path.join(root, "src", "game", "common", "game", "g_savegame.cpp")):
            if os.path.exists(candidate):
                savegame = candidate
                break
        if fields_h is None or savegame is None:
            errors.append("%s: no fields.h or g_savegame.cpp on either include root"
                          % game)
            continue

        direct, alias = offset_macros(fields_h)
        # The game's own headers first, then src/game/common's, which is the order
        # the compiler searches. Vehicle_t lives in the shared tree since the
        # vehicle code became both games'.
        paths = headers(gameroot) + headers(os.path.join(root, "src", "game", "common"))
        src = open(savegame, encoding="utf-8", errors="replace").read()

        tables = list(re.finditer(r"savefields_(\w+)\s*\[\s*\]\s*=\s*\{"
                                  r"(.*?)\n\}\s*;", src, re.S))
        if not tables:
            errors.append("%s: no savefields_* table parsed at all" % game)
            continue

        for table in tables:
            tname, body = table.group(1), table.group(2)
            listed = set()
            macros = set()
            for line in body.split("\n"):
                text = line.strip()
                m = re.search(r"(\w*OFS)\(\s*(\w+)\s*\)", text)
                if not m or text.startswith("//"):
                    continue
                listed.add(m.group(2))
                macros.add(m.group(1))
            if len(macros) != 1:
                errors.append("%s: savefields_%s names %d offset macros (%s); "
                              "one table, one struct"
                              % (game, tname, len(macros),
                                 ", ".join(sorted(macros)) or "none"))
                continue
            macro = macros.pop()
            struct = direct.get(macro) or direct.get(alias.get(macro, ""))
            if not struct:
                errors.append("%s: savefields_%s uses %s, which fields.h does "
                              "not tie to a struct" % (game, tname, macro))
                continue
            _path, sbody = find_struct(paths, struct)
            if sbody is None:
                errors.append("%s: savefields_%s converts %s, and no definition "
                              "of %s was found under %s"
                              % (game, tname, struct, struct, gameroot))
                continue
            for name, kind in pointer_fields(sbody):
                if name not in listed:
                    found.append("%s savefields_%s %s %s %s*"
                                 % (game, tname, struct, name, kind))
    return sorted(found), errors


def read_baseline():
    if not os.path.exists(BASELINE):
        return []
    out = []
    for line in open(BASELINE, encoding="utf-8"):
        line = line.split("#", 1)[0].strip()
        if line:
            out.append(line)
    return sorted(out)


def main(argv):
    root = argv[1] if len(argv) > 1 else "."
    found, errors = collect(root)

    if errors:
        print("check_savefields could not read part of the save tables, and "
              "that is a failure rather than a skip:", file=sys.stderr)
        for line in errors:
            print("  %s" % line, file=sys.stderr)
        return 1

    if "--list" in argv:
        for line in found:
            print(line)
        return 0

    if "--update" in argv:
        with open(BASELINE, "w", encoding="utf-8") as handle:
            handle.write(
                "# Pointer members of a saved struct that its savefields_ table\n"
                "# does not convert. See check_savefields.py. Every line here is\n"
                "# a DELIBERATE omission and should say why; THIS LIST MAY SHRINK\n"
                "# AND MAY NEVER GROW.\n"
                "#\n"
                "# game  table  struct  field  type\n")
            for line in found:
                handle.write(line + "\n")
        print("wrote %d line(s) to %s" % (len(found), BASELINE))
        return 0

    baseline = read_baseline()
    new = [line for line in found if line not in baseline]
    gone = [line for line in baseline if line not in found]

    if new:
        print("a pointer in a saved struct is not converted by its save table:",
              file=sys.stderr)
        for line in new:
            print("  %s" % line, file=sys.stderr)
        print("", file=sys.stderr)
        print("On a 64-bit build the field is written through a 32-bit slot, so "
              "it is truncated on save and garbage on load. Add it to the table, "
              "or - if the pointer is rebuilt rather than restored - say so in "
              "savefields_baseline.txt with check_savefields.py --update.",
              file=sys.stderr)
        return 1

    if gone:
        print("%d baseline entry(s) no longer present - run "
              "check_savefields.py --update:" % len(gone))
        for line in gone:
            print("  %s" % line)

    print("checked %d save table(s) worth of pointers against the baseline"
          % len(GAMES))
    print("OK: every pointer in a saved struct is either converted or declared")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
