#!/usr/bin/env python3
"""Which of Academy's additions are DEAD in Outcast - a shortlist, not an answer.

WHAT THIS IS FOR. 72% of what is left of ARC-03 is one shape repeated: the
Academy file contains the Outcast file almost whole, plus more. Merging such a
pair is not a choice between two forms - it is a question about each block
Academy has and Outcast does not: can that block run in Outcast at all?

That question was answered BY HAND for the three weapons of ARC-83. Academy's
additions named CLASS_VEHICLE and CLASS_BOBAFETT, and the token FP_SEE; none of
the three appears anywhere in src/game/jo, so the additions were dead there and
could be taken without asking the owner. This does the same reading for a whole
pair at once.

IT NEVER SAYS "DELETE THIS", AND THE NAME IS A TRAP. "Dead in Outcast" here
means one thing only: Academy has a block, and OUTCAST'S OWN CODE never names
what that block needs, so taking Academy's form cannot change what Outcast does.
The block is kept, in the shared file, inert on one side. That is the opposite of
deleting it.

The owner's standing rule, 15 September: commented-out and switched-off code is
not removed on sight, because it is often an unfinished feature that can be
brought back. This tool is not a way around that rule and does not touch such
code: it reads what Academy HAS, not what either game has crossed out.

WHAT IT PROVES, AND WHAT IT DOES NOT. It proves that a NAME does not occur in
the other game's tree. That is not the same as unreachable:

  - a block may become reachable through data we have not shipped yet - a .npc
    or .sab file naming a class that exists in the enum but in no file today;
  - a name shared by both games can mean different things on either side;
  - reachability through a function pointer, a script command or a console
    command is invisible to a text search, by construction.

So the output is a SHORTLIST FOR THE OWNER. Blocks it calls dead are the ones he
does not have to look at; blocks it cannot are exactly the ones he should. Today
he gets every difference; this is meant to give him the residue.

RULE 24 APPLIES TO THIS FILE HARDER THAN TO MOST. A tool whose whole job is to
say "nothing found" will say it for the wrong reasons unless it is checked
against an answer somebody already knows. --selfcheck does that: it runs the
ARC-83 pair out of git history and requires the three names that decided it.

USAGE
  tools/audit/pair_dead.py src/game/jo/game/x.cpp src/game/ja/game/x.cpp
  tools/audit/pair_dead.py --selfcheck
"""

import difflib
import io
import os
import re
import subprocess
import sys
import tempfile


ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# OUTCAST'S OWN CODE, AND NOTHING ELSE - and the reason is the most useful thing
# this tool taught, so it is written where the list is.
#
# The obvious widening is to every tree Outcast compiles: src/game/jo plus
# src/game/common plus the engine. It was tried, and it turned the self-check red,
# correctly. src/game/common is Academy's text by construction - that is what ARC-03
# does - so asking whether Outcast "has" a name and letting src/game/common answer
# is asking Academy about Academy. CLASS_BOBAFETT and FP_SEE were already in
# shared weapon files at the time of ARC-83, put there by earlier merges whose
# Academy-only branches are dead in Outcast for exactly the reason under
# examination. The argument closes on itself.
#
# So the reference is src/game/jo: the part of Outcast that no merge has touched.
# It answers "does OUTCAST'S OWN CODE ever say this", which is the question
# ARC-83 actually asked and won on.
#
# AND THE COST OF THAT CHOICE IS A DEADLINE ON THE TOOL. Every pair merged moves
# text out of src/game/jo and into src/game/common, so the evidence base shrinks with
# every success. This works best now and worse every week. If it is going to be
# used, it should be used early.
OUTCAST_TREES = ["src/game/jo"]
# The self-check reads the tree as it was at SELFCHECK_COMMIT, which predates
# REPO-01 - so these are THAT commit's spellings, and they stay so. The first
# pass of the relayout rewrote the shared constant and the self-check could no
# longer find the history it stands on.
HISTORY_OUTCAST_TREES = ["games/jo"]
HISTORY_ACADEMY_TREE = "games/ja"

IDENT = re.compile(r"\b([A-Za-z_][A-Za-z0-9_]{2,})\b")
STRING = re.compile(r"\"([^\"\n]{3,})\"")

