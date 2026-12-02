#!/usr/bin/env python3
"""What this build put under base/, written down so the engine can check it.

The problem this solves is not a bug in any program. The build produces several
separate things under base/ - shaders.pak, ext_data/, fonts/, icons/, rml/,
shaders/ and textures/ - and a person assembling a playable folder copies the
ones he remembers. Two of them were in the instructions and the rest were not,
so the rest never reached the install: the new interface documents, our materials and
our pictures. Nothing complained. The engine cannot miss what it was never told
to expect, so a sky we shipped simply did not appear and the reason was
invisible from inside the game.

So the build writes down what it produced. df3_manifest.txt is part of the
payload like everything else in it, which makes the check self-detecting: if
the manifest is absent, none of our data arrived, and that is precisely what
the engine says.

Retail archives are deliberately not listed. They are not ours, they are not
produced here, and the engine already fails loudly and clearly without them.
"""

import argparse
import os
import sys

MANIFEST = "df3_manifest.txt"

# Ours, and only ours. A directory not named here is somebody else's data that
# happens to be sitting in the same build directory - a test fixture, a retail
# archive, a map somebody dropped in - and listing it would turn the engine's
# report into a complaint about files we never shipped.
OURS = ("ext_data", "fonts", "icons", "rml", "shaders", "textures")
OUR_FILES = ("shaders.pak",)


def collect(base):
    found = []

    for name in OUR_FILES:
        if os.path.isfile(os.path.join(base, name)):
            found.append(name)

    for top in OURS:
        root = os.path.join(base, top)
        if not os.path.isdir(root):
            continue
        for dirpath, _dirnames, filenames in os.walk(root):
            for filename in sorted(filenames):
                full = os.path.join(dirpath, filename)
                rel = os.path.relpath(full, base).replace(os.sep, "/")
                found.append(rel)

    return sorted(found)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", help="the build's base directory")
    parser.add_argument("--check", action="store_true",
                        help="verify an existing manifest instead of writing one")
    parser.add_argument("--require-all", action="store_true",
                        help="fail if any shipped asset directory in OURS is missing or empty")
    args = parser.parse_args()

    if not os.path.isdir(args.base):
        print("manifest: %s is not a directory" % args.base, file=sys.stderr)
        return 1

    files = collect(args.base)
    if args.check or args.require_all:
        empty = [top for top in OURS if not any(f.startswith(top + "/") for f in files)]
        if empty:
            print("manifest: missing or empty asset director(ies) under %s: %s"
                  % (args.base, ", ".join(empty)), file=sys.stderr)
            return 1
    path = os.path.join(args.base, MANIFEST)

    text = "".join("%s\n" % f for f in files)

    if args.check:
        if not os.path.isfile(path):
            print("manifest: %s does not exist" % path, file=sys.stderr)
            return 1
        if open(path, encoding="utf-8").read() != text:
            print("manifest: %s does not describe what is beside it" % path,
                  file=sys.stderr)
            return 1
        print("manifest: %d file(s), and every one of them is there" % len(files))
        return 0

    # Written only when it would change. A manifest rewritten on every build is
    # a build that is never up to date, and cmake would rerun everything that
    # depends on it every time.
    if os.path.isfile(path) and open(path, encoding="utf-8").read() == text:
        return 0

    with open(path, "w", encoding="utf-8") as handle:
        handle.write(text)

    return 0


if __name__ == "__main__":
    sys.exit(main())
