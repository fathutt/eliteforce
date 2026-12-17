#!/usr/bin/env python3
"""The saved-game format changed and the version number did not."""

import hashlib
import os
import re
import sys


ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BASELINE = os.path.join(ROOT, "tools", "ci", "saveformat_baseline.txt")

# Which recipe computed the digest in the baseline. It is written into the file
# so that changing the recipe is a visible, deliberate act rather than a silent
# one - see --algorithm-change in main().
ALGORITHM = "per-game-v6"

# Macros whose integer value sets the byte size of fixed char[] arrays written
# directly by sg_export / sg_import (e.g. char g2MarksShader[MAX_QPATH]).
# Hashing the macro definitions catches width bumps such as FMT-20 MAX_QPATH 64->256.
ARCHIVED_MACROS = (
    "MAX_QPATH",
    "MAX_PARM_STRING_LENGTH",
)
ARCHIVED_MACRO_RE = re.compile(
    r"^\s*#\s*define\s+(" + "|".join(ARCHIVED_MACROS) + r")\s+([^\s]+)",
    re.MULTILINE,
)

# AN ENUM WHOSE VALUE IS WRITTEN BY AN sg_export.
ARCHIVED_ENUMS = (
    "thinkFunc_t", "clThinkFunc_t", "reachedFunc_t", "blockedFunc_t",
    "touchFunc_t", "useFunc_t", "painFunc_t", "dieFunc_t",
    "animNumber_t", "entityType_t", "entity_event_t",
)

# THIS LIST IS A LIST, AND THAT IS THE DEFECT.

VERSION_FILE = os.path.join("src", "server", "sv_savegame.cpp")
VERSION_RE = re.compile(
    r"DF3_SAVE_FORMAT_VERSION\s*=\s*(\d+)\s*;")

# The three files this list used to name by hand. They are kept only so that a
# tree which somehow has none of them still fails loudly rather than passing on
# an empty set; the drivers actually hashed are DISCOVERED - see drivers_in().
DRIVERS_EXPECTED = [
    os.path.join("src", "server", "sv_savegame.cpp"),
    os.path.join("src", "game", "common", "sim", "g_savegame.cpp"),
]

SEARCH_DIRS = ["src"]   # REPO-01: was code, games, shared
SUFFIXES = (".h", ".cpp", ".hpp", ".c")

BODY_RE = re.compile(r"\bsg_(?:export|import)\s*\(")

# The START of a chunk call. What follows is taken by balancing parentheses,
# NOT by taking the rest of the line - see chunk_calls_in().
CHUNK_RE = re.compile(r"\b(?:read|write)_chunk\b")


def strip_comments(text):
    """Comments and string literals out, so wording is free and code is not."""
    out = []
    i = 0
    n = len(text)

    while i < n:
        c = text[i]

        if c == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                i += 1
            i += 2
        elif c == "\"":
            # A string literal's CONTENTS are wording - an error message, a
            # cvar name - so they go, the same as a comment.
            out.append(c)
            i += 1
            while i < n and text[i] != "\"":
                if text[i] == "\\":
                    i += 1
                i += 1
            i += 1
            out.append("\"")
        elif c == "'":
            # A CHARACTER literal is never wording. It is how every chunk name
            # in this tree is spelled - INT_ID('T','M','I','D') - and until
            # 14 September this function erased it along with the strings, so
            # the check that says it hashes "where the chunk names live" could
            # not tell TSLN from TMID. Kept now, contents and all. CI-25.
            out.append(c)
            i += 1
            while i < n and text[i] != "'":
                if text[i] == "\\":
                    out.append(text[i])
                    i += 1
                if i < n:
                    out.append(text[i])
                    i += 1
            i += 1
            out.append("'")
        else:
            out.append(c)
            i += 1

    return "".join(out)


def normalise(text):
    return re.sub(r"\s+", " ", text).strip()


def chunk_calls_in(text):
    """Every read_chunk/write_chunk CALL, whole, by balancing parentheses.

    It used to be "every line containing read_chunk or write_chunk", and that
    was the hole this check had all along. Every one of these calls in this
    tree is written across several lines:

        saved_game.write_chunk(
            INT_ID('T', 'M', 'I', 'D'),
            timerID,
            length);

    so the line that holds the name of the call does not hold the NAME OF THE
    CHUNK, and renaming a chunk moved nothing. The docstring at the top of this
    file has claimed since the day it was written that it hashes "where the
    ORDER and the chunk names live". It hashed the order. CI-25.
    """
    found = []

    for match in CHUNK_RE.finditer(text):
        open_paren = text.find("(", match.end())

        if open_paren < 0:
            continue

        depth = 0
        i = open_paren

        while i < len(text):
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1

                if depth == 0:
                    break

            i += 1

        if depth != 0:
            continue

        found.append(normalise(text[match.start():i + 1]))

    return found


