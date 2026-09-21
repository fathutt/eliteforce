#!/usr/bin/env python3
"""Dependencies from a tarball on disk, for a machine whose network gave up.

WHY THIS EXISTS. The sweep machine rebooted mid-session. /tmp went with it, and
with /tmp went both the fetched dependency trees and the
FETCHCONTENT_FULLY_DISCONNECTED cache entry that stops cmake going back to the
network. The next sweep spent 1004 s in the cmake4 stage watching git fail:

    error: RPC failed; curl 56 GnuTLS recv error (-9)
    fatal: fetch-pack: invalid index-pack output

and then lost internallibs, internalpak and internalimages behind it. Nothing
in that sweep had anything to do with the network. Seeding the tree by hand
fixed it, and seeding the tree by hand had already fixed it twice before, which
is what makes it worth writing down.

WHAT IT DOES NOT DO. It does not pin anything, and it must never be able to.
FETCHCONTENT_SOURCE_DIR_<NAME> tells cmake to use a directory and skip the
fetch entirely - which also skips the GIT_TAG, so a stale tarball would build
headers nobody asked for and say nothing. So every seed has to PROVE it is the
pinned version before it is offered: the pin is read out of the CMakeLists that
declares the dependency, the version is read out of the unpacked tree, and a
disagreement is a hard failure rather than a fall back to the network. A seed
that cannot prove itself is not a seed.

Silent when DF3_DEPS_SEED_DIR is unset or holds nothing we know, so the ordinary
path - a machine with a working network - is exactly what it was.

Usage:
    tools/ci/seed_deps.py <deps-dir> [root]

Prints one -DFETCHCONTENT_SOURCE_DIR_...=<path> per line, for the caller to
pass to cmake. Exit 1 on a seed that is present and wrong.
"""

from __future__ import annotations

import os
import re
import shutil
import sys
import tarfile
import tempfile
from pathlib import Path


class Dep:
    """One dependency we know how to seed."""

    def __init__(self, name, glob, pin_file, version_file, version_re, tag_part):
        self.name = name          # the FetchContent_Declare name
        self.glob = glob          # tarball name in the seed directory
        self.pin_file = pin_file  # the CMakeLists that declares it
        self.version_file = version_file  # inside the unpacked tree
        self.version_re = version_re      # one group: the version, as a string
        self.tag_part = tag_part  # which piece of "v1.4.359" the file states

    @property
    def cmake_var(self):
        return "FETCHCONTENT_SOURCE_DIR_" + self.name.upper()


DEPS = [
    # Vulkan-Headers states its own version as VK_HEADER_VERSION, which is the
    # patch component of the tag: v1.4.359 -> 359. That is the number volk is
    # generated against and the number the static_assert in vk_local.h holds to,
    # so it is the right one to check rather than a guess at a file name.
    Dep(
        name="VulkanHeaders",
        glob="vulkanheaders-v*.tar.gz",
        pin_file="src/render/vulkan/CMakeLists.txt",
        version_file="include/vulkan/vulkan_core.h",
        version_re=r"^#define\s+VK_HEADER_VERSION\s+(\d+)\s*$",
        tag_part=2,
    ),
]


def declare_block(text, name):
    """The text of FetchContent_Declare(<name> ... ), parens balanced, or None.

    Balanced rather than "up to the next blank line", because the block we care
    about has a fourteen-line comment in the middle of it and the block after it
    also has a GIT_TAG. Reading past the close paren would answer a question
    about the wrong dependency and look right.
    """
    head = "FetchContent_Declare(" + name
    at = text.find(head)
    if at < 0:
        return None
    # The character after the name must end it, or we matched a prefix.
    end_of_name = at + len(head)
    if end_of_name < len(text) and (text[end_of_name].isalnum()
                                    or text[end_of_name] == "_"):
        return None
    depth = 0
    i = at + len(head) - len(name) - 1  # the open paren
    while i < len(text):
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
            if depth == 0:
                return text[at:i + 1]
        i += 1
    return None


def pinned_tag(text, name):
    """The GIT_TAG of the FetchContent_Declare(<name> ...) block, or None."""
    block = declare_block(text, name)
    if block is None:
        return None
    m = re.search(r"^\s*GIT_TAG\s+([^\s)#]+)", block, re.M)
    return m.group(1) if m else None


