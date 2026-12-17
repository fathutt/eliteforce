#!/usr/bin/env python3
"""Two tracked paths that differ only in case cannot both exist on Windows."""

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
