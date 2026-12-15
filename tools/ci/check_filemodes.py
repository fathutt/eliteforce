#!/usr/bin/env python3
"""Refuse executable bit (100755) on tracked non-script source/data files.

Files copied from NTFS/drvfs (F:) into WSL inherit +x. Leaving 100755 on C++,
headers, text assets, or task markdown files adds pointless mode churn.

    tools/ci/check_filemodes.py [root]
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

SCRIPT_SUFFIXES = {".sh", ".py", ".bat", ".cmd", ".ps1"}


def main(argv: list[str]) -> int:
    root = Path(argv[1]).resolve() if len(argv) > 1 else Path(__file__).resolve().parents[2]
    out = subprocess.run(
        ["git", "-C", str(root), "ls-files", "--stage"],
        capture_output=True, text=True, check=True,
    ).stdout

    bad = []
    checked = 0
    for line in out.splitlines():
        parts = line.split("\t", 1)
        if len(parts) != 2:
            continue
        meta, rel = parts
        mode = meta.split()[0]
        checked += 1
        if mode != "100755":
            continue
        suffix = Path(rel).suffix.lower()
        if suffix in SCRIPT_SUFFIXES:
            continue
        bad.append(rel)

    if bad:
        print("FAIL: non-script tracked files have executable mode 100755 (run chmod 644):", file=sys.stderr)
        for rel in bad:
            print(f"  {rel}", file=sys.stderr)
        return 1

    print(f"check_filemodes: {checked} tracked files, 0 non-script executables")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