def bodies_in(text):
    """Every sg_export/sg_import body, by matching braces from its signature."""
    found = []

    for match in BODY_RE.finditer(text):
        brace = text.find("{", match.end())

        if brace < 0:
            continue

        depth = 0
        i = brace

        while i < len(text):
            if text[i] == "{":
                depth += 1
            elif text[i] == "}":
                depth -= 1

                if depth == 0:
                    found.append(normalise(text[match.start():i + 1]))
                    break

            i += 1

    return found


ENUM_NAME_RE = re.compile(
    r"^[ \t]*([A-Za-z_][A-Za-z0-9_]*)[ \t]*(?:=[^,\n]*)?,", re.M)


def archived_enums_in(text):
    """The enumerator ORDER of every archived enum this file declares.

    Order is the whole point: these are written to disk as their numeric value,
    so inserting a name anywhere but the end repoints every save after it.
    """
    parts = []

    for enum in ARCHIVED_ENUMS:
        marker = "} %s;" % enum
        end = text.find(marker)

        if end < 0:
            continue

        start = text.rfind("typedef enum", 0, end)

        if start < 0:
            continue

        names = ENUM_NAME_RE.findall(text[start:end])
        parts.append("enum %s: %s" % (enum, ",".join(names)))

    return parts


ARCHIVED_ARG_RE = re.compile(
    r"\b(?:read|write)\s*<[^>]*>\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)")

# A declaration line: a type, then one or more declarators, then a semicolon.
# The whitespace after the type is required UNLESS a pointer star follows it,
# because this tree writes both "char *classname;" and "gentity_t* jumpTarget;".
# Without that exception the second form was invisible - found by measuring the
# extractor against the names it was supposed to cover, which is rule 24.
ARCHIVED_DECL_RE = re.compile(
    r"^(?P<type>(?:(?:const|unsigned|signed|static|mutable|volatile|struct"
    r"|class|enum)\s+)*[A-Za-z_][A-Za-z0-9_:]*(?:\s*<[^;]*>)?)"
    r"(?:\s+|\s*(?=[\*&]))(?P<decls>[\*&\s]*[A-Za-z_][^;]*);$")

ARCHIVED_DECLARATOR_RE = re.compile(
    r"^(?P<ptr>[\*&\s]*)(?P<name>[A-Za-z_][A-Za-z0-9_]*)"
    r"(?P<arr>(?:\s*\[[^\]]*\])*)$")

# Statement keywords that would otherwise read as a type. "return weaponModel;"
# has the shape of a declaration and is not one.
NOT_A_TYPE = frozenset((
    "return", "delete", "throw", "case", "goto", "using", "typedef",
    "else", "new", "do", "break", "continue",
))


def archived_fields_in(text):
    """The DECLARATION of every field an archiver in this file names.

    THE HOLE THIS CLOSES, found 15 September by ARC-86. Outcast's gentity_t
    carried one weapon model handle and Academy carries an array of two; the
    shared sabre loader indexes it, so Outcast's scalar became an array. The
    save grew four bytes per entity. The archiver line did not change by one
    character - it says saved_game.write<int32_t>(weaponModel) before and
    after - so hashing archiver bodies could not see it, and this check said
    the format had not moved while the version had.

    It is the third time this check measured the thing it named instead of the
    thing it promised: CI-25 (the chunk NAMES were not on the line it hashed),
    the ARCHIVED_ENUMS hole (the VALUE written lives in the enum), and now the
    WIDTH and ARITY of the field, which live in its declaration.

    Scope is deliberately the same file: in this tree every struct that
    archives itself declares its fields beside the archiver - measured, all
    twenty-one files that hold an sg_export do. Four names remain uncovered
    tree-wide and are named here rather than assumed away: bolt_count,
    bone_count, model_count and surface_count in src/render/vulkan/G2_misc.cpp are
    local counters inside a function, not fields, and have no declaration to
    hash.

    What it over-covers, said plainly: a name archived in one struct and reused
    in another struct in the same file is hashed for both. jo's weaponModel is
    exactly that - gentity_s has it and the cgame weaponInfo_t has its own. So
    a change to the second one demands a version bump it does not deserve. The
    error goes the safe way, and a version bumped for nothing costs a sentence
    in sv_savegame.cpp; a format changed for nothing costs a player their save.
    """
    names = set()

    for body in bodies_in(text):
        names.update(ARCHIVED_ARG_RE.findall(body))

    if not names:
        return []

    found = set()

    for raw in text.splitlines():
        line = raw.strip()

        if not line.endswith(";"):
            continue

        match = ARCHIVED_DECL_RE.match(line)

        if not match or match.group("type") in NOT_A_TYPE:
            continue

        for declarator in match.group("decls").split(","):
            parsed = ARCHIVED_DECLARATOR_RE.match(declarator.strip())

            if not parsed or parsed.group("name") not in names:
                continue

            found.add(normalise("field %s %s%s%s" % (
                match.group("type"), parsed.group("ptr").strip(),
                parsed.group("name"), parsed.group("arr"))))

    return sorted(found)


