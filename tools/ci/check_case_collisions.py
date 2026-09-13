#!/usr/bin/env python3
"""Two tracked paths that differ only in case cannot both exist on Windows.

Found on 13 September the expensive way. docs/DF3/CODING-STANDARDS.md and
docs/DF3/Coding-Standards.md were committed on the same day by the same commit
- one the Russian text, one the English - and on Linux that is two files. On
the owner's Windows checkout it is one: NTFS matched the second name to the
first file and wrote the English text over the Russian one, so `git status`
reported a modification nobody had made, the working tree could not be made
clean, and one of the two documents was unreachable there.

(The pair no longer exists: the owner chose the Russian text and the English
one was deleted, so docs/DF3/Coding-Standards.md is now one document. The
check stays, because what it guards against is the next pair, not that one.)

Nothing failed loudly. That is the shape of the defect: the repository is
correct, the checkout is wrong, and only the person on the other platform sees
it. The same trap takes source files, where the loser is a translation unit
that silently holds another file's text.

The check is a sort, and it is deliberately about TRACKED paths rather than
about what is on disk - a Linux disk cannot show the collision at all.

It also refuses a directory colliding with a file, and a path whose parent
directories collide, because Windows resolves the whole path and not just the
last component.
"""

import subprocess
import sys


def tracked_paths(root):
    out = subprocess.run(
        ["git", "-C", root, "ls-files", "-z"],
        check=True, capture_output=True, text=True).stdout
    return [p for p in out.split("\0") if p]


def main(argv):
    root = argv[1] if len(argv) > 1 else "."

    paths = tracked_paths(root)

    # Every path component, not only the whole path: "a/B/x" and "a/b/y" are
    # two different files whose DIRECTORY collides, and Windows gives them one
    # directory.
    seen = {}
    collisions = []

    for path in paths:
        parts = path.split("/")
        for i in range(len(parts)):
            prefix = "/".join(parts[:i + 1])
            key = prefix.lower()
            first = seen.setdefault(key, prefix)
            if first != prefix:
                collisions.append((first, prefix))

    # One report per colliding pair, in a stable order.
    collisions = sorted(set(collisions))

    if collisions:
        print("error: tracked paths that differ only in case:")
        for a, b in collisions:
            print("  %s" % a)
            print("  %s" % b)
            print("")
        print("Windows and macOS resolve these to ONE path. The checkout then")
        print("holds one file's contents under both names, git reports a")
        print("modification nobody made, and the tree cannot be made clean.")
        print("Rename one of them to something that differs by more than case.")
        return 1

    print("checked %d tracked path(s), no two differ only in case" % len(paths))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
