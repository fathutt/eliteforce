#!/usr/bin/env python3
"""Keep the CMake source lists honest about what is on disk.

An unbuilt source file is worse than a deleted one. It reads as live code, it
turns up in searches, it gets edited - and none of that reaches a binary, so
nothing ever says so. This check exists because the renderer's list had drifted
that way: five sources on disk it never mentioned, including three added by this
project, and nineteen vendored Vulkan headers deleted when the renderer moved to
volk.

The renderer was checked from the start. The gamecode was not, and it had
drifted the same way: code/game/g_vehicleLoad.cpp - a 435-line predecessor of
the 1715-line bg_vehicleLoad.cpp that is actually built - plus three files in
src/game/jo/icarus, all four in no source list and included by nothing. Deleting a
file that nothing compiles cannot change a binary, which is exactly why nobody
noticed them for years.

src/core was added last and found the third instance immediately:
hstring.cpp and hstring.h, 14 KB of a string-interning class that nothing
compiles and nothing includes. The one every caller actually uses is
src/core/rufl/hstring.h, which is what all four source lists name.

A fourth instance had a different shape and this gate said "OK" straight past
it: a whole top-level directory, ui/, holding one 397-line menudef.h that was
the multiplayer menu definitions from Jedi Academy. No CMakeLists mentioned the
directory at all, so there was no list for it to be missing from. The two
#include "menudef.h" in the old code/ui both resolved beside their own source.
The
per-directory check above cannot see this, because it only looks where it is
told to look - so there is now a second check that asks the opposite question:
is there a directory holding sources that no CMakeLists names anywhere.

It also refuses project files for any build system that is not CMake, which is
a different question asked for the same reason - see the note beside the list.

The rule is one-directional where it has to be: every .cpp and .c under a
watched directory must be listed, and every path listed must exist. Headers are
not required to be listed - the lists carry them for IDE grouping, not for
correctness - but a listed header that no longer exists is still an error.
"""

import re
import sys
from pathlib import Path, PurePosixPath


class Watched:
    """One directory, and every CMakeLists that is allowed to build out of it.

    Usually that is one file. src/core is the exception and the reason this
    takes a list: its sources are split four ways - the engine builds most of
    them, the renderer builds matcomp.cpp, and both game libraries build
    tri_coll_test.cpp - so asking any single list about that directory would
    report the other three lists' files as unbuilt.
    """

    def __init__(self, cmake, root: str, prefix: str, skip=()):
        self.cmakes = [Path(c) for c in ([cmake] if isinstance(cmake, str) else cmake)]
        self.cmake = self.cmakes[0]
        self.root = Path(root)
        self.prefix = prefix
        self.skip = set(skip)

    def listed(self, text: str) -> set[str]:
        # The directory as the CMakeLists spells it: relative to the variable's
        # own directory, not just the last component. The last component was
        # enough while every watched directory sat exactly one level below its
        # variable (${CodeDir}/rd-vulkan); REPO-01 put the renderer two levels
        # below one (${SrcDir}/render/vulkan) and the old pattern matched nothing.
        var = self.prefix[2:-1]
        base = DIR_VARS.get(var)
        rel = (self.root.relative_to(base).as_posix()
               if base not in (None, ".") else self.root.as_posix())
        pattern = r'\$\{%s\}/%s/([^"]+)"' % (re.escape(var), re.escape(rel))
        return set(re.findall(pattern, text))

    def on_disk(self) -> set[str]:
        found = set()
        for path in self.root.rglob("*"):
            if not path.is_file() or path.suffix not in SOURCE_SUFFIXES:
                continue
            rel = path.relative_to(self.root)
            if self.skip & set(rel.parts):
                continue
            found.add(rel.as_posix())
        return found


SOURCE_SUFFIXES = {".cpp", ".c"}

