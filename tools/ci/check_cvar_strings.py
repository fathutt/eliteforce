#!/usr/bin/env python3
"""A pointer into a cvar does not survive the next Cvar_Set on it."""

import re
import sys
from pathlib import Path

# A build tree beside the source is not the source. .gitignore says "/build*/",
# so the directory is called build, or build-msvc, or build-san; what is inside
# it is fetched dependencies with their own rules and their own upstream. A
# prefix rather than a name, because the name is not fixed - and this was found
# by a full sweep on a machine that has one and a sandbox that does not.
IGNORED_PREFIXES = ("build", "cmake-build", "third_party", ".git", "out",
                    "node_modules", "__pycache__")


def in_build_tree(path, root) -> bool:
    rel = path.relative_to(root)
    return any(part.startswith(IGNORED_PREFIXES) for part in rel.parts[:-1])



# A file that is nobody's to fix. Third-party trees have their own rules and
# their own upstream.
SKIP = ("third_party/", "src/platform/sdl/")

# How far a held pointer is followed. Far enough for the shape to be recognised
# and near enough that an unrelated Cvar_Set twenty lines down is not called a
# defect - the point is a value used after the set that named the same cvar.
WINDOW = 14

HOLD = re.compile(
    r'(?:const\s+)?char\s*\*\s*(?P<var>\w+)\s*=\s*'
    r'(?:Cvar_VariableString|ri\.Cvar_VariableString|gi\.Cvar_VariableString)'
    r'\s*\(\s*(?P<cvar>[^);]+?)\s*\)\s*;')

SET = re.compile(
    r'(?:Cvar_Set|ri\.Cvar_Set|gi\.cvar_set)\s*\(\s*(?P<cvar>[^,]+?)\s*,')


def sources(root: Path):
    for path in sorted(root.rglob("*.cpp")) + sorted(root.rglob("*.c")):
        rel = path.relative_to(root).as_posix()

        if any(rel.startswith(s) for s in SKIP):
            continue

        if in_build_tree(path, root):
            continue

        yield rel, path


def offences(root: Path):
    found = []
    checked = 0

    for rel, path in sources(root):
        checked += 1
        try:
            lines = path.read_text(encoding="utf-8", errors="replace").split("\n")
        except OSError:
            continue

        for i, line in enumerate(lines):
            held = HOLD.search(line)

            if not held:
                continue

            var = held.group("var")
            cvar = held.group("cvar").strip()

            for j in range(i + 1, min(i + 1 + WINDOW, len(lines))):
                been_set = SET.search(lines[j])

                if not been_set:
                    continue

                # The SAME cvar, by the text that names it. Two different
                # spellings of one cvar would slip through, and that is the
                # right trade: this rule must not cry wolf on the common and
                # safe case of setting a different one.
                if been_set.group("cvar").strip() != cvar:
                    continue

                after = "\n".join(lines[j + 1:min(i + 1 + WINDOW, len(lines))])

                if re.search(r'\b%s\b' % re.escape(var), after):
                    found.append((rel, i + 1, var, cvar))

                break

    return found, checked


def main() -> int:
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(".")
    bad, checked = offences(root)
    if checked < 100:
        print(f"check_cvar_strings: scanned only {checked} file(s) (expected >= 100)",
              file=sys.stderr)
        return 1

    for rel, line, var, cvar in bad:
        print(f"error: {rel}:{line}: {var} points into {cvar}, which is freed "
              f"by the Cvar_Set below it")

    if bad:
        print()
        print("Cvar_VariableString returns the cvar's own buffer. Cvar_Set frees")
        print("it. Copy the value into a char[MAX_CVAR_VALUE_STRING] with")
        print("Q_strncpyz before setting the same cvar.")
        return 1

    print(f"checked {checked} file(s); OK: no pointer into a cvar outlives the Cvar_Set that frees it")
    return 0


if __name__ == "__main__":
    sys.exit(main())
