#!/usr/bin/env python3
"""A scan over bg_itemlist must run to bg_numItems, not to a sentinel.

WHY THIS EXISTS. src/game/common/game/g_items.h holds the ITM_ enumeration, it is
shared by the two games, and it is the UNION of both. bg_itemlist is INDEXED BY
THAT ENUMERATION - g_itemLoad.cpp puts each itemname into its own fixed slot -
and items.dat names only the items its own game has. So the array is SPARSE:
in Outcast slot 9, ITM_CONCUSSION_RIFLE_PICKUP, is empty, and so are five more.

Six loops in the tree were written as

    for ( item = bg_itemlist + 1 ; item->classname ; item++ )

which walks until it meets an item with no classname. That used to mean the end
of the list. Since the enumeration became the union it means slot 9, and nothing
past slot 9 could be found in Outcast by any of them. Every Jedi Outcast map
load died in cgame on

    ERROR: Couldn't find item for weapon 17 ("")

- the stun baton, slot 14, five past the hole. Every frame the smoke lane judged
after that was a frame of the main menu, so thirty separate checks failed and
not one of them was about its own subject.

It is not a fixture artefact. Retail Outcast's items.dat has no concussion rifle
either; the hole is at slot 9 there too.

THE SHAPE, NOT THE NAME. The rule is that a for header naming bg_itemlist must
also name bg_numItems, which is the only honest way to bound a walk over a
sparse array. A loop bounded that way is free to test classname in its BODY -
skipping a hole is exactly right - it just may not use the test as its bound.
The six that were fixed now index the array inside the body, so their headers
name bg_numItems and not bg_itemlist at all, which is the shape this wants.

AND IT REFUSES TO REPORT SUCCESS ON AN EMPTY MEASUREMENT. "No bad loop found"
is also what this check would say if bg_itemlist were renamed, or if it were
pointed at the wrong tree. So it additionally requires that the array is still
declared, and that at least one real scan bounded by bg_numItems is in front of
it. Both were red in the mutation run; see DF3-Claude-Rules.md on checks that pass
because they measured nothing.

The for header is read with balanced parentheses rather than by line, because
two of the six were already wrapped and a line-wise regex would have seen half a
condition. That is the same lesson CI-25 cost.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TREES = ("src",)   # REPO-01: was games, code
SUFFIXES = (".h", ".cpp", ".hpp", ".c")

ARRAY = "bg_itemlist"
BOUND = "bg_numItems"

FOR_RE = re.compile(r"\bfor\s*\(")

# The tripwire. If this stops matching, the array has been renamed or moved and
# "no bad loop found" stops meaning anything.
DECLARATION_RE = re.compile(r"\bgitem_t\s+%s\b" % ARRAY)


def strip_comments(text):
    """Block and line comments out, string literals left alone.

    The names this check looks for cannot appear inside a string literal in any
    way that matters, so the literals are not worth the risk of unbalancing a
    parenthesis count by stripping them wrongly.
    """
    out = []
    i = 0
    n = len(text)
    while i < n:
        two = text[i:i + 2]
        if two == "/*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(" " * (j - i))
            i = j
        elif two == "//":
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def for_headers(text):
    """Every for(...) header in the file, whole, with its starting offset."""
    for match in FOR_RE.finditer(text):
        depth = 0
        i = match.end() - 1
        n = len(text)
        while i < n:
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1
                if depth == 0:
                    yield match.start(), text[match.start():i + 1]
                    break
            i += 1


def main():
    trees = [os.path.join(ROOT, t) for t in TREES]
    missing = [t for t in trees if not os.path.isdir(t)]
    if missing:
        print("check_itemlist_scans: %s is not there, so this check is looking "
              "at the wrong tree" % ", ".join(os.path.relpath(m, ROOT)
                                              for m in missing))
        return 1

    bad = []
    declared = []
    checked = 0
    scans = 0

    for tree in trees:
        for dirpath, dirnames, filenames in os.walk(tree):
            for name in sorted(filenames):
                if not name.endswith(SUFFIXES):
                    continue

                path = os.path.join(dirpath, name)
                rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
                checked += 1

                with open(path, encoding="utf-8", errors="replace") as f:
                    raw = f.read()
                if ARRAY not in raw:
                    continue

                if DECLARATION_RE.search(raw):
                    declared.append(rel)

                text = strip_comments(raw)
                for start, header in for_headers(text):
                    if BOUND in header:
                        # A real scan over the list, bounded the right way.
                        # Counted as the positive control.
                        scans += 1
                        continue
                    if ARRAY not in header:
                        continue
                    line = text.count("\n", 0, start) + 1
                    flat = " ".join(header.split())
                    bad.append((rel, line, flat))

    if bad:
        print("check_itemlist_scans: a loop over %s does not bound itself with "
              "%s" % (ARRAY, BOUND))
        print("  The ITM_ enumeration is shared and is the union of both games, "
              "so %s is SPARSE." % ARRAY)
        print("  A loop that stops at the first item with no classname stops in "
              "the middle of the list.")
        for rel, line, flat in bad:
            print("    %s:%d  %s" % (rel, line, flat))
        return 1

    if not declared:
        print("check_itemlist_scans: %s is not declared anywhere in this tree, "
              "so the name this check is built on has moved and the check is "
              "measuring nothing" % ARRAY)
        return 1

    if scans == 0:
        print("check_itemlist_scans: not one loop bounded by %s was found in a "
              "file that names %s, so this check measured nothing"
              % (BOUND, ARRAY))
        return 1

    print("checked %d file(s); %s declared in %d of them; %d bounded scan(s)"
          % (checked, ARRAY, len(declared), scans))
    print("OK: no loop over %s stops at a sentinel" % ARRAY)
    return 0


if __name__ == "__main__":
    sys.exit(main())
