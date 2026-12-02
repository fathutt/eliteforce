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

    python3 tools/package/assemble.py --build build --out dist/df3

What it does NOT do is copy the game's own data, and it should not: the launcher
finds that. df3_launcher looks for the installations - Steam's registry key and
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
# is df3_ja.x86_64, not df3_ja, because the build stamps the architecture into
# it - and it would have been df3_ja.exe on Windows and something else again on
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


# WHAT THIS BUILD ACTUALLY PRODUCED, ASKED OF THE BUILD SYSTEM - CI-15.
#
# Selecting binaries by walking the directory answers "what is lying here",
# which is not the same question. Found 27.08 assembling a Windows package by
# hand: beside the two fresh executables lay df3_ja.x86_64.exe,
# df3_jo.x86_64.exe and jospgamex86_64.dll from a month earlier - leftovers
# from before the one-binary work, when there were two engines. All three went
# into the package. The tree builds exactly two targets at the root, so the
# tool shipped what that build did not make.
#
# CI never sees it: the runner always has an empty directory, which is exactly
# why a person building by hand is the one who gets hurt.
#
# ninja knows the answer and writes it down. Every link step is a line
#     build <output>: CXX_EXECUTABLE_LINKER__... or CXX_SHARED_LIBRARY_LINKER__...
# and the outputs with no directory separator in them are the root binaries.
# Where there is no build.ninja - the Makefile generator, an unpacked tree -
# this returns None and the caller keeps the old behaviour, out loud.
LINKER_RULES = ("CXX_EXECUTABLE_LINKER", "C_EXECUTABLE_LINKER",
                "CXX_SHARED_LIBRARY_LINKER", "C_SHARED_LIBRARY_LINKER")


def build_outputs(build):
    ninja = os.path.join(build, "build.ninja")
    if not os.path.isfile(ninja):
        return None

    outputs = set()
    try:
        with open(ninja, "r", errors="replace") as f:
            for line in f:
                if not line.startswith("build "):
                    continue
                head, sep, tail = line[6:].partition(": ")
                if not sep:
                    continue
                rule = tail.split(" ", 1)[0]
                if not rule.startswith(LINKER_RULES):
                    continue
                for out_name in head.split():
                    outputs.add(os.path.basename(out_name))
    except OSError:
        return None

    # An empty set means the file was not what we think it is. Refusing to
    # filter is better than filtering everything away.
    return outputs or None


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
# built under the directory their source is in - src/game/ja/game, src/render/vulkan -
# and the engine looks for them BESIDE ITSELF, so they have to be flattened into
# the root here. The bench does the same thing with a cp, which is where the
# list came from: whatever smoke_headless.sh puts beside the engine is what an
# install needs beside the engine.
#
# The renderer is a file here only in a non-monolith build; in a monolith one it
# is inside the engine and there is nothing to copy. Both are fine.
# Walked rather than listed, because where inside them the file lands is the
# generator's business: Ninja puts it in src/game/ja/game and Visual Studio puts it
# in src/game/ja/game/Release, and a path written out here is a path that is right
# on one of the two.
MODULE_DIRS = (
    "src/game",   # REPO-01: the build tree mirrors the source tree
    "src/render/vulkan",
)

MODULE_SUFFIXES = (".so", ".dll", ".dylib", ".pdb")


# The PDB the build made and the package did not take.
#
# THIS IS CI-16, and it cost a whole crash report. Every frame of our own binary
# in the report from the user's machine was a bare address - df3.x86_64+0x57a544
# - because dbghelp finds symbols by looking for a PDB BESIDE the module, and
# the archive that was delivered had not one .pdb in it. The build had them:
# CMakeLists asks for /Z7 and /DEBUG precisely so that it would, and this tool
# copies anything ending in .pdb. The package simply had not been made by this
# tool.
#
# So the tool says so. Not "there are no symbols here" - a MinGW cross-build
# genuinely makes none, it carries DWARF inside the executable, and refusing to
# package that would be refusing the only Windows build this project can make
# on Linux. The claim is narrower and cannot be wrong: THE BUILD MADE A PDB FOR
# THIS MODULE AND THE PACKAGE DOES NOT HAVE IT. Nothing else can produce that
# state except a package assembled by hand.
def iter_module_files(build, subdir):
    """Yield (full_path, name) for shared libraries/PDBs under subdir.

    Single-config generators (Ninja, Make) place targets under <build>/<subdir>/...
    Visual Studio multi-config generators pass --build <root>/<Config>, while the
    subdirectory targets live under <root>/<subdir>/.../<Config>/.
    """
    direct = os.path.join(build, *subdir.split("/"))
    if os.path.isdir(direct):
        for dirpath, _dirnames, filenames in os.walk(direct):
            for name in sorted(filenames):
                yield os.path.join(dirpath, name), name
        return

    abs_build = os.path.abspath(build)
    parent = os.path.dirname(abs_build)
    cfg = os.path.basename(abs_build)
    sibling = os.path.join(parent, *subdir.split("/"))
    if cfg and parent != abs_build and os.path.isdir(sibling):
        for dirpath, _dirnames, filenames in os.walk(sibling):
            if os.path.basename(dirpath) != cfg:
                continue
            for name in sorted(filenames):
                yield os.path.join(dirpath, name), name


