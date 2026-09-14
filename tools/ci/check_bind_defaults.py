#!/usr/bin/env python3
"""A key does one thing, and a key that does not exist does nothing.

The default bindings became a table in code on 14 September (BND-01) - two
columns beside every command in ui_binds[], where before they were lines in
default.cfg inside a retail pak. That is the whole reason this check can exist:
a .cfg was a list of statements executed in order, and the LAST bind of a key
quietly won, so a key given to two commands looked exactly like a key given to
one. A table can be read.

WHAT IT REFUSES.

ONE, A KEY GIVEN TO TWO COMMANDS IN THE SAME GAME. UI_BindSet already treats
this as the thing nobody chose - binding takes the key away from whatever had it
- and the interface cannot show it either: the row that lost the key still lists
it. The table must not ship a state the interface would immediately undo. The
two games are checked separately, because a command marked UI_BIND_ACADEMY is
not in Outcast's list at all and cannot collide with anything there.

TWO, A KEY NAME THE ENGINE DOES NOT KNOW. Key_StringToKeynum answers two kinds
of spelling and this checks both. A SINGLE CHARACTER is taken as itself - "w",
"3", "[" - and never consulted against a table; anything longer is looked up by
name in keynames[] in cl_keys.cpp. A longer name that is not there binds
nothing, and the only sign is one line at startup, so a typo in this table would
cost a key with no other symptom.

(A four-character string also has a last chance as a hex code, which is how a
config can name a key nobody gave a name to. That path is deliberately NOT
accepted here: a default binding written as a hex code is unreadable, and this
table is meant to be read.)

WHAT IT DOES NOT REFUSE, deliberately: a command with no default at all. Eight
of them have none, because neither retail file had one, and "not bound yet" is a
real answer.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BINDS = os.path.join(ROOT, "code", "client", "cl_binds.cpp")
KEYS = os.path.join(ROOT, "code", "client", "cl_keys.cpp")

# { "command", "label", "group", UI_BIND_x, "key1", "key2" },
ROW_RE = re.compile(
    r'^\s*\{\s*"([^"]*)"\s*,\s*"[^"]*"\s*,\s*"[^"]*"\s*,\s*(UI_BIND_\w+)\s*,'
    r'\s*(NULL|"[^"]*")\s*,\s*(NULL|"[^"]*")\s*\}\s*,\s*$', re.MULTILINE)

KEYNAME_RE = re.compile(r'^\s*\{\s*0x[0-9a-fA-F]+\s*,\s*0x[0-9a-fA-F]+\s*,\s*"([^"]+)"', re.MULTILINE)


def unquote(token):
    return None if token == "NULL" else token[1:-1]


def main():
    for path in (BINDS, KEYS):
        if not os.path.isfile(path):
            print("check_bind_defaults: %s is not there, so this check is "
                  "looking at the wrong tree" % os.path.relpath(path, ROOT))
            return 1

    with open(BINDS, encoding="utf-8", errors="replace") as f:
        binds_text = f.read()

    with open(KEYS, encoding="utf-8", errors="replace") as f:
        keys_text = f.read()

    rows = ROW_RE.findall(binds_text)

    if not rows:
        print("check_bind_defaults: ui_binds[] in %s has no rows this check can "
              "read. Either the table moved or its shape changed; either way "
              "this is not measuring what it says it measures."
              % os.path.relpath(BINDS, ROOT))
        return 1

    known = set(KEYNAME_RE.findall(keys_text))

    if len(known) < 32:
        print("check_bind_defaults: keynames[] in %s yielded only %d names, "
              "which cannot be right" % (os.path.relpath(KEYS, ROOT), len(known)))
        return 1

    bad = []

    # A key name the engine has never heard of.
    for command, games, key1, key2 in rows:
        for spelling in (unquote(key1), unquote(key2)):
            if not spelling:
                continue

            # One character is taken as itself by Key_StringToKeynum and never
            # looked up, so there is nothing to check it against.
            if len(spelling) == 1:
                continue

            if spelling not in known:
                bad.append('%s: default key "%s" is not a name in keynames[]'
                           % (command, spelling))

    # A key given to two commands, once per game.
    for game, label in (("UI_BIND_OUTCAST", "Outcast"), ("UI_BIND_ACADEMY", "Academy")):
        owner = {}

        for command, games, key1, key2 in rows:
            if games not in (game, "UI_BIND_BOTH"):
                continue

            for spelling in (unquote(key1), unquote(key2)):
                if not spelling:
                    continue

                if spelling in owner:
                    bad.append('%s: "%s" is the default for both %s and %s'
                               % (label, spelling, owner[spelling], command))
                else:
                    owner[spelling] = command

    if bad:
        print("check_bind_defaults: the default bindings table is not a layout "
              "anybody could be given")
        for line in bad:
            print("    " + line)
        return 1

    print("checked %d command(s) in ui_binds[] against %d key name(s)"
          % (len(rows), len(known)))
    print("OK: every default key exists, and no key does two things in one game")
    return 0


if __name__ == "__main__":
    sys.exit(main())
