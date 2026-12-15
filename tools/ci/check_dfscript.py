#!/usr/bin/env python3
"""Validate tracked .dfscript files against common syntax mistakes.

dfscript uses `#` for comments (NOT `//`, which lexes as two `/` punctuators
and fails compilation at runtime). Also verifies balanced `{}` braces outside
string literals and `#` comments.

    tools/ci/check_dfscript.py [root]
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path


def check_file(path: Path, rel: str) -> list[str]:
    errs: list[str] = []
    text = path.read_text(encoding="utf-8", errors="replace")
    depth = 0
    for lineno, line in enumerate(text.splitlines(), 1):
        in_str = False
        esc = False
        i = 0
        n = len(line)
        while i < n:
            ch = line[i]
            if in_str:
                if esc:
                    esc = False
                elif ch == "\\":
                    esc = True
                elif ch == '"':
                    in_str = False
                i += 1
                continue
            if ch == "#":
                break
            if ch == '"':
                in_str = True
            elif ch == "/" and i + 1 < n and line[i + 1] == "/":
                errs.append(f"{rel}:{lineno}: uses '//' comment (dfscript comments must use '#')")
                break
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth < 0:
                    errs.append(f"{rel}:{lineno}: unexpected '}}'")
                    depth = 0
            i += 1
        if in_str:
            errs.append(f"{rel}:{lineno}: unterminated string literal")
    if depth != 0:
        errs.append(f"{rel}: unbalanced braces (net depth {depth})")
    return errs


def main(argv: list[str]) -> int:
    root = Path(argv[1]).resolve() if len(argv) > 1 else Path(__file__).resolve().parents[2]
    out = subprocess.run(
        ["git", "-C", str(root), "ls-files", "*.dfscript", "**/*.dfscript"],
        capture_output=True, text=True, check=True,
    ).stdout
    rels = sorted(set(l.strip() for l in out.splitlines() if l.strip()))
    bad: list[str] = []
    for rel in rels:
        p = root / rel
        if p.is_file():
            bad.extend(check_file(p, rel))
    if bad:
        print("FAIL: invalid .dfscript syntax:", file=sys.stderr)
        for e in bad:
            print(f"  {e}", file=sys.stderr)
        return 1
    print(f"check_dfscript: {len(rels)} tracked .dfscript file(s) OK")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