# Words that tell nothing: the language, the engine's universal vocabulary, and
# anything so common that its absence would be news rather than evidence.
NOISE = frozenset("""
int float char void bool const static extern inline return if else for while do
switch case break continue struct class enum typedef sizeof true false NULL
qboolean qtrue qfalse vec3_t vec_t byte short long unsigned signed template
public private protected virtual new delete this nullptr auto using namespace
gentity_t gclient_t playerState_t entityState_t trace_t centity_t
""".split())


def read(path):
    with io.open(path, encoding="utf-8", errors="replace") as f:
        return f.read().split("\n")


def academy_only_blocks(jo_lines, ja_lines):
    """Every run of lines Academy has and Outcast does not, with its position."""
    sm = difflib.SequenceMatcher(None, [l.strip() for l in jo_lines],
                                 [l.strip() for l in ja_lines], autojunk=False)
    out = []

    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag in ("insert", "replace") and j2 > j1:
            out.append((j1 + 1, j2, ja_lines[j1:j2]))

    return out


def tokens_of(block):
    """The names and strings a block depends on, minus its own noise."""
    text = "\n".join(l for l in block if not l.strip().startswith("//"))
    names = set(IDENT.findall(text)) - NOISE
    strings = set(STRING.findall(text))
    return names, strings


def shared_names(tree, skip):
    """Names Academy uses in MORE THAN ONE file - the ones that can be evidence.

    THE FIRST VERSION OF THIS TOOL HAD NO SUCH FILTER AND IT WAS WRONG, in the
    way its own docstring warns about. Run against g_combat.cpp it announced
    blocks as dead because Outcast's tree does not contain saberNum, surfName,
    rootSurfName, excludeMe, meFlags - LOCAL VARIABLES. A local name is absent
    from the other tree because nobody there declared a local with that spelling,
    which says exactly nothing about whether the block could run.

    A local appears in one file, by definition. An enumerator, a function, a
    type, a macro, a cvar - the things whose absence really does mean "this game
    does not have that" - are used from more than one. So the rule is: a name is
    evidence only if the game it comes FROM says it in at least two files.

    Rule 24, and the self-check did not catch it: the three names ARC-83 turned
    on are globals, so they survive either way. A check that passes under a
    defect is a check that was aimed at the wrong thing.
    """
    seen = {}

    for dirpath, dirnames, filenames in os.walk(os.path.join(ROOT, tree)):
        dirnames[:] = [d for d in dirnames if d not in (".git", "build")]

        for name in sorted(filenames):
            if not name.endswith((".cpp", ".h", ".c", ".hpp")):
                continue

            path = os.path.join(dirpath, name)

            if skip and os.path.abspath(path) == os.path.abspath(
                    os.path.join(ROOT, skip)):
                continue

            for token in set(IDENT.findall("\n".join(read(path)))):
                seen[token] = seen.get(token, 0) + 1

    return set(t for t, n in seen.items() if n > 1)


def tree_text(paths, suffixes=(".cpp", ".c")):
    """What the other game DOES, as one blob, for asking "is this used here".

    .cpp ONLY, AND THAT IS THE WHOLE POINT OF THIS FUNCTION. The question is not
    whether a name exists for Outcast - since ARC-06 and ARC-08 most of these
    enumerations are declared once, in shared headers both games compile, so
    CLASS_VEHICLE and FP_SEE "exist" for Outcast and always will. The question is
    whether anything in Outcast ever SETS or READS them.

    That distinction is what ARC-83 turned on, and the first version of this tool
    lost it: widened to every tree Outcast compiles, headers included, the
    self-check went red because the three names it looks for are declared in
    shared headers. The red was right and the tool was wrong.

    So: a declaration in a .h is not use. A name counts when it appears in code
    that runs. The cost is honest and small - a name used only inside an inline
    function in a header reads as unused - and it is written here rather than
    discovered later.
    """
    chunks = []

    for base in paths:
        full = os.path.join(ROOT, base)

        if not os.path.isdir(full):
            continue

        for dirpath, dirnames, filenames in os.walk(full):
            dirnames[:] = [d for d in dirnames if d not in (".git", "build")]

            for name in sorted(filenames):
                if name.endswith(suffixes):
                    chunks.append("\n".join(read(os.path.join(dirpath, name))))

    return "\n".join(chunks)


