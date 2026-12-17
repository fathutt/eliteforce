#!/usr/bin/env python3
"""A scan over bg_itemlist must run to bg_numItems, not to a sentinel."""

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
