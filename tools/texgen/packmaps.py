#!/usr/bin/env python3
"""A downloaded PBR texture set, packed into the two files the engine looks for.

WHY THIS EXISTS. The renderer finds a material's normal and physical maps by
looking beside its albedo: textures/x/y_n.png next to textures/x/y.png, and
textures/x/y_orm.png beside both. That is the only way to put detail on a RETAIL
surface without owning its material, and it needs no override table, no new
search path and no edit to anybody's .shader.

What it does need is the files in the engine's shape, and a downloaded set is
never in it. Sites hand out one greyscale image per channel - roughness here,
metallic there, ambient occlusion in a third - because that is what an authoring
tool wants. A sampler wants one texture, so three greyscales become one RGB.

    R = ambient occlusion
    G = roughness
    B = metallic

which is the order the "_orm" suffix names and the order glTF settled on, so a
set exported for anything modern is already in it channel by channel.

The normal map goes across untouched. The engine reads it as plain RGB = XYZ -
the swizzle in vk_local.h and the .agb in pbr.glsl cancel each other out, and
they exist so that a two-channel compressed normal also works. What it does NOT
do is convert between conventions: a DirectX-convention map has its green channel
inverted and will light from the wrong side, quietly. --flip-green is here for
that, and the preview a set ships with is usually enough to tell.

    tools/texgen/packmaps.py <set-directory> \\
        --out base/textures/yavin/yavin_rock1

writes yavin_rock1_n.png and yavin_rock1_orm.png. The albedo is copied to
yavin_rock1.png only when --albedo is given, because replacing a retail image is
a separate decision from adding detail to it - and because a loose file in base/
beats the one in the pk3, so that copy takes effect the moment it lands.

WHICH NAME. imagelist in the console prints every image the map loaded, and the
albedo's own name is what the two files have to be called. shaderlist prints the
materials. Neither needs the game restarted.
"""

import argparse
import os
import re
import shutil
import sys

# What a file of each kind tends to be called. Matched against the file name with
# the set's own prefix removed, longest first, so that "-normal-ogl" is not read
# as "-normal" plus noise.
KINDS = (
    ("normal", ("normal-ogl", "normal-gl", "normalgl", "normal", "nrm", "_n")),
    ("albedo", ("albedo", "basecolor", "base-color", "diffuse", "color", "col")),
    ("roughness", ("roughness", "rough", "rgh")),
    ("metallic", ("metallic", "metalness", "metal", "mtl")),
    ("ao", ("ambientocclusion", "ambient-occlusion", "occlusion", "ao")),
    ("height", ("height", "displacement", "disp", "bump")),
)

IMAGES = (".png", ".tga", ".jpg", ".jpeg", ".bmp")


def tokens(path):
    """A file's name as lower-case words, punctuation gone."""
    stem = os.path.splitext(os.path.basename(path))[0].lower()

    return [t for t in re.split(r"[^a-z0-9]+", stem) if t]


def shared_prefix(names):
    """The leading words every file in the set has in common.

    THE SET'S OWN NAME IS NOISE, AND WORSE THAN NOISE. A pack called
    "rough-igneous-rock" puts that in front of every file in it, so
    rough-igneous-rock-ao.png contains the word "rough" and reads as a ROUGHNESS
    map - and then two files claim to be roughness and nothing can be packed.
    Found on the first real set this was pointed at.

    Never the whole name: a set of one file would have its own kind stripped off
    with the prefix, so the last word is always left alone.
    """
    if len(names) < 2:
        return []

    prefix = names[0][:-1]

    for name in names[1:]:
        keep = 0
        while keep < len(prefix) and keep < len(name) - 1 and prefix[keep] == name[keep]:
            keep += 1
        prefix = prefix[:keep]

    return prefix