# Project files for a build system this tree does not use.
#
# One of these was found by reading, not by any check: src/game/ja/game/game.vcproj,
# 3906 lines of a Visual Studio 2008 project, referenced by nothing, still naming
# an output called jagamex86.dll. It survived every rename in this project
# because a rename sweeps sources and it is not one, and it survived the source
# list gate above because that gate only looks at .cpp and .c.
#
# The failure mode is the same as an unbuilt source and worse: someone opens it,
# it looks like how this is built, and it has not been since CMake arrived. This
# tree builds with CMake and only CMake, so anything on this list is either a
# second answer to that question or a leftover, and both are worth failing over.
FOREIGN_BUILD_FILES = {".vcproj", ".vcxproj", ".sln", ".dsp", ".dsw", ".pro"}
FOREIGN_BUILD_NAMES = {"Makefile.am", "configure.ac", "SConstruct", "meson.build"}
SKIP_DIRS = {"third_party", ".git"}

# shaders/ is built by tools/shadergen and checked by its own gate.
WATCHED = [
    Watched("src/render/vulkan/CMakeLists.txt", "src/render/vulkan", "${SrcDir}",
            skip={"shaders"}),
    Watched("src/game/ja/CMakeLists.txt", "src/game/ja/sim", "${JADir}"),
    Watched("src/game/ja/CMakeLists.txt", "src/game/ja/cgame", "${JADir}"),
    Watched("src/game/ja/CMakeLists.txt", "src/game/ja/icarus", "${JADir}"),
    Watched("src/game/jo/CMakeLists.txt", "src/game/jo/sim", "${JODir}"),
    Watched("src/game/jo/CMakeLists.txt", "src/game/jo/cgame", "${JODir}"),
    Watched("src/game/jo/CMakeLists.txt", "src/game/jo/icarus", "${JODir}"),
    # The shared gamecode is listed in the ROOT CMakeLists, not in either game's,
    # so that neither game owns the list of what both compile.
    Watched("CMakeLists.txt", "src/game/common/sim", "${GameCommonDir}"),
    Watched("CMakeLists.txt", "src/game/common/cgame", "${GameCommonDir}"),
    Watched("CMakeLists.txt", "src/game/common/icarus", "${GameCommonDir}"),
    Watched("CMakeLists.txt", "src/game/common/script", "${GameCommonDir}"),
    # REPO-01 merged shared/qcommon into src/core, and those four sources
    # (q_color, q_math, q_string, safe/string) are listed in the ROOT
    # CMakeLists, which every target shares - so the root list is one of the
    # lists allowed to build out of src/core now. shared/qcommon was never
    # watched at all before the merge, so this is coverage gained, not kept.
    Watched(["src/CMakeLists.txt", "src/render/vulkan/CMakeLists.txt",
             "src/game/ja/CMakeLists.txt", "src/game/jo/CMakeLists.txt",
             "CMakeLists.txt"],
            "src/core", "${SrcDir}"),
    Watched("src/CMakeLists.txt", "src/asset", "${SrcDir}"),
]


# Directories that hold sources for reasons other than being compiled into the
# engine or a game: the gates and the bench, the unit tests, and the shader
# sources that tools/shadergen owns.
NOT_BUILT_BY_CMAKE = ("tools/", "tests/", "assets/", "assets/shaders/")

# The path variables the top-level CMakeLists defines, so a quoted "${CodeDir}/ui"
# can be turned back into a directory on disk.
DIR_VARS = {
    "SrcDir": "src",
    "JADir": "src/game/ja",
    "JODir": "src/game/jo",
    # ARC-03's destination: the gamecode both games compile. It is named in the
    # root CMakeLists only, which is deliberate - two lists of what is shared is
    # how the two stop being the same list.
    "GameCommonDir": "src/game/common",
    # packaging/windows is named as ${CMAKE_SOURCE_DIR}/packaging/... (REPO-01)
    "CMAKE_SOURCE_DIR": ".",
    "ThirdPartyDir": "third_party",
}

QUOTED = re.compile(r'"([^"\n]+)"')