def tag_component(tag, part):
    """Component <part> of a tag like v1.4.359, as a string, or None."""
    m = re.match(r"^v?(\d+(?:\.\d+)*)$", tag or "")
    if not m:
        return None
    pieces = m.group(1).split(".")
    return pieces[part] if part < len(pieces) else None


def stated_version(tree, dep):
    """The version the unpacked tree states about itself, or None."""
    path = Path(tree) / dep.version_file
    if not path.is_file():
        return None
    m = re.search(dep.version_re, path.read_text(errors="replace"), re.M)
    return m.group(1) if m else None


def archive_root(entries):
    """The single top directory to strip, or None when there is not exactly one.

    A tarball made with `git archive` or downloaded from github has everything
    under one directory; one made with `tar -C tree -czf . ` does not. Both are
    things a person on a bad network reaches for, so accept both.

    entries is (name, is_dir) and the second half is not decoration: `tar -czf x
    DIR` writes DIR itself as a member, so a name with no slash in it is the
    ordinary case rather than the "one loose file" case. Deciding that from the
    name alone got the github shape wrong and refused a good tarball.
    """
    tops = set()
    loose_file = False
    for name, is_dir in entries:
        name = name.lstrip("./")
        if not name:
            continue
        head = name.split("/", 1)[0]
        tops.add(head)
        if name == head and not is_dir:
            loose_file = True
    if len(tops) != 1 or loose_file:
        return None
    return tops.pop()


def unpack(tarball, dest):
    """Unpack tarball into dest, stripping a single top directory if present."""
    tmp = tempfile.mkdtemp(prefix="df3-seed-", dir=str(Path(dest).parent))
    try:
        with tarfile.open(tarball) as tf:
            entries = [(m.name, m.isdir()) for m in tf.getmembers()]
            tf.extractall(tmp)
        top = archive_root(entries)
        src = Path(tmp) / top if top else Path(tmp)
        if Path(dest).exists():
            shutil.rmtree(dest)
        shutil.move(str(src), str(dest))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def seed_one(dep, seed_dir, deps_dir, root, out, err):
    """Return True when this dependency is settled, False when it is refused."""
    tarballs = sorted(Path(seed_dir).glob(dep.glob))
    tree = Path(deps_dir) / "seed" / dep.name.lower()

    if not tarballs and not tree.is_dir():
        return True  # nothing offered; the network keeps its job

    pin = pinned_tag((Path(root) / dep.pin_file).read_text(errors="replace"),
                     dep.name)
    want = tag_component(pin, dep.tag_part)
    if want is None:
        err.append("%s: cannot read the pinned tag out of %s"
                   % (dep.name, dep.pin_file))
        return False

    # Unpack only when the tree is not already the right version: the sweep
    # runs this once per configure and there are six of them.
    if stated_version(tree, dep) != want and tarballs:
        tree.parent.mkdir(parents=True, exist_ok=True)
        unpack(str(tarballs[-1]), str(tree))

    got = stated_version(tree, dep)
    if got is None:
        err.append("%s: the seed in %s does not state a version in %s"
                   % (dep.name, tree, dep.version_file))
        return False
    if got != want:
        err.append("%s: the seed is %s and %s pins %s - a seed that cannot "
                   "prove it is the pin is not a seed"
                   % (dep.name, got, dep.pin_file, pin))
        return False

    out.append("-D%s=%s" % (dep.cmake_var, tree))
    return True


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    deps_dir = argv[1]
    root = argv[2] if len(argv) > 2 else str(Path(__file__).resolve().parents[2])
    seed_dir = os.environ.get("DF3_DEPS_SEED_DIR", "")
    if not seed_dir or not Path(seed_dir).is_dir():
        return 0

    out, err = [], []
    ok = True
    for dep in DEPS:
        ok = seed_one(dep, seed_dir, deps_dir, root, out, err) and ok
    for line in err:
        sys.stderr.write("seed_deps: " + line + "\n")
    if not ok:
        return 1
    for line in out:
        print(line)
    return 0


