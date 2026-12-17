#!/usr/bin/env python3
"""A warning nobody can see is not a warning."""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# Files that may call vk_debug at all. Everything here is the renderer's own
# trace: object creation, pipeline selection, frame boundaries.
SEARCH = ["src"]   # REPO-01: was code, games, shared

# What counts as addressed to the user rather than to us.
ADDRESSED = re.compile(
    r'vk_debug\s*\(\s*(?:S_COLOR_\w+\s+)?"\s*(WARNING|ERROR|FAILED)\b',
    re.IGNORECASE)

# Written on one line in this tree, but a continuation would hide from a
# line-at-a-time reader, so the file is read whole and matched across newlines.
CALL = re.compile(r'vk_debug\s*\(\s*(?:S_COLOR_\w+\s+)?"(.*?)"', re.DOTALL)


def main() -> int:
    bad = []
    checked = 0

    for top in SEARCH:
        for path in sorted((ROOT / top).rglob("*.cpp")):
            text = path.read_text(encoding="utf-8", errors="replace")
            if "vk_debug" not in text:
                continue
            checked += 1
            for m in CALL.finditer(text):
                first = m.group(1).lstrip()
                word = first.split(":")[0].split()[0] if first.split() else ""
                if word.upper() in ("WARNING", "ERROR", "FAILED"):
                    line = text.count("\n", 0, m.start()) + 1
                    bad.append((path.relative_to(ROOT), line, first[:60]))

    if bad:
        print("Diagnostics that the user cannot see:\n")
        for path, line, msg in bad:
            print(f"  {path}:{line}: {msg}")
        print(f"\n{len(bad)} message(s) addressed to the user go out through "
              "vk_debug, which\ncompiles to nothing in a release build. Use "
              "CL_RefPrintf( PRINT_WARNING, ... )\nfor anything the person "
              "editing the asset is meant to read.")
        return 1

    if checked == 0:
        # vk_debug has callers; none found is a search in the wrong place.
        # REPO-01: this went green on the moved tree with 0.
        print("check_diagnostics: no file calls vk_debug, so this check is "
              "looking at the wrong tree", file=sys.stderr)
        return 2
    print(f"checked {checked} file(s) that call vk_debug")
    print("OK: no user-facing diagnostic hides in the trace channel")
    return 0


if __name__ == "__main__":
    sys.exit(main())