def collect():
    """Returns (digest, per-file digests) - the second is for naming what moved."""
    per_file = {}
    drivers_seen = set()

    for base in SEARCH_DIRS:
        root = os.path.join(ROOT, base)

        if not os.path.isdir(root):
            continue

        for dirpath, dirnames, filenames in os.walk(root):
            dirnames[:] = [d for d in dirnames
                           if d not in ("third_party", "build", ".git")]

            for name in sorted(filenames):
                if not name.endswith(SUFFIXES):
                    continue

                path = os.path.join(dirpath, name)
                rel = os.path.relpath(path, ROOT)

                with open(path, encoding="utf-8", errors="replace") as f:
                    text = strip_comments(f.read())

                parts = bodies_in(text)

                # ...and the ORDER of any enum whose values go to disk. See
                # ARCHIVED_ENUMS: an archiver can stay byte-identical while
                # what it writes starts meaning something else.
                parts += archived_enums_in(text)

                # ...and the values of archived array-size macros (MAX_QPATH,
                # MAX_PARM_STRING_LENGTH) whose width changes fixed char[] fields.
                for m in ARCHIVED_MACRO_RE.finditer(text):
                    parts.append("macro %s %s" % (m.group(1), m.group(2)))

                # ...and the DECLARATION of every field those archivers name.
                # A field going from int to short, or from a scalar to an
                # array, changes what the save contains without changing one
                # character of the archiver. ARC-86 walked into that.
                parts += archived_fields_in(text)

                # ANY file that reads or writes a chunk is a driver. It used
                # to be three named by hand, and G_Timer.cpp - which writes a
                # chunk per timer and named those chunks itself - was not among
                # them, so its format could move without a mark. A list of
                # files is a thing somebody has to remember; a property is not.
                # CI-25.
                chunk_lines = chunk_calls_in(text)

                if chunk_lines:
                    drivers_seen.add(rel.replace(os.sep, "/"))
                    parts += chunk_lines

                if parts:
                    per_file[rel.replace(os.sep, "/")] = hashlib.sha256(
                        "\n".join(parts).encode("utf-8")).hexdigest()

    # A tree with none of the three known drivers in it is a tree this check
    # has lost its grip on - a rename, a move, a deleted file - and it must say
    # so rather than pass on whatever is left.
    for expected in DRIVERS_EXPECTED:
        if expected.replace(os.sep, "/") not in drivers_seen:
            print("check_saveformat: %s reads or writes no chunks any more. "
                  "Either it moved, or this check is looking at the wrong tree; "
                  "either way it is not measuring what it says it measures."
                  % expected.replace(os.sep, "/"))
            sys.exit(1)

    # A SET PER GAME, not one set over the whole tree. See ALGORITHM above: a
    # set over everything cannot see one game gaining format code the other
    # already had, and that is what ARC-60 does for a living.
    whole = hashlib.sha256(
        "\n".join(per_game_digests(per_file)).encode("utf-8")).hexdigest()

    return whole, per_file


# A game's effective file list: its own directory, plus everything both games
# compile, plus the engine. A file under src/game/common counts into BOTH, which
# is why moving one there does not move the digest.
GAMES = ("jo", "ja")


def per_game_digests(per_file):
    """One digest per game, sorted, so the whole digest is over all of them."""
    out = []

    for game in GAMES:
        mine = "src/game/%s/" % game
        theirs = tuple("src/game/%s/" % other for other in GAMES if other != game)
        hashes = set()

        for path, digest in per_file.items():
            if path.startswith(theirs):
                continue
            if path.startswith("src/game/") and not (
                    path.startswith(mine) or path.startswith("src/game/common/")):
                continue
            hashes.add(digest)

        out.append("%s %s" % (game, hashlib.sha256(
            "\n".join(sorted(hashes)).encode("utf-8")).hexdigest()))

    return sorted(out)


def read_version():
    path = os.path.join(ROOT, VERSION_FILE)

    with open(path, encoding="utf-8") as f:
        match = VERSION_RE.search(f.read())

    if not match:
        print("check_saveformat: DF3_SAVE_FORMAT_VERSION is not in %s any more, "
              "so this check has nothing to hold the format to" % VERSION_FILE)
        sys.exit(1)

    return int(match.group(1))


