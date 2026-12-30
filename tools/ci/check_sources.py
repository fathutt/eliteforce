#!/usr/bin/env python3
"""Keep the CMake source lists honest about what is on disk."""

import re
import sys
from pathlib import Path, PurePosixPath


class Watched:
    """One directory, and every CMakeLists that is allowed to build out of it.

    Usually that is one file. Shared directories such as src/core, src/asset,
    and src/server are compiled into more than one target, so asking a single
    CMakeLists about them would report the other targets' files as unbuilt.
    """

    def __init__(self, cmake, root: str, prefix: str, skip=()):
        self.cmakes = [Path(c) for c in ([cmake] if isinstance(cmake, str) else cmake)]
        self.cmake = self.cmakes[0]
        self.root = Path(root)
        self.prefix = prefix
        self.skip = set(skip)

    def listed(self, text: str, cmake_path: Path | None = None) -> set[str]:
        found = set()
        root_posix = self.root.as_posix()
        here = cmake_path.parent.as_posix() if cmake_path is not None else self.cmake.parent.as_posix()
        for quoted in QUOTED.findall(text):
            path = quoted.replace("${CMAKE_CURRENT_SOURCE_DIR}", here)
            for var, value in DIR_VARS.items():
                path = path.replace("${%s}" % var, value)
            if path.startswith("./"):
                path = path[2:]
            if path.startswith(root_posix + "/"):
                rel = path[len(root_posix) + 1:]
                if any(rel.endswith(ext) for ext in SOURCE_SUFFIXES):
                    found.add(rel)
        return found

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
FOREIGN_BUILD_FILES = {".vcproj", ".vcxproj", ".sln", ".dsp", ".dsw", ".pro"}
FOREIGN_BUILD_NAMES = {"Makefile.am", "configure.ac", "SConstruct", "meson.build"}
SKIP_DIRS = {"third_party", ".git"}

# shaders/ is built by tools/shadergen and checked by its own gate.
WATCHED = [
    Watched("src/render/vulkan/CMakeLists.txt", "src/render/vulkan", "${SrcDir}",
            skip={"shaders"}),
    Watched("src/render/vulkan/CMakeLists.txt", "src/render/common", "${SrcDir}"),
    Watched("src/game/sim/CMakeLists.txt", "src/game/sim", "${GameDir}/sim"),
    Watched("src/game/CMakeLists.txt", "src/game/cgame", "${GameDir}"),
    Watched(["src/CMakeLists.txt", "src/render/vulkan/CMakeLists.txt",
             "src/game/CMakeLists.txt", "CMakeLists.txt",
             "tools/migrate/CMakeLists.txt", "tests/CMakeLists.txt"],
            "src/core", "${SrcDir}"),
    Watched(["src/CMakeLists.txt", "tools/convert/CMakeLists.txt"], "src/asset", "${SrcDir}"),
    Watched(["src/CMakeLists.txt", "src/game/sim/CMakeLists.txt"], "src/server", "${SrcDir}"),
    Watched("src/CMakeLists.txt", "src/client", "${SrcDir}"),
    Watched("src/CMakeLists.txt", "src/audio", "${SrcDir}"),
    Watched("src/CMakeLists.txt", "src/ui", "${SrcDir}"),
    Watched("src/CMakeLists.txt", "src/platform", "${SrcDir}"),
    Watched("CMakeLists.txt", "src/dffx", "${SrcDir}"),
    Watched("CMakeLists.txt", "src/physics", "${SrcDir}"),
]


# Directories that hold sources for reasons other than being compiled into the
# engine or a game: the gates and the bench, the unit tests, and the shader
# sources that tools/shadergen owns.
NOT_BUILT_BY_CMAKE = ("tools/", "tests/", "assets/", "assets/shaders/")

# The path variables the top-level CMakeLists defines, so a quoted "${CodeDir}/ui"
# can be turned back into a directory on disk.
DIR_VARS = {
    "SrcDir": "src",
    "GameDir": "src/game",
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
            is_abs_var = (quoted.startswith("${CMAKE_CURRENT_SOURCE_DIR}")
                          or any(quoted.startswith(f"${{{v}}}") for v in DIR_VARS))
            path = quoted.replace("${CMAKE_CURRENT_SOURCE_DIR}", here)
            for var, value in DIR_VARS.items():
                path = path.replace("${%s}" % var, value)
            if "${" in path:
                continue
            if path.startswith("./"):
                path = path[2:]
            if not is_abs_var:
                # relative to the CMakeLists that names it
                path = f"{here}/{path}" if here != "." else path
            parts = PurePosixPath(path).parts
            for i in range(1, len(parts)):
                named.add("/".join(parts[:i]))
            if (root / path).is_dir():
                named.add(path)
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
            listed |= watch.listed(cmake.read_text(encoding="utf-8"), cmake)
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
    if checked < 100:
        print(f"FAILED: only {checked} source(s) scanned (expected >= 100)")
        return 1
    print("OK: every source on disk is built, and every path listed exists")
    return 0


if __name__ == "__main__":
    sys.exit(main())
