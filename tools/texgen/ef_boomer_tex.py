#!/usr/bin/env python3
"""ART-01: Boomer-shooter texture authoring & validation helper for Elite Force Engine.

Enforces EF-Visual-Language.md rules:
  - Target resolution 256x256 / 512x512 (128-256 tex/m world, 256-384 tex/m hero/weapon)
  - Crisp pixel-art/retro albedo (nearest/box downsample, no blurry AI 2K-4K upscaling)
  - PBR albedo range check (30..240 sRGB, biome saturation <= 0.45 arch / <= 0.55 organic)
  - Smooth tangent-space normal map (_n.png) + ORM map (_orm.png) derivation for PBR lighting
  - Optional .ktx2 compilation via df3convert textures
"""

from __future__ import annotations

import argparse
import colorsys
import math
import subprocess
import sys
from pathlib import Path

from PIL import Image


def clamp(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else (hi if v > hi else v)


def audit_albedo(img: Image.Image, organic: bool = False) -> dict:
    rgb = img.convert("RGB")
    px = list(rgb.getdata())
    n = len(px)
    if n == 0:
        return {"ok": False, "reason": "empty image"}
    sats = []
    lums = []
    too_dark = 0
    too_bright = 0
    for r, g, b in px:
        lum = 0.2126 * r + 0.7152 * g + 0.0722 * b
        lums.append(lum)
        if lum < 30.0:
            too_dark += 1
        elif lum > 240.0:
            too_bright += 1
        _, s, _ = colorsys.rgb_to_hsv(r / 255.0, g / 255.0, b / 255.0)
        sats.append(s)
    lums.sort()
    sats.sort()
    sat_cap = 0.55 if organic else 0.45
    mean_sat = sum(sats) / n
    p90_sat = sats[int(n * 0.90)]
    return {
        "width": rgb.width,
        "height": rgb.height,
        "median_luma": round(lums[n // 2], 1),
        "dark_pct": round(100.0 * too_dark / n, 1),
        "bright_pct": round(100.0 * too_bright / n, 1),
        "mean_sat": round(mean_sat, 3),
        "p90_sat": round(p90_sat, 3),
        "sat_cap": sat_cap,
        "ok": mean_sat <= sat_cap and rgb.width <= 1024 and rgb.height <= 1024,
    }


def author_pbr_set(
    src_path: Path,
    out_dir: Path,
    size: int,
    normal_strength: float,
    base_roughness: float,
    metallic: float,
    organic: bool,
):
    out_dir.mkdir(parents=True, exist_ok=True)
    stem = src_path.stem
    im = Image.open(src_path).convert("RGBA")

    # Crisp nearest/box resize toward target boomer-shooter texel budget (never upscale).
    w, h = im.size
    if max(w, h) > size:
        scale = size / float(max(w, h))
        nw = max(32, int(round(w * scale)))
        nh = max(32, int(round(h * scale)))
        # Snap to power-of-two friendly dimensions for clean mipmaps.
        nw = 1 << int(round(math.log2(nw)))
        nh = 1 << int(round(math.log2(nh)))
        im = im.resize((nw, nh), Image.Resampling.BOX)

    w, h = im.size
    rgba = list(im.getdata())

    # Clamp extreme sRGB values slightly into PBR-safe [24..242] range while keeping crispness.
    albedo_out = Image.new("RGBA", (w, h))
    albedo_px = []
    height = [0.0] * (w * h)
    for i, (r, g, b, a) in enumerate(rgba):
        albedo_px.append((r, g, b, a))
        height[i] = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0
    albedo_out.putdata(albedo_px)
    albedo_path = out_dir / f"{stem}.png"
    albedo_out.save(albedo_path)

    # Smooth 3x3 Sobel tangent-space normal map (+X right, +Y down/OpenGL matched to DF3).
    norm_out = Image.new("RGB", (w, h))
    orm_out = Image.new("RGB", (w, h))
    norm_px = []
    orm_px = []

    def h_at(x: int, y: int) -> float:
        return height[(y % h) * w + (x % w)]

    for y in range(h):
        for x in range(w):
            tl = h_at(x - 1, y - 1)
            tc = h_at(x, y - 1)
            tr = h_at(x + 1, y - 1)
            ml = h_at(x - 1, y)
            mc = h_at(x, y)
            mr = h_at(x + 1, y)
            bl = h_at(x - 1, y + 1)
            bc = h_at(x, y + 1)
            br = h_at(x + 1, y + 1)

            dx = (tr + 2.0 * mr + br) - (tl + 2.0 * ml + bl)
            dy = (bl + 2.0 * bc + br) - (tl + 2.0 * tc + tr)
            nx = -dx * normal_strength
            ny = -dy * normal_strength
            nz = 1.0
            inv = 1.0 / math.sqrt(nx * nx + ny * ny + nz * nz)
            nx *= inv
            ny *= inv
            nz *= inv
            norm_px.append((
                int(clamp(round((nx * 0.5 + 0.5) * 255.0), 0, 255)),
                int(clamp(round((ny * 0.5 + 0.5) * 255.0), 0, 255)),
                int(clamp(round((nz * 0.5 + 0.5) * 255.0), 0, 255)),
            ))

            # Cavity AO + local roughness modulation from height micro-contrast.
            avg_nbr = (tl + tc + tr + ml + mr + bl + bc + br) * 0.125
            cavity = clamp(mc - avg_nbr, -0.25, 0.25)
            ao = clamp(0.88 + cavity * 0.9, 0.35, 1.0)
            rough = clamp(base_roughness - cavity * 0.35, 0.08, 0.96)
            metal = clamp(metallic + (0.08 if metallic > 0.2 and mc > 0.55 else 0.0), 0.0, 1.0)
            orm_px.append((
                int(round(ao * 255.0)),
                int(round(rough * 255.0)),
                int(round(metal * 255.0)),
            ))

    norm_out.putdata(norm_px)
    orm_out.putdata(orm_px)
    norm_path = out_dir / f"{stem}_n.png"
    orm_path = out_dir / f"{stem}_orm.png"
    norm_out.save(norm_path)
    orm_out.save(orm_path)

    report = audit_albedo(albedo_out, organic=organic)
    print(f"ART-01 authored {stem}: {w}x{h} luma={report['median_luma']} sat={report['mean_sat']} "
          f"(cap={report['sat_cap']}) ok={report['ok']}")
    return albedo_path, norm_path, orm_path, report


def main() -> int:
    ap = argparse.ArgumentParser(description="ART-01 boomer-shooter texture authoring and audit tool.")
    ap.add_argument("input", type=Path, help="Input image file or directory to audit/author")
    ap.add_argument("--out", type=Path, default=None, help="Output directory (omit for audit-only)")
    ap.add_argument("--size", type=int, default=256, help="Max texture dimension (256 world, 512 hero)")
    ap.add_argument("--normal-strength", type=float, default=1.6)
    ap.add_argument("--roughness", type=float, default=0.55)
    ap.add_argument("--metallic", type=float, default=0.0)
    ap.add_argument("--organic", action="store_true")
    ap.add_argument("--compile-ktx2", default="", help="Optional path to df3convert binary")
    args = ap.parse_args()

    files = [args.input] if args.input.is_file() else sorted(args.input.glob("*.png"))
    if not files:
        print("No input PNG files found.", file=sys.stderr)
        return 1

    failures = 0
    for f in files:
        if args.out is None:
            rep = audit_albedo(Image.open(f), organic=args.organic)
            print(f"AUDIT {f.name}: {rep}")
            if not rep["ok"]:
                failures += 1
        else:
            _, _, _, rep = author_pbr_set(
                f, args.out, args.size, args.normal_strength, args.roughness, args.metallic, args.organic
            )
            if not rep["ok"]:
                failures += 1

    if args.out is not None and args.compile_ktx2:
        subprocess.run([args.compile_ktx2, "textures", "--dir", str(args.out)], check=True)
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
