#!/usr/bin/env python3
"""A tool that names a source path must name one that exists.

WHY THIS EXISTS. A file merged into src/game/common is invisible to any tool that
spells the per-game path, and NOTHING CATCHES IT: a tool is not compiled, so the
build cannot see the breakage, and a tool outside every lane is not run either.

Measured 15 September, after weapons.h moved:

  tools/verify/make_item_tables.py  opened src/game/jo/game/weapons.h and died -
    caught only because the smoke lane runs it, which is why smokejo and smoke
    both went red on a change that compiled perfectly.

  tools/verify/scan_syscall_arity.py and scan_tramp_const.py  opened
    src/game/jo/cgame/cg_syscalls.cpp, which moved into src/game/common the day
    before. They are in no lane, so they had been dying on every run since,
    and nothing said so.

So: every literal path under games/ or code/ that appears in a tool has to
exist. A path built at run time - joined from a variable, or a %s that this
check cannot resolve - is not examined, which is why the two scans above now
look for the per-game copy and fall back to the shared one rather than
spelling either.

WHAT THIS IS NOT. It does not check that the tool USES the path correctly, and
it does not run the tools. It checks the one thing that a merge breaks
silently: a name that no longer names anything.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOLS = os.path.join(ROOT, "tools")
SUFFIXES = (".py", ".sh")

# A quoted path that starts at one of the tree's own top directories and looks
# like a file rather than a directory. Anything with a format specifier, a shell
# or python variable, or a glob in it is left alone - it is built at run time
# and this check cannot say what it becomes.
PATH_RE = re.compile(r"""['"]((?:src|assets/shaders|packaging)/[A-Za-z0-9_./-]+\.[A-Za-z0-9_]+)['"]""")
DYNAMIC = re.compile(r"%s|%d|\$\{|\$\(|\*|\?")


def main():
    if not os.path.isdir(TOOLS):
        print("check_tool_paths: %s is not there, so this check is looking at "
              "the wrong tree" % os.path.relpath(TOOLS, ROOT))
        return 1

    bad = []
    checked = 0
    paths = 0

    for dirpath, dirnames, filenames in os.walk(TOOLS):
        if "__pycache__" in dirpath:
            continue
        for name in sorted(filenames):
            if not name.endswith(SUFFIXES):
                continue
            rel_tool = os.path.relpath(os.path.join(dirpath, name), ROOT)
            checked += 1
            with open(os.path.join(dirpath, name), encoding="utf-8",
                      errors="replace") as f:
                text = f.read()
            for match in PATH_RE.finditer(text):
                spelled = match.group(1)
                if DYNAMIC.search(spelled):
                    continue
                paths += 1
                if os.path.exists(os.path.join(ROOT, spelled)):
                    continue
                line = text.count("\n", 0, match.start()) + 1
                bad.append((rel_tool.replace(os.sep, "/"), line, spelled))

    if bad:
        print("check_tool_paths: a tool names a source path that is not there")
        print("  A file merged into src/game/common keeps its name and loses its "
              "old path, and nothing compiles a tool.")
        for tool, line, spelled in bad:
            print("    %s:%d  %s" % (tool, line, spelled))
        return 1

    if paths == 0:
        print("check_tool_paths: not one literal source path was found in "
              "tools/, so this check measured nothing")
        return 1

    print("checked %d tool(s), %d literal source path(s)" % (checked, paths))
    print("OK: every one of them exists")
    return 0


if __name__ == "__main__":
    sys.exit(main())
