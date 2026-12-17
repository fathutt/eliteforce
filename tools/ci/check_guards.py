#!/usr/bin/env python3
"""A function defined inside a #ifdef whose callers are outside it."""

import os
import re
import sys

BASELINE = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                        "guards_baseline.txt")

# Directories that hold somebody else's code. Their conditionals are their own
# business and we do not get to have an opinion about them.
SKIP_DIRS = ("/third_party/", "/lib/", "/libs/", "/deps/", "/external/",
             "/build/", "/_deps/", "/rmlui/", "/jolt/", "/sdl/")

# Not calls, whatever they look like.
KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "catch",
            "defined", "else", "do", "case", "and", "or", "not"}

OPEN = re.compile(r"^\s*#\s*(?:if|ifdef|ifndef)\b\s*(.*)$")
END = re.compile(r"^\s*#\s*endif\b")
FUNC = re.compile(r"^\s*(?:static\s+|inline\s+|extern\s+)*"
                  r"[A-Za-z_][\w:<>,\s\*&]*?\b(\w+)\s*\(")
SYMBOL = re.compile(r"\b([A-Z][A-Z0-9_]{2,})\b")
CALL = re.compile(r"\b(\w+)\s*\(")


def strip_comments(text):
    """Comments and string literals out, newlines kept so line numbers hold."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
        elif c in "\"'":
            quote = c
            i += 1
            while i < n and text[i] != quote:
                if text[i] == "\\":
                    i += 1
                i += 1
            i += 1
            out.append("0")
        else:
            out.append(c)
            i += 1
    return "".join(out)


def scan(path):
    try:
        raw = open(path, encoding="utf-8", errors="replace").read()
    except OSError:
        return []
    lines = strip_comments(raw).split("\n")

    stack = []
    definitions = {}
    calls = {}
    depth = 0

    for number, line in enumerate(lines, 1):
        opened = OPEN.match(line)
        if opened:
            stack.append(set(SYMBOL.findall(opened.group(1))))
        elif END.match(line):
            if stack:
                stack.pop()

        guard = set()
        for frame in stack:
            guard |= frame

        stripped = line.strip()
        if depth == 0 and stripped and not stripped.startswith("#"):
            found = FUNC.match(line)
            if found and found.group(1) not in KEYWORDS:
                definitions.setdefault(found.group(1), guard)

        for name in CALL.findall(line):
            if name not in KEYWORDS:
                calls.setdefault(name, []).append((number, guard))

        depth = max(0, depth + line.count("{") - line.count("}"))

    out = []
    for name, guard in definitions.items():
        if not guard:
            continue
        for number, at in calls.get(name, []):
            # The definition's guard must be implied by the caller's. A caller
            # under MORE conditions than the definition is fine.
            if not guard <= at:
                out.append("%s %s %s" % (name, ",".join(sorted(guard)),
                                         ",".join(sorted(at)) or "-"))
                break
    return out


def collect(root):
    found = []
    for dirpath, _dirs, names in os.walk(root):
        posix = dirpath.replace(os.sep, "/").lower() + "/"
        if any(skip in posix for skip in SKIP_DIRS):
            continue
        for name in sorted(names):
            if not name.endswith((".c", ".cpp")):
                continue
            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, root).replace(os.sep, "/")
            for entry in scan(path):
                found.append("%s %s" % (rel, entry))
    return sorted(found)


def read_baseline():
    if not os.path.exists(BASELINE):
        return []
    out = []
    for line in open(BASELINE, encoding="utf-8"):
        line = line.split("#", 1)[0].strip()
        if line:
            out.append(line)
    return sorted(out)


def main(argv):
    root = argv[1] if len(argv) > 1 else "."
    found = collect(root)

    if "--update" in argv:
        with open(BASELINE, "w", encoding="utf-8") as handle:
            handle.write(
                "# Functions defined inside a #ifdef and called outside it.\n"
                "# See check_guards.py. THIS LIST MAY SHRINK AND MAY NEVER\n"
                "# GROW: every line is a preprocessor symbol that cannot be\n"
                "# turned off without breaking the build.\n"
                "#\n"
                "# file  function  guard-of-the-definition  guard-of-a-caller\n")
            for line in found:
                handle.write(line + "\n")
        print("wrote %d line(s) to %s" % (len(found), BASELINE))
        return 0

    baseline = read_baseline()
    new = [line for line in found if line not in baseline]
    gone = [line for line in baseline if line not in found]

    if new:
        print("a function is defined inside a #ifdef and called outside it:",
              file=sys.stderr)
        for line in new:
            print("  %s" % line, file=sys.stderr)
        print("", file=sys.stderr)
        print("The symbol in the third column cannot be turned off: the build "
              "loses the definition and keeps the call. Move the definition "
              "out of the conditional, or put the caller inside it. If this is "
              "deliberate, say so in guards_baseline.txt with "
              "check_guards.py --update.", file=sys.stderr)
        return 1

    if gone:
        print("%d baseline entry(s) no longer present - run "
              "check_guards.py --update:" % len(gone))
        for line in gone:
            print("  %s" % line)

    if len(found) < 1:
        print("check_guards: 0 guarded definitions scanned (expected >= 1)", file=sys.stderr)
        return 1

    print("checked %d guarded definition(s) against the baseline" % len(found))
    print("OK: no function is defined under a condition its callers are not")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