def missing_symbols(build, out, copied):
    made = {}

    def record_pdb(dirpath, name):
        lower = name.lower()
        if not lower.endswith(".pdb"):
            return
        # vc140.pdb and friends are the compiler's own scratch, one per
        # object directory, and they are of no use to anybody debugging a
        # crash. Named by the pattern rather than by the number because the
        # number is the toolset's.
        if lower.startswith("vc") and lower[2:-4].isdigit():
            return
        made[lower[:-4]] = os.path.join(dirpath, name)

    for dirpath, _dirnames, filenames in os.walk(build):
        for name in filenames:
            record_pdb(dirpath, name)

    for subdir in MODULE_DIRS:
        for full, name in iter_module_files(build, subdir):
            record_pdb(os.path.dirname(full), name)

    if not made:
        return [], 0

    missing = []

    for rel in copied:
        lower = rel.lower()

        if not ( lower.endswith(".exe") or lower.endswith(".dll") ):
            continue

        stem = os.path.basename(lower).rsplit(".", 1)[0]

        if stem not in made:
            continue

        # Beside the module and nowhere else: dbghelp looks in the module's own
        # directory, so a PDB at the root is no use to a game module under
        # base/ and the other way round.
        want = rel.rsplit(".", 1)[0] + ".pdb"

        if not os.path.isfile(os.path.join(out, *want.split("/"))):
            missing.append(want)

    return missing, len(made)


def copy_file(src, dst_root, rel):
    dst = os.path.join(dst_root, rel)
    os.makedirs(os.path.dirname(dst) or ".", exist_ok=True)
    shutil.copy2(src, dst)
    return rel


def selftest():
    """The three states the symbol check has to tell apart.

    Written down here rather than trusted to a package, because the only
    package that can show the failing one is a package somebody made by hand -
    which is exactly the thing this exists to catch and exactly the thing CI
    never builds.
    """
    import tempfile

    failures = []

    def check(condition, what):
        print(("ok   " if condition else "FAIL ") + what)
        if not condition:
            failures.append(what)

    with tempfile.TemporaryDirectory() as tmp:
        build = os.path.join(tmp, "build")
        out = os.path.join(tmp, "out")

        os.makedirs(os.path.join(build, "src", "render", "vulkan"))
        os.makedirs(out)

        for path in ( os.path.join(build, "df3.exe"),
                      os.path.join(build, "df3.pdb"),
                      os.path.join(build, "SDL3.dll"),
                      os.path.join(build, "src", "render", "vulkan", "vc143.pdb") ):
            open(path, "wb").write(b"x")

        copied = [ "df3.exe", "SDL3.dll" ]

        # Nothing copied yet: the PDB was made and is not beside the module.
        missing, made = missing_symbols(build, out, copied)
        check(missing == [ "df3.pdb" ] and made == 1,
              "a PDB the build made and the package left behind is named")

        # SDL3.dll has no PDB in the build and is not complained about: a
        # third-party module with no symbols is not a defect, and a check that
        # said so would be a check nobody could satisfy.
        check("SDL3.pdb" not in missing,
              "a module the build made no PDB for is not asked for one")

        # vc143.pdb is the compiler's scratch and must not be counted as a
        # symbol file for anything.
        check(made == 1, "the compiler's own vcNNN.pdb is not counted")

        open(os.path.join(out, "df3.pdb"), "wb").write(b"x")
        missing, made = missing_symbols(build, out, copied)
        check(missing == [], "a PDB beside its module passes")

        # And beside it, not merely somewhere. A game module goes under base/
        # and dbghelp will not look at the root for it.
        os.makedirs(os.path.join(build, "src", "game", "ja", "game"))
        open(os.path.join(build, "src", "game", "ja", "game", "jagamex86.dll"), "wb").write(b"x")
        open(os.path.join(build, "src", "game", "ja", "game", "jagamex86.pdb"), "wb").write(b"x")
        open(os.path.join(out, "jagamex86.pdb"), "wb").write(b"x")

        missing, made = missing_symbols(build, out, copied + [ "base/jagamex86.dll" ])
        check(missing == [ "base/jagamex86.pdb" ],
              "a PDB at the root does not answer for a module under base/")

        # A build with no symbols at all says nothing, which is the MinGW case.
        empty = os.path.join(tmp, "mingw")
        os.makedirs(empty)
        open(os.path.join(empty, "df3.exe"), "wb").write(b"x")
        missing, made = missing_symbols(empty, out, [ "df3.exe" ])
        check(missing == [] and made == 0,
              "a build that makes no PDB at all is not a failure")

        # Visual Studio multi-config layout: --build build/Release while game
        # modules live under build/src/game/ja/game/Release/.
        vs_root = os.path.join(tmp, "vs")
        vs_cfg = os.path.join(vs_root, "Release")
        vs_game = os.path.join(vs_root, "src", "game", "ja", "game", "Release")
        vs_out = os.path.join(tmp, "vs_out")
        os.makedirs(vs_cfg)
        os.makedirs(vs_game)
        os.makedirs(os.path.join(vs_out, "base"))
        open(os.path.join(vs_game, "jagamex86_64.dll"), "wb").write(b"x")
        open(os.path.join(vs_game, "jagamex86_64.pdb"), "wb").write(b"x")
        found_vs = [name for _, name in iter_module_files(vs_cfg, "src/game")]
        check("jagamex86_64.dll" in found_vs and "jagamex86_64.pdb" in found_vs,
              "Visual Studio multi-config finds modules under ../src/game/.../<Config>")
        missing, made = missing_symbols(vs_cfg, vs_out, ["base/jagamex86_64.dll"])
        check(missing == ["base/jagamex86_64.pdb"] and made == 1,
              "Visual Studio multi-config detects missing game PDB under base/")

    if failures:
        print("%d selftest failure(s)" % len(failures), file=sys.stderr)
        return 1

    print("assemble: symbol check, %d state(s) told apart" % 8)
    return 0