def classify(path, prefix=()):
    """Which kind of map a file is, by its name, or None."""
    words = tokens(path)

    if prefix and words[:len(prefix)] == list(prefix):
        words = words[len(prefix):]

    stem = "-".join(words)

    best = None

    for kind, words in KINDS:
        for word in words:
            token = re.sub(r"[^a-z0-9]+", "-", word).strip("-")
            if not token:
                continue
            if re.search(r"(^|-)%s($|-)" % re.escape(token), stem):
                # Longest match wins, so "normal-ogl" beats "normal" and
                # "ao" does not steal a file called "shadow-ao-preview".
                if best is None or len(token) > best[1]:
                    best = (kind, len(token))

    return best[0] if best else None


def find(directory):
    """Every image under the directory, by kind. Previews and duplicates named."""
    found = {}
    skipped = []
    candidates = []

    for base, _dirs, files in os.walk(directory):
        for name in sorted(files):
            if os.path.splitext(name)[1].lower() not in IMAGES:
                continue

            full = os.path.join(base, name)

            if "preview" in name.lower() or "thumb" in name.lower():
                skipped.append((full, "a preview"))
                continue

            candidates.append(full)

    prefix = shared_prefix([tokens(c) for c in candidates])

    for full in candidates:
            kind = classify(full, prefix)

            if kind is None:
                skipped.append((full, "not a kind this reads"))
                continue

            if kind in found:
                raise SystemExit(
                    "two files claim to be the %s map:\n  %s\n  %s\n"
                    "Rename or remove one - guessing between them is how a set "
                    "ends up half applied." % (kind, found[kind], full))

            found[kind] = full

    return found, skipped


def pack(found, out, flip_green, albedo, quiet=False):
    from PIL import Image

    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    written = []

    if "normal" in found:
        normal = Image.open(found["normal"]).convert("RGB")

        if flip_green:
            r, g, b = normal.split()
            normal = Image.merge("RGB", (r, g.point(lambda v: 255 - v), b))

        path = out + "_n.png"
        normal.save(path)
        written.append((path, "normal" + (", green flipped" if flip_green else "")))

    have = [k for k in ("ao", "roughness", "metallic") if k in found]

    if have:
        size = Image.open(found[have[0]]).size

        def channel(kind, default):
            if kind not in found:
                return Image.new("L", size, default)

            image = Image.open(found[kind]).convert("L")

            if image.size != size:
                raise SystemExit(
                    "%s is %dx%d and %s is %dx%d. One texture cannot hold two "
                    "sizes; resize them to match before packing."
                    % (found[kind], image.size[0], image.size[1],
                       found[have[0]], size[0], size[1]))

            return image

        # The defaults are the values that mean "this channel says nothing":
        # fully lit, and not metal. Rough is left at the middle rather than at
        # an extreme, because a missing roughness map is a set that did not
        # think about it, not a set claiming a mirror.
        packed = Image.merge("RGB", (channel("ao", 255),
                                     channel("roughness", 128),
                                     channel("metallic", 0)))

        path = out + "_orm.png"
        packed.save(path)
        written.append((path, "occlusion, roughness, metallic from %s"
                        % ", ".join(have)))

    if albedo and "albedo" in found:
        path = out + os.path.splitext(found["albedo"])[1].lower()
        shutil.copyfile(found["albedo"], path)
        written.append((path, "albedo, copied"))

    if not quiet:
        for path, what in written:
            print("%-52s %s" % (path, what))

        if "height" in found:
            print("%-52s %s" % ("(the height map is not used)",
                                "the renderer has an _nh suffix for normal plus "
                                "height, but its layout is the compressed one - "
                                "packing into it is a separate job"))

    return written