def report(jo_path, ja_path, other_trees, exclude, quiet=False):
    jo_lines = read(os.path.join(ROOT, jo_path))
    ja_lines = read(os.path.join(ROOT, ja_path))
    blocks = academy_only_blocks(jo_lines, ja_lines)

    blob = tree_text(other_trees)
    # The file under test is not evidence about itself.
    if exclude:
        blob = blob.replace("\n".join(read(os.path.join(ROOT, exclude))), "")

    present = set(IDENT.findall(blob)) | set(STRING.findall(blob))
    # ...and a name is only evidence if Academy itself says it in two files -
    # see shared_names(). Strings are kept whatever their spread: a string
    # literal is data, and one file naming it is the normal case.
    evidence = shared_names("src/game/ja", skip=ja_path)

    dead, live, absent_all = [], [], set()

    for start, end, block in blocks:
        names, strings = tokens_of(block)
        missing = sorted(((names & evidence) | strings) - present)

        if missing:
            dead.append((start, end, missing))
            absent_all.update(missing)
        else:
            live.append((start, end, len(block)))

    if not quiet:
        print("pair_dead: %s  vs  %s" % (jo_path, ja_path))
        print("  Academy-only blocks: %d" % len(blocks))
        print("  ...naming something Outcast has NOWHERE: %d" % len(dead))
        print("  ...naming only things Outcast also has:  %d  <- these are the "
              "owner's" % len(live))

        for start, end, missing in dead:
            print("    ja:%d-%d  absent in the other tree: %s"
                  % (start, end, ", ".join(missing[:8])
                     + (" ..." if len(missing) > 8 else "")))

    return absent_all, len(blocks), len(dead), len(live)


SELFCHECK_COMMIT = "9f2c420"
SELFCHECK_FILES = ["wp_blaster_rifle.cpp", "wp_emplaced_gun.cpp"]
# The three names that decided ARC-83, read out of the commit message and the
# measurement it records. If this tool cannot find them, it cannot be trusted
# with a pair nobody has read.
SELFCHECK_EXPECT = {"CLASS_VEHICLE", "CLASS_BOBAFETT", "FP_SEE"}


def selfcheck():
    """Run the ARC-83 pair against the tree AS IT WAS, not as it is.

    THE THIRD DEFECT THIS CHECK FOUND IN ITS OWN TOOL, and the subtlest. Reading
    the pair out of history while asking TODAY's tree whether Outcast uses those
    names gives the wrong answer for a reason that is almost funny: ARC-83
    SUCCEEDED, so Academy's text - CLASS_VEHICLE and all - now sits in
    src/game/common and is compiled into Outcast. Every merge this tool helps with
    makes a check written this way more wrong.

    So the reference tree is extracted at the same commit as the pair. A check
    that reads history has to read all of it.
    """
    import tarfile
    import tempfile

    found = set()
    with tempfile.TemporaryDirectory(prefix="pair_dead_") as tmp:
        old = os.path.join(tmp, "tree")
        os.makedirs(old)

        archive = subprocess.run(
            ["git", "archive", "%s^" % SELFCHECK_COMMIT] + HISTORY_OUTCAST_TREES
            + [HISTORY_ACADEMY_TREE],   # ...and Academy, because the evidence set is read from it
            cwd=ROOT, capture_output=True)

        if archive.returncode != 0:
            print("pair_dead --selfcheck: cannot extract the tree at %s^ - the "
                  "history this check stands on is not here" % SELFCHECK_COMMIT)
            return 1

        with open(os.path.join(tmp, "old.tar"), "wb") as f:
            f.write(archive.stdout)

        with tarfile.open(os.path.join(tmp, "old.tar")) as tar:
            tar.extractall(old)

        for name in SELFCHECK_FILES:
            paths = {}

            for game in ("jo", "ja"):
                blob = subprocess.run(
                    ["git", "show", "%s^:games/%s/game/%s" % (SELFCHECK_COMMIT, game, name)],
                    cwd=ROOT, capture_output=True, text=True)

                if blob.returncode != 0:
                    print("pair_dead --selfcheck: cannot read %s of %s from %s^ - "
                          "the history this check stands on is not here"
                          % (game, name, SELFCHECK_COMMIT))
                    return 1

                paths[game] = os.path.join(tmp, "%s_%s" % (game, name))

                with io.open(paths[game], "w", encoding="utf-8") as f:
                    f.write(blob.stdout)

            jo_lines = read(paths["jo"])
            ja_lines = read(paths["ja"])
            blocks = academy_only_blocks(jo_lines, ja_lines)

            here, globals()["ROOT"] = ROOT, old
            try:
                blob_text = tree_text(HISTORY_OUTCAST_TREES)
                evidence = shared_names(HISTORY_ACADEMY_TREE, skip=None)
            finally:
                globals()["ROOT"] = here

            present = set(IDENT.findall(blob_text)) | set(STRING.findall(blob_text))

            for start, end, block in blocks:
                names, strings = tokens_of(block)
                found.update(((names & evidence) | strings) - present)

    missing = SELFCHECK_EXPECT - found

    if missing:
        print("pair_dead --selfcheck FAILED: did not find %s among the names "
              "Academy's additions need and Outcast does not have. ARC-83 was "
              "decided on exactly those." % ", ".join(sorted(missing)))
        return 1

    print("pair_dead --selfcheck: found all of %s in the ARC-83 pair, as the "
          "hand measurement did." % ", ".join(sorted(SELFCHECK_EXPECT)))
    return 0


