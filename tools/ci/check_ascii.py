#!/usr/bin/env python3
"""Code and comments are Latin-only.

Cyrillic - and any other non-ASCII - is allowed in documentation only.

Three reasons, and none of them is taste. MSVC without /utf-8 reads sources in
the system code page, so the same file compiles to different bytes on different
machines. Debuggers mangle non-ASCII symbol names. And grep stops being
predictable, which matters most in a tree this size.

Usage:
    tools/ci/check_ascii.py [paths...]     # defaults to the whole repo
Exit code 1 on the first offending file set.
"""

from __future__ import annotations

import sys
import unicodedata
from pathlib import Path

# Extensions that count as "code" for the purposes of rule 1.
CODE_SUFFIXES = {
    ".c", ".cpp", ".cc", ".h", ".hpp", ".inl",
    ".glsl", ".vert", ".frag", ".comp", ".geom", ".tesc", ".tese", ".tmpl",
    ".cmake", ".txt.cmake",
    ".py", ".sh", ".bat", ".ps1",
    ".yml", ".yaml", ".json",
}

# Directories never scanned: vendored code is not ours to reformat, and
# generated output is not in git anyway (standards 9.3).
SKIP_DIRS = {
    ".git", "build", "out", "third_party",
    "docs", "node_modules", "__pycache__",
}

# AND ANY DIRECTORY WHOSE NAME STARTS WITH ONE OF THESE, which is not the same
# rule and is the one .gitignore actually has: it says "/build*/", so a tree
# with build-msvc in it - a Windows build beside the source, which is how this
# is built on the machine it ships from - has a directory the set above does not
# name. What is inside such a directory is a fetched dependency: RmlUi's test
# suite has a Swedish surname in a licence header and an emoji in a text-input
# benchmark, and the Vulkan headers ship a hundred-odd typographic characters in
# a JSON registry. Three hundred and seven complaints about somebody else's
# files, none of them ours, on a check that is green everywhere else.
SKIP_PREFIXES = ("build", "cmake-build")

# Individual files exempted with a reason. Keep this list short and justified.
EXEMPT = {
    # taskmd registry config (Russian milestone titles beside tasks/)
    ".taskmd.yaml",
}


def is_code_file(path: Path) -> bool:
    if path.name == "CMakeLists.txt":
        return True
    return path.suffix.lower() in CODE_SUFFIXES


def describe(ch: str) -> str:
    try:
        name = unicodedata.name(ch)
    except ValueError:
        name = "<unnamed>"
    return f"U+{ord(ch):04X} {name}"


def scan(path: Path) -> list[tuple[int, int, str]]:
    """Return [(line, column, char)] for every non-ASCII character."""
    hits: list[tuple[int, int, str]] = []
    raw = path.read_bytes()
    if raw.startswith(b"\xef\xbb\xbf"):
        hits.append((1, 1, "\ufeff"))  # BOM: standards require UTF-8 without BOM
        raw = raw[3:]
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        hits.append((0, exc.start, "?"))
        return hits
    for lineno, line in enumerate(text.splitlines(), start=1):
        for col, ch in enumerate(line, start=1):
            if ord(ch) > 0x7F:
                hits.append((lineno, col, ch))
    return hits


def main(argv: list[str]) -> int:
    roots = [Path(a) for a in argv[1:]] or [Path(".")]
    offenders = 0
    total_chars = 0

    files: list[Path] = []
    for root in roots:
        if root.is_file():
            files.append(root)
            continue
        for path in root.rglob("*"):
            if not path.is_file():
                continue
            if any(part in SKIP_DIRS for part in path.parts):
                continue
            if any(part.startswith(SKIP_PREFIXES) for part in path.parts[:-1]):
                continue
            if path.relative_to(root).as_posix() in EXEMPT:
                continue
            if is_code_file(path):
                files.append(path)

    for path in sorted(files):
        hits = scan(path)
        if not hits:
            continue
        offenders += 1
        total_chars += len(hits)
        print(f"{path}: {len(hits)} non-ASCII character(s)")
        for lineno, col, ch in hits[:5]:
            print(f"    {path}:{lineno}:{col}: {describe(ch)}")
        if len(hits) > 5:
            print(f"    ... and {len(hits) - 5} more")

    print(f"\nchecked {len(files)} file(s)")
    if len(files) < 100:
        print(f"FAILED: only {len(files)} file(s) scanned (expected >= 100)")
        return 1
    if offenders:
        print(f"FAILED: {offenders} file(s), {total_chars} non-ASCII character(s)")
        print("Code and comments are Latin-only. Cyrillic belongs in documentation.")
        return 1
    print("OK: no non-ASCII characters in code")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
