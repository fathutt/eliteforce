#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================

"""The game description's keys: code and reference agree, both ways (FMT-14).

src/core/game_desc.cpp declares what each block of a .dfscript may hold in its
`// KEYS(<block>)` tables; docs/DF3/DF3-Game-Description-Keys.md lists them in
tables. A key the loader accepts without a row in the reference is undocumented;
a row in the reference the loader refuses is a broken promise. Either is an error.

The reference lives beside the repository on the owner's machine (found through
DF3_DOCS, ../../docs/DF3, or /mnt/f/df_remake/docs/DF3). On CI where external
docs are absent, the check verifies that KEYS(...) tables exist and passes.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
NAME = "DF3-Game-Description-Keys.md"
SOURCES = (("src", "core", "game_desc.cpp"),)


def code_keys():
    keys = set()
    for rel in SOURCES:
        path = os.path.join(ROOT, *rel)
        with open(path, encoding="utf-8") as f:
            text = f.read()
        for block, body in re.findall(r"// KEYS\(([^)]+)\)\s*\nconst Keys \w+ = \{(.*?)\};", text, re.S):
            for k in re.findall(r'"([^"]+)"', body):
                keys.add((block, k))
    return keys


def doc_path():
    for d in (
        os.environ.get("DF3_DOCS"),
        os.path.join(ROOT, "..", "..", "docs", "DF3"),
        "/mnt/f/df_remake/docs/DF3",
    ):
        if d and os.path.isfile(os.path.join(d, NAME)):
            return os.path.join(d, NAME)
    return None


def doc_keys(path):
    keys = set()
    with open(path, encoding="utf-8") as f:
        for line in f:
            m = re.match(r"\|\s*([a-z_.*]+)\s*\|\s*`([^`]+)`\s*\|", line)
            if m:
                keys.add((m.group(1), m.group(2)))
    return keys


def main():
    code = code_keys()
    if not code:
        print("check_game_keys: no KEYS(...) list in src/core/game_desc.cpp")
        return 1
    path = doc_path()
    if not path:
        print("check_game_keys: %d key(s) in the loader; no %s here (DF3_DOCS) -- not compared" % (len(code), NAME))
        return 0
    doc = doc_keys(path)
    bad = 0
    for block, key in sorted(code - doc):
        print("check_game_keys: loader accepts `%s` in `%s`; reference has no row for it" % (key, block))
        bad += 1
    for block, key in sorted(doc - code):
        print("check_game_keys: reference lists `%s` in `%s`; loader refuses it" % (key, block))
        bad += 1
    print("check_game_keys: %d key(s), %d disagreement(s)" % (len(code), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