def all_pairs():
    """Every file src/game/jo and src/game/ja both have."""
    def rel(tree):
        out = {}

        for dirpath, dirnames, filenames in os.walk(os.path.join(ROOT, tree)):
            dirnames[:] = [d for d in dirnames if d not in (".git", "build")]

            for name in sorted(filenames):
                if name.endswith((".cpp", ".h", ".c", ".hpp")):
                    path = os.path.join(dirpath, name)
                    out[os.path.relpath(path, os.path.join(ROOT, tree))] = path

        return out

    jo, ja = rel("src/game/jo"), rel("src/game/ja")
    return sorted(set(jo) & set(ja)), jo, ja


def sweep():
    """Every pair at once. The evidence and the reference tree are read ONCE.

    Reading them per pair would be 84 walks of src/game/ja for an answer that does
    not change between pairs, and slow enough that nobody would run it twice.
    """
    pairs, jo, ja = all_pairs()

    blob = tree_text(OUTCAST_TREES)
    present = set(IDENT.findall(blob)) | set(STRING.findall(blob))
    evidence = shared_names("src/game/ja", skip=None)

    rows = []

    for r in pairs:
        jo_lines = read(jo[r])
        ja_lines = read(ja[r])
        blocks = academy_only_blocks(jo_lines, ja_lines)
        dead = live = dead_lines = live_lines = 0
        detail = []

        for start, end, block in blocks:
            names, strings = tokens_of(block)
            missing = sorted(((names & evidence) | strings) - present)

            if missing:
                dead += 1
                dead_lines += len(block)
                detail.append((start, end, len(block), missing))
            else:
                live += 1
                live_lines += len(block)

        if blocks:
            rows.append((r, len(blocks), dead, live, dead_lines, live_lines, detail))

    rows.sort(key=lambda x: -(x[4] + x[5]))

    print("pair_dead --all: %d pairs" % len(rows))
    print()
    print("%-38s %6s %6s %6s %8s %8s" % (
        "pair", "blocks", "inert", "owner", "inertLn", "ownerLn"))

    tb = td = tl = tdl = tll = 0

    for r, nb, d, l, dl, ll, _ in rows:
        print("%-38s %6d %6d %6d %8d %8d" % (r, nb, d, l, dl, ll))
        tb += nb; td += d; tl += l; tdl += dl; tll += ll

    print("%-38s %6d %6d %6d %8d %8d" % ("TOTAL", tb, td, tl, tdl, tll))
    print()
    print("inert = Academy-only blocks naming something src/game/jo never says.")
    print("owner = blocks this tool cannot speak for. THOSE are the reading.")

    # NOT into the tree: this is a reading list, not a source file, and a
    # generated file in the repository is a file somebody will commit by
    # accident. Path is the second argument, or the system temp.
    out = (sys.argv[2] if len(sys.argv) > 2
           else os.path.join(tempfile.gettempdir(), "pair_dead-report.txt"))

    with io.open(out, "w", encoding="utf-8") as f:
        for r, nb, d, l, dl, ll, detail in rows:
            f.write("=== %s  blocks=%d inert=%d owner=%d\n" % (r, nb, d, l))

            for start, end, n, missing in detail:
                f.write("  ja:%d-%d (%d lines) absent from src/game/jo: %s\n"
                        % (start, end, n, ", ".join(missing[:10])))

    print("detail written to %s" % out)
    return 0


def main():
    args = sys.argv[1:]

    if not args or args[0] == "--selfcheck":
        return selfcheck()

    if args[0] == "--all":
        return sweep()

    if len(args) != 2:
        print(__doc__)
        return 2

    report(args[0], args[1], OUTCAST_TREES, exclude=args[0])
    return 0


if __name__ == "__main__":
    sys.exit(main())