def main():
    if "--selftest" in sys.argv[1:]:
        return selftest()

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
    produced = build_outputs(build)
    if produced is None and not args.quiet:
        print("assemble: no build.ninja here, so the binaries are whatever lies "
              "in the directory - see CI-15")

    strangers = []
    for name in sorted(os.listdir(build)):
        full = os.path.join(build, name)
        if os.path.isfile(full) and wanted_at_root(full, name):
            if produced is not None and name not in produced:
                strangers.append(name)
                continue
            if name.lower().endswith(MODULE_SUFFIXES) and "game" in name.lower():
                seen.add(name)
                copied.append(copy_file(full, out, "base/" + name))
            else:
                copied.append(copy_file(full, out, name))

    for subdir in MODULE_DIRS:
        for full, name in iter_module_files(build, subdir):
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
            # search and SDL3.dll by the operating system's own, which looks
            # beside the executable and nowhere else - moving that one would
            # mean the engine did not start at all.
            where = ( "base/" + name ) if "game" in name.lower() else name

            copied.append(copy_file(full, out, where))

    if not args.quiet:
        for rel in copied:
            print("  %s" % rel)

    if strangers and not args.quiet:
        print("assemble: left behind %d file(s) this build did not produce: %s"
              % (len(strangers), ", ".join(strangers)))

    binaries = [c for c in copied if "/" not in c]
    data = [c for c in copied if c.startswith("base/")]

    print("assembled %d file(s) into %s: %d binary, %d under base"
          % (len(copied), out, len(binaries), len(data)))

    if not binaries:
        print("assemble: no executable in %s - is this the right directory?" % build,
              file=sys.stderr)
        return 1

    missing, made = missing_symbols(build, out, copied)

    if missing:
        print("assemble: this build made %d symbol file(s) and the package is "
              "missing %d of them:" % (made, len(missing)), file=sys.stderr)
        for rel in missing:
            print("  %s" % rel, file=sys.stderr)
        print("dbghelp finds a PDB by looking beside the module, so without "
              "these every frame of our own code in a crash report is a bare "
              "address and somebody has to symbolise it by hand. That is what "
              "happened to the first report from a player's machine.",
              file=sys.stderr)
        return 1

    if made:
        print("symbols: %d file(s), one beside every module that has one" % made)
    else:
        print("symbols: no separate file in this build - a Linux .so and a "
              "MinGW .exe both carry their debug information inside")

    if "base/df3_manifest.txt" not in data:
        print("assemble: base/df3_manifest.txt is not in the build, so the engine "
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
                    os.path.join(here, "manifest.py"), "--require-all", base]) != 0:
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
    print("Run df3_launcher from %s. It finds the retail installations itself" % out)
    print("and starts the right game against the right one; nothing needs copying.")

    return 0


if __name__ == "__main__":
    sys.exit(main())
