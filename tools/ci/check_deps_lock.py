#!/usr/bin/env python3
"""Every cmake in tools/ci runs under the shared dependency lock.

WHY THIS FILE EXISTS.

local.sh points every build tree at ONE dependency directory (JKX_DEPS_DIR), so
that five trees do not clone RmlUi and SDL five times.  FetchContent does not
populate that directory in place: a build tree with no populate stamp of its own
REMOVES the shared source directory and clones it again.  So a configure in one
shard is a writer, a compile in another is a reader, and until 01.09 there was
nothing between them.

Sweep 125 paid for it:

    job 1:  Building CXX .../rmlui_core.dir/StyleSheetNode.cpp.o
            cc1plus: fatal error: .../deps/rmlui-src/Source/Core/
            StyleSheetNode.cpp: No such file or directory
    job 12: === cmake4 ===
            Cloning into 'rmlui-src'...

Three RmlUi objects, and behind them internallibs and the two lanes that run
what it builds.  Nothing in the tree was wrong.

A lock DID exist before that, and it covered configure against configure - the
collision of 29.08, which is a different one.  The rule now is the reader/writer
pair: a configure takes the lock exclusively, a build takes it shared.

This gate is what keeps the next cmake invocation from being added without one.
It is deliberately syntactic: it reads the scripts, it does not run them.
"""

import re
import sys
from pathlib import Path

# A cmake that configures (-S) or builds (--build).  Anything else - --version,
# --help - touches nothing shared and is not our business.
CMAKE = re.compile(r'(?<![\w/"$])(?:cmake|"\$cm")\s')
INTERESTING = re.compile(r'(?:^|\s)(?:-S|--build)(?:\s|$)')

# What counts as being under the lock.  Two named wrappers in local.sh, two
# array prefixes in win_cross.sh, and a bare flock for anything written later.
WRITERS = ('deps_write', '"${WRITE[@]}"')
READERS = ('deps_read', '"${READ[@]}"')
PREFIXES = WRITERS + READERS + ('flock',)


def logical_lines(text):
    """Shell lines with backslash continuations joined, numbered by first line."""
    out = []
    buf = ""
    start = 0
    for n, raw in enumerate(text.split("\n"), 1):
        if not buf:
            start = n
        line = raw.rstrip("\n")
        if line.endswith("\\"):
            buf += line[:-1] + " "
            continue
        out.append((start, buf + line))
        buf = ""
    if buf:
        out.append((start, buf))
    return out


def offenders(text):
    """Lines that invoke cmake with -S or --build and do not name a wrapper."""
    bad = []
    for n, line in logical_lines(text):
        stripped = line.strip()
        if stripped.startswith("#"):
            continue
        m = CMAKE.search(stripped)
        if not m:
            continue
        if not INTERESTING.search(stripped[m.end():]):
            continue
        head = stripped[:m.start()].strip()
        # Strip a leading `&&`, `||`, `;` or an assignment prefix.
        head = re.sub(r'^(?:&&|\|\||;|\{|if|then|else)\s*', '', head).strip()
        if any(head.startswith(p) for p in PREFIXES):
            continue
        bad.append((n, stripped))
    return bad


def wrapper_shapes(text):
    """The two helpers must differ, and in the one way that matters.

    A shared lock spelt without -s is an exclusive lock that reads like a
    shared one: every build would then serialise against every other build and
    the sweep would quietly lose its parallelism, with no failure to point at.
    """
    problems = []
    w = re.search(r'deps_write\(\)\s*\{(.*?)\n\}', text, re.S)
    r = re.search(r'deps_read\(\)\s*\{(.*?)\n\}', text, re.S)
    if not w or not r:
        return ["local.sh has no deps_write/deps_read pair"]
    if re.search(r'flock\s+-s', w.group(1)):
        problems.append("deps_write takes a SHARED lock - it may rewrite the sources")
    if not re.search(r'flock\s+"\$DEPS_LOCK"', w.group(1)):
        problems.append("deps_write does not take the exclusive lock")
    if not re.search(r'flock\s+-s\s+"\$DEPS_LOCK"', r.group(1)):
        problems.append("deps_read does not take the shared lock (-s)")
    return problems


def _selftest():
    ok = 'deps_write cmake -S "$ROOT" -B "$d" -G Ninja\n'
    assert offenders(ok) == [], offenders(ok)
    ok2 = 'deps_read cmake --build "$d" --parallel 4\n'
    assert offenders(ok2) == []
    ok3 = '"${WRITE[@]}" cmake -S "$ROOT" -B "$B" \\\n    -DX=1 >/dev/null\n'
    assert offenders(ok3) == []
    ok4 = 'cmake --version | head -1\n'
    assert offenders(ok4) == []
    ok5 = '# cmake -S "$ROOT" -B "$d"\n'
    assert offenders(ok5) == []
    bad = 'cmake -S "$ROOT" -B "$d" -G Ninja\n'
    assert len(offenders(bad)) == 1, offenders(bad)
    bad2 = '    cmake --build "$d" --parallel "$JOBS"\n'
    assert len(offenders(bad2)) == 1
    # A continuation is reported at its FIRST line, not its last.
    bad3 = 'x=1\ncmake -S a \\\n  -B b\n'
    assert offenders(bad3)[0][0] == 2, offenders(bad3)
    shapes = 'deps_write() {\n  flock "$DEPS_LOCK" "$@"\n}\ndeps_read() {\n  flock -s "$DEPS_LOCK" "$@"\n}\n'
    assert wrapper_shapes(shapes) == [], wrapper_shapes(shapes)
    swapped = shapes.replace('flock "$DEPS_LOCK"', 'flock -s "$DEPS_LOCK"', 1)
    assert wrapper_shapes(swapped), "a shared write lock went unnoticed"
    unshared = shapes.replace('flock -s "$DEPS_LOCK" "$@"', 'flock "$DEPS_LOCK" "$@"')
    assert wrapper_shapes(unshared), "an exclusive read lock went unnoticed"


_selftest()


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    ci = root / "tools" / "ci"
    scripts = sorted(ci.glob("*.sh"))
    if not scripts:
        print(f"no shell scripts under {ci}", file=sys.stderr)
        return 2

    failures = []
    checked = 0
    for path in scripts:
        text = path.read_text(encoding="utf-8", errors="replace")
        for n, line in offenders(text):
            failures.append(f"{path}:{n}: cmake outside the dependency lock: {line}")
        checked += 1

    local = ci / "local.sh"
    if local.exists():
        for problem in wrapper_shapes(local.read_text(encoding="utf-8")):
            failures.append(f"{local}: {problem}")

    if failures:
        print("\n".join(failures), file=sys.stderr)
        return 1

    print(f"checked {checked} script(s) in tools/ci")
    print("OK: every cmake that configures or builds is under the dependency lock")
    return 0


if __name__ == "__main__":
    sys.exit(main())
