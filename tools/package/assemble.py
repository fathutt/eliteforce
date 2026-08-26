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
import subprocess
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
    parser.add_argument("--shaders",
        help="a shaders.pak to use when the build has none - SPIR-V is the "
             "same on every platform, so a cross-build can borrow one")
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

    seen = set()

    # A game module can be AT the build root as well as under its own source
    # directory - the cross-build puts them there - so the rule about where
    # they belong has to be applied in both places. It was applied in one, and
    # the Windows package came out with them at the root while the Linux one
    # had them under base/: two layouts from one tool, which is worse than
    # either.
    for name in sorted(os.listdir(build)):
        full = os.path.join(build, name)
        if os.path.isfile(full) and wanted_at_root(full, name):
            if name.lower().endswith(MODULE_SUFFIXES) and "game" in name.lower():
                seen.add(name)
                copied.append(copy_file(full, out, "base/" + name))
            else:
                copied.append(copy_file(full, out, name))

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

                # THE GAME MODULES GO UNDER base/, and that is where the engine
                # looks for them FIRST.
                #
                # Sys_LoadDllFromPaths makes three passes - the mod directory,
                # then BASEGAME, then the root - so a module at the root is
                # found on the third, after two misses that are printed when
                # anything else goes wrong and read as a broken install. Under
                # base/ it is found on the pass meant for it.
                #
                # Only the game modules. The renderer is loaded by a different
                # search and SDL2.dll by the operating system's own, which looks
                # beside the executable and nowhere else - moving that one would
                # mean the engine did not start at all.
                where = ( "base/" + name ) if "game" in name.lower() else name

                copied.append(copy_file(os.path.join(dirpath, name), out, where))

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

    # SHADERS.PAK, OR NOTHING AT ALL.
    #
    # Every Vulkan shader is compiled to SPIR-V by the build and packed into
    # this one file; there is no compiling at runtime. Without it the renderer
    # calls Com_Error on the first frame - so a folder assembled without it is
    # not a folder that runs badly, it is a folder that does not start.
    #
    # This is not hypothetical. The Windows cross-build turns the shader
    # toolchain off because MinGW has no glslc, and every Windows package built
    # from it was assembled, zipped and delivered without a word. The manifest
    # was supposed to catch exactly this and could not: the only thing that
    # reads a manifest is the engine, and the engine never got far enough to
    # read one.
    #
    # SPIR-V does not depend on the platform. So the answer to a build with no
    # shaders is to take the file from a build that has one, and --shaders is
    # how - refusing outright would make an honest cross-build impossible to
    # package at all.
    if "base/shaders.pak" not in data:
        if args.shaders and os.path.isfile(args.shaders):
            copied.append(copy_file(args.shaders, out, "base/shaders.pak"))
            print("  base/shaders.pak (from %s)" % args.shaders)

            # AND THE MANIFEST IS WRITTEN AGAIN, because it was written by a
            # build that did not have this file. A manifest that does not
            # describe what is beside it is worse than none: it is the thing
            # the engine trusts to tell it what should have arrived.
            here = os.path.dirname(os.path.abspath(__file__))
            base = os.path.join(out, "base")

            if subprocess.call([sys.executable,
                    os.path.join(here, "manifest.py"), base]) != 0:
                print("assemble: could not write the manifest again after "
                      "adding shaders.pak", file=sys.stderr)
                return 1
        else:
            print("assemble: base/shaders.pak is not in %s, and nothing was "
                  "given with --shaders." % build, file=sys.stderr)
            print("Every Vulkan shader is compiled into that file at build "
                  "time and none is compiled at runtime, so this folder would "
                  "not start at all. SPIR-V is the same on every platform: "
                  "point --shaders at the one from a build that has it.",
                  file=sys.stderr)
            return 1

    print()
    print("Run jkx_launcher from %s. It finds the retail installations itself" % out)
    print("and starts the right game against the right one; nothing needs copying.")

    return 0


if __name__ == "__main__":
    sys.exit(main())
