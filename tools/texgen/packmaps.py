#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================
"""Pack a PBR texture set into DF3 data/{shared,ja,jo}/ layout with explicit .dfm (AST-10).

Supports both the legacy direct --out mode and the native DF3 layout mode:
    python3 tools/texgen/packmaps.py ./raw_stone \
        --data-root data --layer shared --material stone/yavin_wall01 \
        --albedo --pack-height --check-albedo
"""

import argparse
import os
import re
import shutil
import sys
from pathlib import Path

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
    ("emissive", ("emissive", "emission", "glow")),
)

IMAGES = (".png", ".tga", ".jpg", ".jpeg", ".bmp")
VALID_LAYERS = ("shared", "ja", "jo")


def tokens(path):
    """A file's name as lower-case words, punctuation gone."""
    stem = os.path.splitext(os.path.basename(path))[0].lower()
    return [t for t in re.split(r"[^a-z0-9]+", stem) if t]


def shared_prefix(names):
    """The leading words every file in the set has in common."""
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

    for kind, kind_words in KINDS:
        for word in kind_words:
            token = re.sub(r"[^a-z0-9]+", "-", word).strip("-")
            if not token:
                continue
            if re.search(r"(^|-)%s($|-)" % re.escape(token), stem):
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


def normalize_material_rel(material):
    """Normalize material path like 'textures/stone/wall01.png' -> 'stone/wall01'."""
    rel = material.replace("\\", "/").strip("/")
    if rel.startswith("textures/"):
        rel = rel[len("textures/"):]
    elif rel.startswith("texture/"):
        rel = rel[len("texture/"):]
    stem, ext = os.path.splitext(rel)
    if ext.lower() in IMAGES or ext.lower() == ".dfm":
        rel = stem
    if not rel or ".." in rel.split("/"):
        raise SystemExit(f"invalid material relative path: {material!r}")
    return rel


def build_dfm_text(
    material_rel,
    has_normal=False,
    has_normal_height=False,
    has_orm=False,
    has_emissive=False,
    normal_scale=1.0,
    parallax_bias=0.0,
):
    """Format explicit MAT-03/MAT-04 .dfm text (no suffix guessing required)."""
    tex_base = f"textures/{material_rel}"
    lines = [
        "@version 1",
        "@kind dfm",
        f"albedo {tex_base}",
    ]
    if has_normal_height:
        lines.append(f"normal_height {tex_base}_n")
    elif has_normal:
        lines.append(f"normal {tex_base}_n")
    if has_orm:
        lines.append(f"orm {tex_base}_orm")
    if has_emissive:
        lines.append(f"emissive {tex_base}_e")
    if has_normal or has_normal_height:
        lines.append(f"normal_scale {normal_scale:.2f} {normal_scale:.2f}")
    if has_normal_height and parallax_bias > 0.0:
        lines.append(f"parallax_bias {parallax_bias:.3f}")
    return "\n".join(lines) + "\n"


