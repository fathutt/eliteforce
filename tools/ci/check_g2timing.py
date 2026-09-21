#!/usr/bin/env python3
"""The two Ghoul2 debug blocks compile with their define switched on.

WHY THIS FILE EXISTS. Two blocks in this tree are guarded by
#define DEBUG_G2_TIMING (0):

    src/render/vulkan/tr_ghoul2.cpp
    src/render/ghoul2/G2_bones.cpp

Both call Com_OPrintf, which is DEFINED in src/render/vulkan/tr_subs.cpp - a file
that exists because the renderer used to be a separate binary - and was
DECLARED nowhere at all. So neither block had compiled since the two binaries
became one, and nobody could tell "switched off" from "broken" by looking,
because nothing ever built them. Measured by setting the define to 1:

    tr_ghoul2.cpp:1638  error: 'Com_OPrintf' was not declared in this scope
    G2_bones.cpp:859    the same

That is the same defect as a check that cannot fail, one floor down: a tool
whose justification cannot be made to break.

THE COMMAND LINE COMES OUT OF THE BUILD, not out of this file. A checker with
its own idea of the include paths, the standard and the defines proves
something about a build that does not exist. compile_commands.json is what the
build actually ran, and local.sh asks cmake to write it.

Two front-end runs with -fsyntax-only. No linking, no objects.

Usage:
    tools/ci/check_g2timing.py [build-directory]

Default build directory: /tmp/df3-local/release, or $DF3_BUILD.
"""

from __future__ import annotations

import json
import os
import shlex
import subprocess
import sys
from pathlib import Path

WANTED = (
    "src/render/vulkan/tr_ghoul2.cpp",
    "src/render/ghoul2/G2_bones.cpp",
)

DEFINE = "-DDEBUG_G2_TIMING=1"


def main() -> int:
    build = Path(sys.argv[1] if len(sys.argv) > 1
                 else os.environ.get("DF3_BUILD", "/tmp/df3-local/release"))
    db = build / "compile_commands.json"

    # A CHECKER THAT ANSWERS OK WHEN IT DID NOTHING IS THE SHAPE THIS FILE
    # EXISTS TO PREVENT, so a missing database is a failure and not a skip.
    if not db.is_file():
        print(f"no {db} - build the release stage first, or point this at a "
              f"build directory that has one", file=sys.stderr)
        return 2

    entries = json.loads(db.read_text())
    by_file = {}
    for e in entries:
        path = Path(e.get("file", ""))
        for wanted in WANTED:
            if str(path).replace("\\", "/").endswith(wanted):
                by_file[wanted] = e

    missing = [w for w in WANTED if w not in by_file]
    if missing:
        for w in missing:
            print(f"{w} is not in the build at all", file=sys.stderr)
        return 2

    failed = 0
    for wanted in WANTED:
        e = by_file[wanted]
        argv = shlex.split(e["command"]) if "command" in e else list(e["arguments"])

        # Drop what makes it produce an object, add the define and ask for the
        # front end only.
        out = []
        skip = False
        for arg in argv:
            if skip:
                skip = False
                continue
            if arg in ("-o", "-MF", "-MT", "-MQ"):
                skip = True
                continue
            if arg in ("-c", "-MD", "-MMD"):
                continue
            out.append(arg)
        out += [DEFINE, "-fsyntax-only"]

        r = subprocess.run(out, cwd=e.get("directory", str(build)),
                           capture_output=True, text=True)
        if r.returncode != 0:
            failed += 1
            print(f"{wanted}: does not compile with DEBUG_G2_TIMING at 1")
            # LEAD WITH THE ERRORS. This tree's warnings come first in the
            # output, so printing the first dozen lines printed those and not
            # the reason - measured while mutating this file.
            lines = [l for l in r.stderr.splitlines() if "error:" in l]
            for line in (lines or r.stderr.splitlines())[:12]:
                print("  " + line)

    if failed:
        print()
        print("These blocks are switched off, not deleted, so they have to keep")
        print("building. A block that cannot be compiled is one nobody can tell")
        print("from a block that was removed.")
        return 1

    print(f"OK: {len(WANTED)} debug block(s) still compile with their define at 1")
    return 0


if __name__ == "__main__":
    sys.exit(main())
