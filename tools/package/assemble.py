#!/usr/bin/env python3
"""One command that produces a folder you can actually run the game from.

Assembling it by hand is what went wrong. The build puts five separate things
under base/ and the executable and the game module somewhere else again, so
"copy the build output" is six or seven decisions, each of which can be got
wrong silently. Three of them were, for months: the interface documents, our
materials and our pictures never reached the install, and everything they would
have drawn looked like a rendering fault instead of a missing file.

So this copies all of it, says what it copied, and refuses quietly to invent
anything it cannot find.

    python3 tools/package/assemble.py --build build --out dist/jkx

What it does NOT do is copy the game's own data, and it should not: the launcher
finds that. jkx_launcher looks for the installations - Steam's registry key and
its library list, GOG's, the places installers used before either existed -
works out which game each directory holds by looking inside its assets, and
starts the engine with the retail folder in fs_cdpath and THIS folder in
fs_basepath. So one assembled folder serves both games, nothing is copied
anywhere, and the two never end up in one directory - which they must not,
since Academy and Outcast each ship a file called assets0.pk3 and they are not
the same file.
"""

import argparse
import os
import shutil
import sys

# Everything at the build root that a person would need to run the game, found
# by what it IS rather than by name.
#
# A list of names was tried first and was wrong within a minute: the engine here
# is jkx_ja.x86_64, not jkx_ja, because the build stamps the architecture into
# it - and it would have been jkx_ja.exe on Windows and something else again on
# an arm machine. A list of names is a list of the platforms somebody remembered.
#
# So: a regular file at the build root that is either executable or carries a
# shared-library or symbol extension. That takes the engines, the launcher, the
# game modules, SDL2.dll and the .pdb, and leaves the static libraries and
# cmake's own bookkeeping behind.
WANTED_SUFFIXES = (".dll", ".pdb", ".so")

# Not these, whatever their permissions say. Static libraries are executable on
# some systems and are of no use beside an executable; the rest is cmake's.
UNWANTED_SUFFIXES = (".a", ".lib", ".cmake", ".ninja", ".ninja_deps", ".ninja_log",
                     ".txt", ".json", ".sh", ".py")
UNWANTED_NAMES = ("CMakeCache.txt", "Makefile", "build.ninja")


def wanted_at_root(path, name):
    if name in UNWANTED_NAMES:
        return False
    lower = name.lower()
    if lower.endswith(UNWANTED_SUFFIXES):
        return False
    if ".so." in lower or lower.endswith(WANTED_SUFFIXES):
        return True
    return os.access(path, os.X_OK)


# The game modules and the renderer do not live at the build root. They are
# built under the directory their source is in - games/ja/game, code/rd-vulkan -
# and the engine looks for them BESIDE ITSELF, so they have to be flattened into
# the root here. The bench does the same thing with a cp, which is where the
# list came from: whatever smoke_headless.sh puts beside the engine is what an
# install needs beside the engine.
#
# The renderer is a file here only in a non-monolith build; in a monolith one it
# is inside the engine and there is nothing to copy. Both are fine.
# Walked rather than listed, because where inside them the file lands is the
# generator's business: Ninja puts it in games/ja/game and Visual Studio puts it
# in games/ja/game/Release, and a path written out here is a path that is right
# on one of the two.
MODULE_DIRS = (
    "games",
    "code/rd-vulkan",
)

MODULE_SUFFIXES = (".so", ".dll", ".dylib", ".pdb")


def copy_file(src, dst_root, rel):
    dst = os.path.join(dst_root, rel)
    os.makedirs(os.path.dirname(dst) or ".", exist_ok=True)
    shutil.copy2(src, dst)
    return rel


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", required=True,
                        help="the build directory (on Visual Studio, the per-config one)")
    parser.add_argument("--out", required=True, help="where to assemble it")
    parser.add_argument("--quiet", action="store_true")
    args = parser.parse_args()

    build = args.build
    out = args.out

    base = os.path.join(build, "base")
    if not os.path.isdir(base):
        print("assemble: %s has no base directory." % build, file=sys.stderr)
        print("  On Visual Studio the build output is one level down: "
              "build/Release, not build.", file=sys.stderr)
        return 1

    copied = []

    # base/, whole. Walking it rather than naming the five things inside is the
    # entire point of the tool: a sixth thing added to the build next month is
    # copied by this without anybody remembering to come back here.
    #
    # Except archives. A build directory that has been used for a local run has
    # the retail pk3s and a test fixture sitting in it, and copying those into a
    # distribution would put somebody else's data in it.
    for dirpath, _dirnames, filenames in os.walk(base):
        for filename in sorted(filenames):
            if filename.lower().endswith(".pk3"):
                continue
            full = os.path.join(dirpath, filename)
            rel = os.path.relpath(full, build).replace(os.sep, "/")
            copied.append(copy_file(full, out, rel))

    for name in sorted(os.listdir(build)):
        full = os.path.join(build, name)
        if os.path.isfile(full) and wanted_at_root(full, name):
            copied.append(copy_file(full, out, name))

    seen = set()
    for subdir in MODULE_DIRS:
        root = os.path.join(build, *subdir.split("/"))
        if not os.path.isdir(root):
            continue
        for dirpath, _dirnames, filenames in os.walk(root):
            for name in sorted(filenames):
                if not name.lower().endswith(MODULE_SUFFIXES):
                    continue
                if name in seen:
                    continue
                seen.add(name)
                copied.append(copy_file(os.path.join(dirpath, name), out, name))

    if not args.quiet:
        for rel in copied:
            print("  %s" % rel)

    binaries = [c for c in copied if "/" not in c]
    data = [c for c in copied if c.startswith("base/")]

    print("assembled %d file(s) into %s: %d binary, %d under base"
          % (len(copied), out, len(binaries), len(data)))

    if not binaries:
        print("assemble: no executable in %s - is this the right directory?" % build,
              file=sys.stderr)
        return 1

    if "base/jkx_manifest.txt" not in data:
        print("assemble: base/jkx_manifest.txt is not in the build, so the engine "
              "will not be able to check this install. Build the manifest target.",
              file=sys.stderr)
        return 1

    print()
    print("Run jkx_launcher from %s. It finds the retail installations itself" % out)
    print("and starts the right game against the right one; nothing needs copying.")

    return 0


if __name__ == "__main__":
    sys.exit(main())