def cmake_named_dirs(root: Path) -> set[str]:
    """Every directory any CMakeLists names, as a repo-relative posix path."""
    named: set[str] = set()
    for cmake in root.rglob("CMakeLists.txt"):
        if SKIP_DIRS & set(cmake.parts) or "build" in cmake.parts:
            continue
        here = cmake.parent.relative_to(root).as_posix()
        text = cmake.read_text(encoding="utf-8", errors="replace")
        for quoted in QUOTED.findall(text):
            path = quoted
            for var, value in DIR_VARS.items():
                path = path.replace("${%s}" % var, value)
            if "${" in path:
                continue
            if not path.startswith(tuple(DIR_VARS.values())):
                # relative to the CMakeLists that names it
                path = f"{here}/{path}" if here != "." else path
            parts = PurePosixPath(path).parts
            for i in range(1, len(parts)):
                named.add("/".join(parts[:i]))
    return named


def unnamed_source_dirs(root: Path) -> list[str]:
    """Directories holding sources that no CMakeLists mentions at all."""
    named = cmake_named_dirs(root)
    orphans = set()
    for path in root.rglob("*"):
        if not path.is_file() or path.suffix not in SOURCE_SUFFIXES | {".h", ".hpp"}:
            continue
        parts = path.relative_to(root).parts
        if SKIP_DIRS & set(parts) or "build" in parts[0] or parts[0].startswith("."):
            continue
        directory = "/".join(parts[:-1])
        if not directory or directory.startswith(NOT_BUILT_BY_CMAKE):
            continue
        if directory not in named:
            orphans.add(directory)
    return sorted(orphans)


def foreign_build_files(root: Path) -> list[Path]:
    """Build files for anything that is not CMake, anywhere but the vendored trees.

    A BUILD TREE IS NOT PART OF THE SOURCE, and the directory it is in is not
    always called "build". .gitignore says "/build*/", so on the machine this
    ships from it is build-msvc, full of fetched dependencies - and RmlUi's
    Tests directory alone would report a handful of these. The prefix is
    checked rather than the exact name for that reason.
    """
    found = []
    for path in root.rglob("*"):
        if not path.is_file() or SKIP_DIRS & set(path.parts):
            continue
        parts = path.relative_to(root).parts
        if parts[:-1] and (parts[0].startswith("build")
                or parts[0].startswith("cmake-build")
                or parts[0].startswith(".")):
            continue
        if path.suffix in FOREIGN_BUILD_FILES or path.name in FOREIGN_BUILD_NAMES:
            found.append(path)
    return sorted(found)


# Characters Windows cannot put in a file name, and the reason this list exists.
#
# A stray file called "\\" was committed here on 25 August - a shell line
# continuation that ended up as the output path of a generator - and nothing
# noticed. It builds, it tests, it packages: every one of those happens on
# Linux, where a backslash is an ordinary character in a name. What it does NOT
# do is arrive: "git reset --hard" on Windows stops at "invalid path", so the
# whole delivery was unusable and the failure looked like the person doing it
# wrong.
#
# The colon is here for the same reason and the rest with it, since a name that
# cannot be checked out is a name that cannot be checked out whichever character
# did it.
WINDOWS_FORBIDDEN = '\\:*?"<>|'

# And the names Windows reserves outright, whatever extension follows.
WINDOWS_RESERVED = {
    "con", "prn", "aux", "nul",
} | {"com%d" % n for n in range(1, 10)} | {"lpt%d" % n for n in range(1, 10)}