def selftest():
    """The two things that are silently wrong rather than loudly missing."""
    import tempfile
    from PIL import Image

    failures = []

    def check(condition, what):
        print(("ok   " if condition else "FAIL ") + what)
        if not condition:
            failures.append(what)

    # Naming, which is where a set half-applies. The longest word has to win, or
    # "rock-normal-ogl" is read by "normal" and "rock-ao-map" by nothing.
    check(classify("rough-igneous-rock-normal-ogl.png") == "normal",
          "a normal-ogl file is a normal map")
    check(classify("rock-albedo.png") == "albedo", "an albedo is an albedo")
    check(classify("rock-ao.png") == "ao", "ao is occlusion")
    check(classify("rock-metallic.png") == "metallic", "metallic is metallic")
    check(classify("rock-roughness.png") == "roughness", "roughness is roughness")
    check(classify("rock.png") is None, "a file that says nothing is not guessed at")

    # THE SET'S OWN NAME, which is the thing that actually went wrong. Every
    # file in this pack begins "rough-igneous-rock", so the occlusion map has
    # the word "rough" in it and was read as a second roughness map.
    real = ["rough-igneous-rock-%s.png" % k for k in
            ("albedo", "ao", "roughness", "metallic", "normal-ogl", "height")]
    prefix = shared_prefix([tokens(n) for n in real])

    check(prefix == ["rough", "igneous", "rock"],
          "the words every file shares are the set's name, not a kind")
    check(classify("rough-igneous-rock-ao.png", prefix) == "ao",
          "the occlusion map of a set called rough-* is not a roughness map")
    check(classify("rough-igneous-rock-roughness.png", prefix) == "roughness",
          "and the roughness map still is one")

    # A set of one file keeps its last word, or it would classify as nothing.
    check(shared_prefix([tokens("rock-albedo.png")]) == [],
          "one file has no shared prefix to strip")

    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "set")
        os.makedirs(src)

        # Three flat greys, each a different value, so that a channel put in the
        # wrong place is visible as a number rather than as a shade.
        for kind, value in (("ao", 10), ("roughness", 20), ("metallic", 30)):
            Image.new("L", (8, 8), value).save(os.path.join(src, "x-%s.png" % kind))

        Image.new("RGB", (8, 8), (128, 200, 255)).save(
            os.path.join(src, "x-normal-ogl.png"))

        found, _ = find(src)
        out = os.path.join(tmp, "out", "y")
        pack(found, out, flip_green=False, albedo=False, quiet=True)

        packed = Image.open(out + "_orm.png").convert("RGB").getpixel((0, 0))
        check(packed == (10, 20, 30),
              "occlusion, roughness and metallic land in R, G and B in that order")

        normal = Image.open(out + "_n.png").convert("RGB").getpixel((0, 0))
        check(normal == (128, 200, 255), "the normal map crosses unchanged")

        pack(found, out, flip_green=True, albedo=False, quiet=True)
        normal = Image.open(out + "_n.png").convert("RGB").getpixel((0, 0))
        check(normal == (128, 55, 255),
              "--flip-green inverts green and touches nothing else")

    if failures:
        print("%d selftest failure(s)" % len(failures), file=sys.stderr)
        return 1

    print("packmaps: selftest passed")
    return 0


def main(argv):
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("directory", nargs="?", help="the unpacked texture set")
    p.add_argument("--out", help="the albedo's path and name in base/, without "
                                 "an extension - the suffixes are added here")
    p.add_argument("--flip-green", action="store_true",
                   help="a DirectX-convention normal map, which lights from the "
                        "wrong side if it is not turned over")
    p.add_argument("--albedo", action="store_true",
                   help="also copy the set's albedo, replacing the retail image")
    p.add_argument("--selftest", action="store_true")
    args = p.parse_args(argv[1:])

    if args.selftest:
        return selftest()

    if not args.directory or not args.out:
        p.error("a directory and --out are both needed")

    found, skipped = find(args.directory)

    if not found:
        raise SystemExit("no maps recognised in %s" % args.directory)

    for path, why in skipped:
        print("skipped %s (%s)" % (os.path.relpath(path, args.directory), why))

    pack(found, args.out, args.flip_green, args.albedo)

    print("\nDrop these beside the retail albedo. Nothing else is needed: the\n"
          "renderer looks for them by name, a loose file beats a pk3, and\n"
          "'material maps found beside an albedo' in the log says it worked.")

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