def _selftest():
    """Every branch that decides something, on made-up input.

    Written because the refusal is the whole point of the file and the refusal
    is the branch a working machine never reaches.
    """
    decl = (
        "\tFetchContent_Declare(VulkanHeaders\n"
        "\t\tGIT_REPOSITORY https://example/Vulkan-Headers.git\n"
        "\t\t# 359, and the number is not the newest\n"
        "\t\tGIT_TAG v1.4.359\n"
        "\t\tGIT_SHALLOW TRUE)\n"
        "\tFetchContent_Declare(Other\n\t\tGIT_TAG 6.3)\n"
    )
    assert pinned_tag(decl, "VulkanHeaders") == "v1.4.359"
    assert pinned_tag(decl, "Other") == "6.3"
    assert pinned_tag(decl, "Nothing") is None
    assert pinned_tag(decl, "Vulkan") is None      # a prefix is not the name
    assert pinned_tag("FetchContent_Declare(A\n\tGIT_SHALLOW TRUE)\n"
                      "FetchContent_Declare(B\n\tGIT_TAG 9.9)\n", "A") is None

    assert tag_component("v1.4.359", 2) == "359"
    assert tag_component("6.3", 0) == "6"
    assert tag_component("v1.4.359", 7) is None
    assert tag_component("main", 0) is None

    assert archive_root([("Vulkan-Headers-1.4.359/include/x.h", False),
                         ("Vulkan-Headers-1.4.359/LICENSE.md", False)]) \
        == "Vulkan-Headers-1.4.359"
    # tar writes the directory member too, and that is not a loose file.
    assert archive_root([("Vulkan-Headers-1.4.359", True),
                         ("Vulkan-Headers-1.4.359/include", True),
                         ("Vulkan-Headers-1.4.359/include/x.h", False)]) \
        == "Vulkan-Headers-1.4.359"
    assert archive_root([("./include/x.h", False),
                         ("./LICENSE.md", False)]) is None
    assert archive_root([("only.txt", False)]) is None
    assert archive_root([("only.txt", False), ("only.txt/x", False)]) is None

    dep = DEPS[0]
    assert dep.cmake_var == "FETCHCONTENT_SOURCE_DIR_VULKANHEADERS"

    import tempfile as _tf
    with _tf.TemporaryDirectory() as d:
        tree = Path(d) / "t"
        (tree / "include" / "vulkan").mkdir(parents=True)
        head = tree / "include" / "vulkan" / "vulkan_core.h"
        head.write_text("#define VK_HEADER_VERSION 359\n")
        assert stated_version(tree, dep) == "359"
        head.write_text("#define VK_HEADER_VERSION 275\n")
        assert stated_version(tree, dep) == "275"
        head.write_text("nothing about a version\n")
        assert stated_version(tree, dep) is None
        assert stated_version(Path(d) / "absent", dep) is None

    # And the refusal end to end: a seed one version behind the pin.
    with _tf.TemporaryDirectory() as d:
        root = Path(d) / "root"
        (root / "src" / "render" / "vulkan").mkdir(parents=True)
        (root / "src" / "render" / "vulkan" / "CMakeLists.txt").write_text(decl)
        deps = Path(d) / "deps"
        tree = deps / "seed" / "vulkanheaders"
        (tree / "include" / "vulkan").mkdir(parents=True)
        core = tree / "include" / "vulkan" / "vulkan_core.h"
        core.write_text("#define VK_HEADER_VERSION 275\n")

        out, err = [], []
        assert seed_one(dep, str(d), str(deps), str(root), out, err) is False
        assert out == [] and len(err) == 1 and "275" in err[0]

        core.write_text("#define VK_HEADER_VERSION 359\n")
        out, err = [], []
        assert seed_one(dep, str(d), str(deps), str(root), out, err) is True
        assert out == ["-DFETCHCONTENT_SOURCE_DIR_VULKANHEADERS=%s" % tree]
        assert err == []

        # Nothing offered at all: silent, and the network keeps its job.
        out, err = [], []
        assert seed_one(dep, str(d), str(Path(d) / "empty"), str(root),
                        out, err) is True
        assert out == [] and err == []


_selftest()


if __name__ == "__main__":
    sys.exit(main(sys.argv))