def pack(
    found,
    out,
    flip_green,
    albedo,
    quiet=False,
    pack_height=False,
    dfm_path=None,
    material_rel=None,
    normal_scale=1.0,
    parallax_bias=0.035,
    check_albedo_strict=False,
):
    from PIL import Image

    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    written = []
    has_normal = False
    has_normal_height = False
    has_orm = False
    has_emissive = False

    if check_albedo_strict and "albedo" in found:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import check_albedo as ca  # noqa: E402

        metrics = ca.analyze_file(Path(found["albedo"]))
        if not quiet:
            print(
                f"albedo audit: {metrics.status} (mean={metrics.mean_lum:.2f} "
                f"lr={metrics.lr_diff:.3f} tb={metrics.tb_diff:.3f} "
                f"macro={metrics.macro_contrast:.3f} p99={metrics.p99:.3f})"
            )
        if metrics.status == "FAIL":
            raise SystemExit(
                f"albedo failed AST-30 check ({found['albedo']}): {'; '.join(metrics.reasons)}"
            )

    if "normal" in found:
        normal = Image.open(found["normal"]).convert("RGB")

        if flip_green:
            r, g, b = normal.split()
            normal = Image.merge("RGB", (r, g.point(lambda v: 255 - v), b))

        path = out + "_n.png"
        if pack_height and "height" in found:
            h_img = Image.open(found["height"]).convert("L")
            if h_img.size != normal.size:
                h_img = h_img.resize(normal.size, Image.Resampling.BILINEAR)
            r, g, b = normal.split()
            Image.merge("RGBA", (r, g, b, h_img)).save(path)
            has_normal_height = True
            written.append((path, "normal+height RGBA" + (", green flipped" if flip_green else "")))
        else:
            normal.save(path)
            has_normal = True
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

        packed = Image.merge("RGB", (channel("ao", 255),
                                     channel("roughness", 128),
                                     channel("metallic", 0)))

        path = out + "_orm.png"
        packed.save(path)
        has_orm = True
        written.append((path, "occlusion, roughness, metallic from %s"
                        % ", ".join(have)))

    if "emissive" in found:
        path = out + "_e.png"
        Image.open(found["emissive"]).convert("RGB").save(path)
        has_emissive = True
        written.append((path, "emissive"))

    if albedo and "albedo" in found:
        path = out + os.path.splitext(found["albedo"])[1].lower()
        shutil.copyfile(found["albedo"], path)
        written.append((path, "albedo, copied"))

    if dfm_path:
        rel = material_rel or os.path.basename(out)
        os.makedirs(os.path.dirname(dfm_path) or ".", exist_ok=True)
        dfm_text = build_dfm_text(
            rel,
            has_normal=has_normal,
            has_normal_height=has_normal_height,
            has_orm=has_orm,
            has_emissive=has_emissive,
            normal_scale=normal_scale,
            parallax_bias=parallax_bias if has_normal_height else 0.0,
        )
        with open(dfm_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(dfm_text)
        written.append((dfm_path, "explicit .dfm material (MAT-03/04)"))

    if not quiet:
        for path, what in written:
            print("%-56s %s" % (path, what))

        if "height" in found and not pack_height:
            print("%-56s %s" % ("(height map skipped; pass --pack-height)",
                                "packs height into _n.png alpha + normal_height in .dfm"))

    return written


def selftest():
    """Verify classification, ORM/normal packing, height-in-alpha, and data/ .dfm output."""
    import tempfile
    from PIL import Image

    failures = []

    def check(condition, what):
        print(("ok   " if condition else "FAIL ") + what)
        if not condition:
            failures.append(what)

    check(classify("rough-igneous-rock-normal-ogl.png") == "normal",
          "a normal-ogl file is a normal map")
    check(classify("rock-albedo.png") == "albedo", "an albedo is an albedo")
    check(classify("rock-ao.png") == "ao", "ao is occlusion")
    check(classify("rock-metallic.png") == "metallic", "metallic is metallic")
    check(classify("rock-roughness.png") == "roughness", "roughness is roughness")
    check(classify("rock.png") is None, "a file that says nothing is not guessed at")

    real = ["rough-igneous-rock-%s.png" % k for k in
            ("albedo", "ao", "roughness", "metallic", "normal-ogl", "height")]
    prefix = shared_prefix([tokens(n) for n in real])

    check(prefix == ["rough", "igneous", "rock"],
          "the words every file shares are the set's name, not a kind")
    check(classify("rough-igneous-rock-ao.png", prefix) == "ao",
          "the occlusion map of a set called rough-* is not a roughness map")
    check(classify("rough-igneous-rock-roughness.png", prefix) == "roughness",
          "and the roughness map still is one")
    check(shared_prefix([tokens("rock-albedo.png")]) == [],
          "one file has no shared prefix to strip")
    check(normalize_material_rel("textures/yavin/stone01.png") == "yavin/stone01",
          "normalize_material_rel strips textures/ prefix and image extension")

    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "set")
        os.makedirs(src)

        for kind, value in (("ao", 10), ("roughness", 20), ("metallic", 30), ("height", 200)):
            Image.new("L", (8, 8), value).save(os.path.join(src, "x-%s.png" % kind))

        Image.new("RGB", (8, 8), (128, 200, 255)).save(
            os.path.join(src, "x-normal-ogl.png"))
        Image.new("RGB", (8, 8), (120, 125, 118)).save(
            os.path.join(src, "x-albedo.png"))

        found, _ = find(src)
        data_root = os.path.join(tmp, "data")
        rel = normalize_material_rel("stone/yavin_wall")
        out = os.path.join(data_root, "shared", "texture", *rel.split("/"))
        dfm_out = os.path.join(data_root, "shared", "texture", *rel.split("/")) + ".dfm"

        pack(found, out, flip_green=False, albedo=True, quiet=True,
             pack_height=True, dfm_path=dfm_out, material_rel=rel)

        packed = Image.open(out + "_orm.png").convert("RGB").getpixel((0, 0))
        check(packed == (10, 20, 30),
              "occlusion, roughness and metallic land in R, G and B in that order")

        nh = Image.open(out + "_n.png").convert("RGBA").getpixel((0, 0))
        check(nh == (128, 200, 255, 200),
              "--pack-height embeds height into _n.png alpha channel")

        dfm_text = Path(dfm_out).read_text(encoding="utf-8")
        check("@version 1" in dfm_text and "@kind dfm" in dfm_text, "dfm header present")
        check("albedo textures/stone/yavin_wall" in dfm_text, "dfm writes explicit albedo")
        check("normal_height textures/stone/yavin_wall_n" in dfm_text, "dfm writes normal_height")
        check("orm textures/stone/yavin_wall_orm" in dfm_text, "dfm writes explicit orm")
        check("parallax_bias 0.035" in dfm_text, "dfm writes parallax_bias for normal_height")

        pack(found, out, flip_green=True, albedo=False, quiet=True, pack_height=False)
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
    p.add_argument("--out", help="direct output stem without extension (legacy mode)")
    p.add_argument("--data-root", default="data",
                   help="DF3 data/ root for --layer/--material mode (default: data)")
    p.add_argument("--layer", choices=VALID_LAYERS,
                   help="target DF3 layer under data/: shared, ja, or jo")
    p.add_argument("--material",
                   help="relative material path (e.g. stone/yavin_wall01) for --layer mode")
    p.add_argument("--no-dfm", action="store_true",
                   help="do not emit explicit .dfm alongside packed textures")
    p.add_argument("--flip-green", action="store_true",
                   help="invert normal green channel (DirectX -> OpenGL/Vulkan)")
    p.add_argument("--pack-height", action="store_true",
                   help="embed height map in _n.png alpha and emit normal_height in .dfm")
    p.add_argument("--normal-scale", type=float, default=1.0,
                   help="normal_scale in emitted .dfm (default: 1.0)")
    p.add_argument("--parallax-bias", type=float, default=0.035,
                   help="parallax_bias in emitted .dfm when --pack-height is used (default: 0.035)")
    p.add_argument("--albedo", action="store_true",
                   help="also copy the set's albedo into the target texture directory")
    p.add_argument("--check-albedo", action="store_true",
                   help="run AST-30 albedo validator and fail if baked lighting is detected")
    p.add_argument("--selftest", action="store_true")
    args = p.parse_args(argv[1:])

    if args.selftest:
        return selftest()

    if not args.directory:
        p.error("a source directory is required (or --selftest)")

    dfm_path = None
    material_rel = None
    if args.layer or args.material:
        if not (args.layer and args.material):
            p.error("--layer and --material must be provided together")
        material_rel = normalize_material_rel(args.material)
        out = os.path.join(args.data_root, args.layer, "texture", *material_rel.split("/"))
        if not args.no_dfm:
            dfm_path = out + ".dfm"
    elif args.out:
        out = args.out
        if not args.no_dfm:
            dfm_path = out + ".dfm"
    else:
        p.error("provide either --layer + --material or --out")

    found, skipped = find(args.directory)

    if not found:
        raise SystemExit("no maps recognised in %s" % args.directory)

    for path, why in skipped:
        print("skipped %s (%s)" % (os.path.relpath(path, args.directory), why))

    pack(
        found,
        out,
        args.flip_green,
        args.albedo,
        pack_height=args.pack_height,
        dfm_path=dfm_path,
        material_rel=material_rel,
        normal_scale=args.normal_scale,
        parallax_bias=args.parallax_bias,
        check_albedo_strict=args.check_albedo,
    )
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
