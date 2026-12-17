#!/usr/bin/env python3
"""Guard SAV-21 invariants: no raw-pointer save serialization, no save_field_t
offsetof tables, and no (gclient_t*)-2 sentinel hack.

Before SAV-21, five save_field_t offsetof tables mutated live pointers into
integers in-place before sg_export and back after sg_import, while
SavedGameHelper::PointerTag silently truncated any raw pointer passed to
write<int32_t>(). Now PointerTag is deleted from SavedGameHelper (making raw
pointer serialization a C++20 compile error), and all saved pointers go through
explicit typed codecs (write_string / df3::save_codec::*).

This check ensures none of the legacy pointer-truncation mechanisms return.
"""

import os
import re
import sys


def check_repo(root):
    errors = []

    helper_fwd = os.path.join(root, "src", "core", "saved_game_helper_fwd.h")
    helper = os.path.join(root, "src", "core", "saved_game_helper.h")
    for path in (helper_fwd, helper):
        if not os.path.isfile(path):
            errors.append(f"missing {os.path.relpath(path, root)}")
            continue
        text = open(path, encoding="utf-8", errors="replace").read()
        # Strip comments so explanatory comments do not false-positive.
        stripped = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        stripped = re.sub(r"//[^\n]*", "", stripped)
        if re.search(r"\bPointerTag\b", stripped):
            errors.append(f"{os.path.relpath(path, root)}: PointerTag re-introduced in SavedGameHelper")

    game_root = os.path.join(root, "src", "game")
    if not os.path.isdir(game_root):
        errors.append("missing src/game directory")
    else:
        for dirpath, _dirs, names in os.walk(game_root):
            for name in sorted(names):
                if not name.endswith((".h", ".hpp", ".cpp", ".c")):
                    continue
                path = os.path.join(dirpath, name)
                text = open(path, encoding="utf-8", errors="replace").read()
                stripped = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
                stripped = re.sub(r"//[^\n]*", "", stripped)
                rel = os.path.relpath(path, root)
                if re.search(r"\bsave_field_t\b|\bsavefields_\w+", stripped):
                    errors.append(f"{rel}: legacy save_field_t / savefields_* table re-introduced")
                if re.search(r"\(\s*gclient_t\s*\*\s*\)\s*-\s*2\b", stripped):
                    errors.append(f"{rel}: legacy (gclient_t*)-2 sentinel hack re-introduced")

    return errors


def main(argv):
    root = argv[1] if len(argv) > 1 else "."
    errors = check_repo(root)
    if errors:
        for line in errors:
            print(f"ERROR: {line}", file=sys.stderr)
        return 1
    print("OK: SAV-21 invariants hold (no PointerTag, no save_field_t tables, no (gclient_t*)-2)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