def read_baseline():
    if not os.path.exists(BASELINE):
        return None, None, None, {}

    version = None
    digest = None
    algorithm = "paths-v1"          # what a baseline written before ALGORITHM said
    per_file = {}

    with open(BASELINE, encoding="utf-8") as f:
        for line in f:
            line = line.strip()

            if not line or line.startswith("#"):
                continue

            parts = line.split()

            if parts[0] == "version":
                version = int(parts[1])
            elif parts[0] == "digest":
                digest = parts[1]
            elif parts[0] == "algorithm":
                algorithm = parts[1]
            elif parts[0] == "file" and len(parts) == 3:
                per_file[parts[1]] = parts[2]

    return version, digest, algorithm, per_file


def write_baseline(version, digest, per_file):
    with open(BASELINE, "w", encoding="utf-8") as f:
        f.write("# What the saved-game format hashed to when this version was set.\n")
        f.write("# Written by tools/ci/check_saveformat.py --update, which refuses\n")
        f.write("# to record a changed digest under an unchanged version - unless\n")
        f.write("# the recipe that computes the digest changed and --algorithm-change\n")
        f.write("# says so. See ALGORITHM in that file.\n")
        f.write("#\n")
        f.write("version %d\n" % version)
        f.write("digest %s\n" % digest)
        f.write("algorithm %s\n" % ALGORITHM)
        f.write("#\n")
        f.write("# Per file, so that a failure can say WHAT moved.\n")

        for name in sorted(per_file):
            f.write("file %s %s\n" % (name, per_file[name]))


def main(argv):
    update = "--update" in argv
    algorithm_change = "--algorithm-change" in argv

    version = read_version()
    digest, per_file = collect()
    if len(per_file) < 5:
        print("check_saveformat: scanned only %d file(s) (expected >= 5)" % len(per_file))
        return 1
    old_version, old_digest, old_algorithm, old_per_file = read_baseline()

    if old_digest is None:
        if not update:
            print("check_saveformat: no baseline yet - run with --update")
            return 1

        write_baseline(version, digest, per_file)
        print("check_saveformat: baseline written, format version %d" % version)
        return 0

    # The ONE case where a changed digest may be recorded under an unchanged
    # version: the recipe that computes it changed, and the caller said so. The
    # digest is then a different number about the same thing, and refusing it
    # would mean the recipe could never be improved. It is narrow on purpose -
    # it needs its own flag, and it stops applying the moment the baseline says
    # the current algorithm.
    if old_algorithm != ALGORITHM:
        if not (update and algorithm_change):
            print("check_saveformat: the baseline was written by algorithm %s "
                  "and this is %s" % (old_algorithm, ALGORITHM))
            print("  The digest is not comparable across recipes. Re-record it "
                  "with: %s --update --algorithm-change"
                  % os.path.relpath(__file__, ROOT))
            print("  Do this ONLY together with the change of recipe itself, "
                  "and never to get past a format that really moved.")
            return 1

        write_baseline(version, digest, per_file)
        print("check_saveformat: re-recorded under algorithm %s, format "
              "version %d unchanged" % (ALGORITHM, version))
        return 0

    if digest == old_digest:
        if version != old_version:
            print("check_saveformat: DF3_SAVE_FORMAT_VERSION went from %d to %d "
                  "and NOTHING about the format changed" % (old_version, version))
            print("  A version that moves without the format moving teaches a "
                  "reader to distrust it. Put it back, or say here why not.")
            return 1

        print("checked the saved-game format against version %d" % version)
        print("OK: the format has not moved since the version was set")
        return 0

    moved = [name for name in sorted(set(per_file) | set(old_per_file))
             if per_file.get(name) != old_per_file.get(name)]

    if version == old_version:
        print("check_saveformat: THE SAVED-GAME FORMAT CHANGED AND THE VERSION "
              "DID NOT (still %d)" % version)
        print("  A save written by this build would be read by the last one, "
              "and by the next one, without either noticing.")
        print("  What moved:")

        for name in moved:
            print("    %s" % name)

        print("  Bump DF3_SAVE_FORMAT_VERSION in %s and re-run with --update."
              % VERSION_FILE)
        return 1

    if not update:
        print("check_saveformat: the format changed and the version went from "
              "%d to %d, which is right" % (old_version, version))
        print("  Now record it: %s --update" % os.path.relpath(__file__, ROOT))
        print("  What moved:")

        for name in moved:
            print("    %s" % name)

        return 1

    write_baseline(version, digest, per_file)
    print("check_saveformat: recorded format version %d" % version)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
