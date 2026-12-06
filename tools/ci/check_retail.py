#!/usr/bin/env python3
"""No retail game data enters this repository. Ever.

The licence does not permit it and no amount of good reason changes that.
Extracted retail lives on the machine that has it, is read there, and stays
there. Looking is allowed; copying into the tree is not.

Until now that rule was held by a person remembering it. That was fine while
every commit went through one, and it stops being fine the moment a push can
happen without one - which is the direction this is going. So it is a check
that fails the build, like the licence check and the Latin-script check beside
it.

HOW IT WORKS, AND WHY IT IS A BASELINE.

The obvious design is a list of forbidden things: retail file names, retail
extensions, a size ceiling. Every one of those is a guess at what retail looks
like, and the interesting failures are the ones that do not look like it - a
single .skin file, a shader fragment, an ext_data table. Those are text, they
are small, and they are indistinguishable from ours by any rule about shape.

So the rule is inverted. Every file in this tree that is DATA rather than
source has to be named in tools/ci/retail_baseline.txt, with its size. Adding
one is a deliberate act with a diff somebody reads. Anything that turns up
unlisted fails, whatever it is called and whatever is in it.

The size is part of the line for the case the list alone would miss: a fixture
replaced in place by the retail file it stands in for. tools/verify/fixtures
holds a models/players/kyle/model.glm of 2188 bytes, and there is a real one of
that name on the machine this is developed on.

On top of that, two rules that need no list:

  - extensions that are never legitimate here at all - a pk3 is a retail
    archive and nothing in this tree ships one;
  - a size ceiling on anything under the fixture tree, because every fixture is
    GENERATED and the generators produce kilobytes. The whole of
    tools/verify/fixtures is under half a megabyte.

WHAT THIS IS NOT. It is not a content check. It does not look for Raven's name
or for a magic number, because our own fixtures carry the same magic numbers -
they are the same formats - and our own sources mention Raven by name in
comments about what their code did. A rule that tried would either miss the
text files or fail on our own history.

Usage:
    tools/ci/check_retail.py [--update]

--update rewrites the baseline from what is in the tree, which is how a new
asset of ours is added. Run it, read the diff, and if a line in it is not
something you put there deliberately, that is the check working.
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
BASELINE = HERE / "retail_baseline.txt"


# WHAT COUNTS AS SOURCE, which is the half of the tree this says nothing about.
#
# Everything else is data and has to be listed. The list is of extensions we
# write BY HAND, which is a different question from "is it text": a .skin file
# is text and is game data; a .cfg is text and is game data. Both are shapes
# retail uses.
SOURCE_SUFFIXES = {
    ".c", ".cpp", ".cc", ".h", ".hpp", ".inl",
    ".glsl", ".vert", ".frag", ".comp", ".geom", ".tesc", ".tese", ".tmpl",
    ".cmake", ".py", ".sh", ".bat", ".ps1", ".yml", ".yaml", ".json",
    ".md", ".rst", ".in", ".am", ".ac", ".m4", ".pl", ".rc", ".def", ".dfscript", ".manifest",
    ".rml", ".rcss", ".css", ".html", ".svg", ".xml",
    ".gitignore", ".gitattributes",
}

# Names with no extension that are source anyway.
SOURCE_NAMES = {
    "CMakeLists.txt", "LICENSE", "LICENSE.txt", "README.md", "CLAUDE.md", ".gitignore",
    ".gitattributes",
}

# Whole directories of somebody else's source, vendored. Not ours to list and
# not a place retail would be hidden - a dependency's tree is replaced wholesale
# when it is updated, and that diff is read.
SKIP_PREFIXES = ("third_party/",)

# The baselines this and the other checks keep, which cannot be listed here.
#
# This file's own size changes every time it is rewritten, so listing it makes
# a check that can never pass twice: --update writes a new size, and the file
# it wrote it into is now a different size again. The other baselines are the
# same shape - generated inputs to the checks beside them - and they are not
# somewhere retail could hide, because they are line-oriented text that a check
# parses and would refuse.
SKIP_SUFFIXES = ("_baseline.txt",)

# Extensions that are never legitimate in this tree under any name.
#
# A pk3 is the retail archive format. The bench builds pk3 files at run time -
# see tools/verify/make_pk3.py - and not one of them is committed, which is the
# state to keep.
FORBIDDEN_SUFFIXES = {
    ".pk3", ".pk3dir", ".roq", ".sav", ".bik", ".vqm", ".asi",
}

# A ceiling on the fixture tree, and it is a second net rather than the guard.
#
# The guard is the baseline; this catches the case where somebody regenerates a
# fixture, runs --update without reading the diff, and what actually changed is
# that a retail file landed on top of one. Every fixture here is written by a
# generator in tools/verify and the whole tree is under half a megabyte; the
# largest single one is the font atlas at 284 KB, which is why the number is
# where it is rather than lower.
#
# It is deliberately not tight. A retail player model is 300 KB to 1.5 MB and
# half of that range is under this line, so the ceiling would miss it. What
# would not miss it is the baseline, which has that file's size in it.
FIXTURE_PREFIX = "tools/verify/fixtures/"
FIXTURE_CEILING = 512 * 1024


def tracked_files():
    out = subprocess.run(
        ["git", "-C", str(ROOT), "ls-files", "-z"],
        check=True, capture_output=True,
    ).stdout
    return [p for p in out.decode("utf-8").split("\0") if p]


def is_source(path: str) -> bool:
    name = path.rsplit("/", 1)[-1]
    if name in SOURCE_NAMES:
        return True
    suffix = ("." + name.rsplit(".", 1)[-1].lower()) if "." in name else ""
    return suffix in SOURCE_SUFFIXES


def data_files():
    """Everything tracked that is not source, with its size, sorted."""
    out = []
    for path in tracked_files():
        if path.startswith(SKIP_PREFIXES) or path.endswith(SKIP_SUFFIXES):
            continue
        if is_source(path):
            continue
        full = ROOT / path
        if not full.is_file():
            continue
        out.append((path, full.stat().st_size))
    out.sort()
    return out


def read_baseline():
    if not BASELINE.exists():
        return None
    listed = {}
    for line in BASELINE.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        size, path = line.split(None, 1)
        listed[path] = int(size)
    return listed


def write_baseline(files):
    lines = [
        "# Every file in this tree that is data rather than source, with its",
        "# size. See tools/ci/check_retail.py for what this is for: retail game",
        "# data may not enter this repository, and a list of what IS here is the",
        "# only rule that catches the retail files which do not look like retail",
        "# - a single skin, a shader fragment, one ext_data table.",
        "#",
        "# Regenerate with tools/ci/check_retail.py --update, then READ the diff.",
        "",
    ]
    for path, size in files:
        lines.append("%d %s" % (size, path))
    BASELINE.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main(argv):
    update = "--update" in argv[1:]

    files = data_files()
    failures = []

    # The two rules that need no list.
    for path, size in files:
        name = path.rsplit("/", 1)[-1]
        suffix = ("." + name.rsplit(".", 1)[-1].lower()) if "." in name else ""

        if suffix in FORBIDDEN_SUFFIXES:
            failures.append(
                "%s: a %s file is retail game data by definition and may not be "
                "in this repository" % (path, suffix))

        if path.startswith(FIXTURE_PREFIX) and size > FIXTURE_CEILING:
            failures.append(
                "%s: %d bytes, and every fixture here is generated and measured "
                "in kilobytes. A file this size under %s is the retail asset it "
                "stands in for" % (path, size, FIXTURE_PREFIX))

    if update:
        if failures:
            for message in failures:
                print("  " + message, file=sys.stderr)
            print("refusing to update the baseline while these stand",
                  file=sys.stderr)
            return 1
        write_baseline(files)
        print("baseline rewritten: %d data file(s)" % len(files))
        return 0

    listed = read_baseline()
    if listed is None:
        print("%s is missing; run tools/ci/check_retail.py --update"
              % BASELINE.relative_to(ROOT), file=sys.stderr)
        return 1

    for path, size in files:
        if path not in listed:
            failures.append(
                "%s: data file that is not in the baseline. If it is ours, add "
                "it with tools/ci/check_retail.py --update. If it came from a "
                "retail install, it may not be here at all" % path)
        elif listed[path] != size:
            failures.append(
                "%s: %d bytes, and the baseline says %d. A data file that "
                "changed size is either ours and regenerated - update the "
                "baseline - or ours replaced by the retail file of the same "
                "name" % (path, size, listed[path]))

    for path in sorted(set(listed) - {p for p, _ in files}):
        failures.append(
            "%s: in the baseline and not in the tree. Removing a file is fine; "
            "the baseline has to say so too" % path)

    if failures:
        print("retail check: %d problem(s)" % len(failures), file=sys.stderr)
        for message in failures:
            print("  " + message, file=sys.stderr)
        return 1

    print("checked %d data file(s), all of them ours" % len(files))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