def unportable_names(root: Path) -> list:
    """Paths in the tree that Windows cannot check out.

    Asked of git rather than of the disk: what has to be checkable-out is what
    is COMMITTED, and a build directory full of object files is neither.

    AND OF THE UNTRACKED FILES AS WELL, which is the half that was missing and
    it cost the answer once already.

    "--help" is named in the comment above this function as a mistake that has
    been made here before - and it was made again, by the same command shape,
    while that comment was on screen. The check could not see it: a file only
    becomes visible to git ls-files when it is added, and the usual way it gets
    added is "git add -A", which adds it and commits it in the same breath. So
    the check ran green every time it was asked and went red exactly once - in
    the run after the commit that carried the file.

    --others --exclude-standard is the fix and it costs nothing: it lists files
    on disk that git does not know about and are not ignored, so a build
    directory - which is ignored - stays out of it, and a mis-parsed command
    line's output is named the moment it lands rather than one commit later.
    """
    import subprocess

    def ask(*args):
        try:
            return subprocess.run(
                ["git", "ls-files", "-z", *args],
                capture_output=True, check=True).stdout.decode("utf-8")
        except Exception:
            return ""

    listed = ask() + ask("--others", "--exclude-standard")

    bad = []

    for path in listed.split("\0"):
        if not path:
            continue

        for part in path.split("/"):
            if any(c in part for c in WINDOWS_FORBIDDEN):
                bad.append(path)
                break

            if part.rstrip(". ") != part:
                bad.append(path)
                break

            stem = part.split(".")[0].lower()

            if stem in WINDOWS_RESERVED:
                bad.append(path)
                break

            # AND A NAME THAT STARTS WITH A DASH, which is legal everywhere and
            # is never what anybody meant.
            #
            # Two of these have been committed here. One was called "\\" and
            # made the tree refuse to check out on Windows; the other is called
            # "--help" and is a generated map - a tool given its arguments in
            # the wrong order wrote its output to the flag. Both are invisible
            # to a build, both survive every test, and both are what a
            # mis-parsed command line looks like on disk.
            #
            # It is also a real hazard on its own: every shell command that
            # takes a file list will read such a name as an option.
            if part.startswith("-"):
                bad.append(path)
                break

    return sorted(set(bad))


def main() -> int:
    failed = 0
    checked = 0

    unportable = unportable_names(Path("."))
    for path in unportable:
        print(f"error: {path} is a name that should not be in a tree")
        failed += 1

    if unportable:
        print()
        print("Delivery is a bundle somebody unpacks on Windows, and git stops")
        print("at the first path it cannot make - so one such name makes the")
        print("whole tree unusable there, on a build that is green everywhere")
        print("here. A name beginning with a dash is legal and is never meant:")
        print("it is what a tool given its arguments in the wrong order writes.")
        print()

    foreign = foreign_build_files(Path("."))
    for path in foreign:
        print(f"error: {path} builds this tree with something that is not CMake")

    orphans = unnamed_source_dirs(Path("."))
    for directory in orphans:
        print(f"error: {directory}/ holds sources and no CMakeLists names it")

    for watch in WATCHED:
        for cmake in watch.cmakes:
            if not cmake.is_file():
                print(f"not found: {cmake}", file=sys.stderr)
                print("run this from the top of the repository", file=sys.stderr)
                return 2

        listed = set()
        for cmake in watch.cmakes:
            listed |= watch.listed(cmake.read_text(encoding="utf-8"))
        sources = watch.on_disk()

        missing = sorted(sources - listed)
        stale = sorted(p for p in listed if not (watch.root / p).exists())

        for path in missing:
            print(f"error: {watch.root}/{path} is on disk but in no source list")
            failed += 1
        for path in stale:
            print(f"error: {watch.cmake} lists {watch.root}/{path}, "
                  f"which does not exist")
            failed += 1

        checked += len(sources)

    if foreign:
        print()
        print("This tree builds with CMake. A project file for anything else is")
        print("either a second answer to how it is built or a leftover, and both")
        print("read as instructions to whoever opens one.")

    if failed:
        print()
        print("A source file that is in no list is not compiled, so nothing else")
        print("would have told you. Either add it to the list or delete it -")
        print("leaving it on disk is the option that costs the next person time.")

    if orphans:
        print()
        print("A directory no CMakeLists mentions is not half-built, it is not")
        print("built - and unlike a file missing from a list, there is no list it")
        print("is missing from, so the check above reports OK. Delete it, or name")
        print("it somewhere that compiles it.")

    if failed or foreign or orphans:
        return 1

    print(f"checked {checked} source(s) against {len(WATCHED)} source list(s)")
    print("OK: every source on disk is built, and every path listed exists")
    return 0


if __name__ == "__main__":
    sys.exit(main())
