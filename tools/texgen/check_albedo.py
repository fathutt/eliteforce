#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================
"""PBR albedo validator (AST-30): detects baked lighting, cast beams, clipping,
and featureless flat albedo maps under data/{shared,ja,jo}/.

Usage:
    python3 tools/texgen/check_albedo.py path/to/albedo.png [more...]
    python3 tools/texgen/check_albedo.py data/jo/texture/coruscant_v2 --tsv out.tsv
    python3 tools/texgen/check_albedo.py --selftest
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import math
import os
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

IMAGE_EXTS = {".png", ".tga", ".jpg", ".jpeg", ".bmp"}

# Companion / non-albedo texture suffixes skipped when walking directories.
SKIP_SUFFIXES = (
    "_n", "_nh", "_norm", "_normal", "_orm", "_r", "_m", "_ao",
    "_rough", "_roughness", "_metal", "_metallic", "_h", "_height",
    "_disp", "_e", "_emissive", "_glow", "_lm", "_lightmap", "_mask",
)
SKIP_TOKENS = ("sky", "cubemap", "ibl", "env_", "lightmap", "sconce", "cove", "holo", "glass", "traffic_")


@dataclasses.dataclass
class AlbedoMetrics:
    path: str
    width: int
    height: int
    mean_lum: float
    std_lum: float
    lr_diff: float
    tb_diff: float
    macro_contrast: float
    p01: float
    p99: float
    p99_sat: float
    status: str  # "PASS", "WARN", "FAIL"
    reasons: list[str]


def is_companion_or_non_albedo(path: Path) -> bool:
    stem = path.stem.lower()
    for suf in SKIP_SUFFIXES:
        if stem.endswith(suf):
            return True
    parts = [p.lower() for p in path.parts]
    for tok in SKIP_TOKENS:
        if tok in stem or any(tok in p for p in parts[-3:-1]):
            return True
    return False


def _rgb_to_saturation(rgb01: np.ndarray) -> np.ndarray:
    cmax = rgb01.max(axis=2)
    cmin = rgb01.min(axis=2)
    delta = cmax - cmin
    sat = np.zeros_like(cmax)
    mask = cmax > 1e-5
    sat[mask] = delta[mask] / cmax[mask]
    return sat


def _macro_patch_contrast(lum: np.ndarray, grid: int = 8) -> float:
    """Detect localized baked light beams or hard cast-shadow bands (13.09 finding).

    Splits luminance into a grid x grid of macro blocks and returns p95 - p05 of
    block means. A sharp spotlight beam or door shadow creates high macro spread
    even when global left/right and top/bottom averages cancel out.
    """
    h, w = lum.shape
    gh = max(1, min(grid, h))
    gw = max(1, min(grid, w))
    # Crop cleanly to an exact multiple of (gh, gw)
    ch = (h // gh) * gh
    cw = (w // gw) * gw
    trimmed = lum[:ch, :cw]
    blocks = trimmed.reshape(gh, ch // gh, gw, cw // gw).mean(axis=(1, 3))
    flat = blocks.ravel()
    if flat.size < 4:
        return 0.0
    return float(np.percentile(flat, 95) - np.percentile(flat, 5))


def analyze_rgb(
    rgb: np.ndarray,
    label: str,
    *,
    max_grad: float = 0.06,
    max_macro_contrast: float = 0.32,
    max_p99: float = 0.96,
    min_std: float = 0.008,
    allow_flat: bool = False,
) -> AlbedoMetrics:
    arr = np.asarray(rgb, dtype=np.float32)
    if arr.ndim != 3 or arr.shape[2] < 3:
        raise ValueError(f"{label}: expected RGB/RGBA array, got shape {arr.shape}")
    arr = arr[:, :, :3]
    if arr.max() > 1.0:
        arr01 = np.clip(arr / 255.0, 0.0, 1.0)
    else:
        arr01 = np.clip(arr, 0.0, 1.0)

    h, w, _ = arr01.shape
    lum = arr01[:, :, 0] * 0.2126 + arr01[:, :, 1] * 0.7152 + arr01[:, :, 2] * 0.0722

    mean_lum = float(lum.mean())
    std_lum = float(lum.std())
    lr_diff = abs(float(lum[:, : max(1, w // 2)].mean()) - float(lum[:, w // 2 :].mean())) if w > 1 else 0.0
    tb_diff = abs(float(lum[: max(1, h // 2), :].mean()) - float(lum[h // 2 :, :].mean())) if h > 1 else 0.0
    macro_contrast = _macro_patch_contrast(lum, grid=8)
    p01 = float(np.percentile(lum, 1))
    p99 = float(np.percentile(lum, 99))
    sat = _rgb_to_saturation(arr01)
    p99_sat = float(np.percentile(sat, 99))

    fails: list[str] = []
    warns: list[str] = []

    if lr_diff > max_grad:
        fails.append(f"baked LR gradient {lr_diff:.3f} > {max_grad:.3f}")
    if tb_diff > max_grad:
        fails.append(f"baked TB gradient {tb_diff:.3f} > {max_grad:.3f}")
    if macro_contrast > max_macro_contrast:
        fails.append(f"baked beam/shadow macro contrast {macro_contrast:.3f} > {max_macro_contrast:.3f}")
    if p99 > max_p99:
        fails.append(f"clipped highlight p99={p99:.3f} > {max_p99:.3f}")
    if not allow_flat and std_lum < min_std:
        fails.append(f"flat albedo std={std_lum:.4f} < {min_std:.4f}")

    if mean_lum < 0.03:
        warns.append(f"very dark albedo mean={mean_lum:.3f}")
    elif mean_lum > 0.88:
        warns.append(f"very bright albedo mean={mean_lum:.3f}")
    if p99_sat > 0.92:
        warns.append(f"oversaturated p99_sat={p99_sat:.3f}")

    if fails:
        status = "FAIL"
        reasons = fails + warns
    elif warns:
        status = "WARN"
        reasons = warns
    else:
        status = "PASS"
        reasons = []

    return AlbedoMetrics(
        path=label,
        width=w,
        height=h,
        mean_lum=mean_lum,
        std_lum=std_lum,
        lr_diff=lr_diff,
        tb_diff=tb_diff,
        macro_contrast=macro_contrast,
        p01=p01,
        p99=p99,
        p99_sat=p99_sat,
        status=status,
        reasons=reasons,
    )


def analyze_file(path: Path, **kwargs) -> AlbedoMetrics:
    with Image.open(path) as img:
        rgb = np.asarray(img.convert("RGB"), dtype=np.float32)
    return analyze_rgb(rgb, str(path), **kwargs)


def collect_targets(inputs: list[str], include_all: bool) -> list[Path]:
    targets: list[Path] = []
    for raw in inputs:
        p = Path(raw)
        if p.is_file():
            targets.append(p)
        elif p.is_dir():
            for root, _dirs, files in os.walk(p):
                for name in sorted(files):
                    fp = Path(root) / name
                    if fp.suffix.lower() not in IMAGE_EXTS:
                        continue
                    if not include_all and is_companion_or_non_albedo(fp):
                        continue
                    targets.append(fp)
        else:
            raise SystemExit(f"check_albedo: path not found: {raw}")
    return targets


def selftest() -> int:
    rng = np.random.default_rng(42)
    failures: list[str] = []

    def check(cond: bool, msg: str) -> None:
        print(("ok   " if cond else "FAIL ") + msg)
        if not cond:
            failures.append(msg)

    # 1. Clean tiled matte stone albedo -> PASS
    clean = np.clip(120.0 + rng.normal(0.0, 10.0, (128, 128, 3)), 0, 255).astype(np.uint8)
    m_clean = analyze_rgb(clean, "clean_stone")
    check(m_clean.status == "PASS", f"clean neutral albedo passes ({m_clean.status}, {m_clean.reasons})")

    # 2. Baked left-to-right directional light gradient -> FAIL
    grad_x = np.linspace(60.0, 200.0, 128)[None, :, None]
    baked_lr = np.clip(grad_x + rng.normal(0.0, 5.0, (128, 128, 3)), 0, 255).astype(np.uint8)
    m_lr = analyze_rgb(baked_lr, "baked_lr")
    check(m_lr.status == "FAIL" and any("LR gradient" in r for r in m_lr.reasons),
          "directional LR gradient fails")

    # 3. Centered spotlight beam (symmetric LR/TB means, high macro contrast!) -> FAIL
    beam = np.full((128, 128, 3), 90.0, dtype=np.float32) + rng.normal(0.0, 4.0, (128, 128, 3))
    beam[44:84, 44:84, :] = 225.0
    m_beam = analyze_rgb(np.clip(beam, 0, 255).astype(np.uint8), "center_beam")
    check(m_beam.lr_diff < 0.02 and m_beam.tb_diff < 0.02, "centered beam fools LR/TB averages")
    check(m_beam.status == "FAIL" and any("macro contrast" in r for r in m_beam.reasons),
          "centered light beam caught by 8x8 macro contrast")

    # 4. Clipped white specular highlights -> FAIL
    spec = clean.copy()
    spec[:16, :16, :] = 255
    m_spec = analyze_rgb(spec, "clipped_spec")
    check(m_spec.status == "FAIL" and any("clipped highlight" in r for r in m_spec.reasons),
          "clipped p99 highlight fails")

    # 5. Completely flat plastic albedo -> FAIL unless allow_flat
    flat = np.full((64, 64, 3), 128, dtype=np.uint8)
    m_flat = analyze_rgb(flat, "flat_albedo")
    check(m_flat.status == "FAIL" and any("flat albedo" in r for r in m_flat.reasons),
          "flat albedo fails by default")
    m_flat_ok = analyze_rgb(flat, "flat_albedo", allow_flat=True)
    check(m_flat_ok.status == "PASS", "flat albedo passes with allow_flat=True")

    # 6. Directory walk skips companion maps (_n, _orm)
    with tempfile.TemporaryDirectory() as tmp:
        td = Path(tmp)
        Image.fromarray(clean, mode="RGB").save(td / "wall.png")
        Image.fromarray(flat, mode="RGB").save(td / "wall_n.png")
        Image.fromarray(flat, mode="RGB").save(td / "wall_orm.png")
        found = collect_targets([str(td)], include_all=False)
        check([p.name for p in found] == ["wall.png"], "directory walk skips _n and _orm")

    if failures:
        print(f"check_albedo: {len(failures)} selftest failure(s)", file=sys.stderr)
        return 1
    print("check_albedo: selftest passed")
    return 0


def main(argv: list[str]) -> int:
    p = argparse.ArgumentParser(description="Validate PBR albedo maps for baked lighting (AST-30).")
    p.add_argument("paths", nargs="*", help="image file(s) or directory tree(s) to check")
    p.add_argument("--max-grad", type=float, default=0.06, help="max allowed LR/TB luminance gradient (default 0.06)")
    p.add_argument("--max-macro", type=float, default=0.32, help="max allowed 8x8 block p95-p05 contrast (default 0.32)")
    p.add_argument("--max-p99", type=float, default=0.96, help="max allowed 99th-percentile luminance (default 0.96)")
    p.add_argument("--min-std", type=float, default=0.008, help="min luminance std-dev for non-flat albedo (default 0.008)")
    p.add_argument("--allow-flat", action="store_true", help="do not fail uniform solid-color albedos")
    p.add_argument("--include-all", action="store_true", help="do not skip _n/_orm/sky/emissive filenames")
    p.add_argument("--tsv", help="write full metrics table to TSV file")
    p.add_argument("--json", dest="json_out", help="write full metrics to JSON file")
    p.add_argument("--strict", action="store_true", help="return non-zero exit code on any FAIL")
    p.add_argument("--selftest", action="store_true", help="run built-in self-tests")
    args = p.parse_args(argv[1:])

    if args.selftest:
        return selftest()
    if not args.paths:
        p.error("provide at least one file/directory or --selftest")

    targets = collect_targets(args.paths, include_all=args.include_all)
    if not targets:
        print("check_albedo: no albedo images found")
        return 0

    results = [
        analyze_file(
            t,
            max_grad=args.max_grad,
            max_macro_contrast=args.max_macro,
            max_p99=args.max_p99,
            min_std=args.min_std,
            allow_flat=args.allow_flat,
        )
        for t in targets
    ]

    pass_n = sum(1 for r in results if r.status == "PASS")
    warn_n = sum(1 for r in results if r.status == "WARN")
    fail_n = sum(1 for r in results if r.status == "FAIL")

    for r in results:
        note = "; ".join(r.reasons) if r.reasons else "ok"
        print(
            f"{r.status:4s} {r.path}  ({r.width}x{r.height} mean={r.mean_lum:.2f} "
            f"lr={r.lr_diff:.3f} tb={r.tb_diff:.3f} macro={r.macro_contrast:.3f} p99={r.p99:.3f})  {note}"
        )

    print(f"check_albedo: {len(results)} checked: {pass_n} PASS, {warn_n} WARN, {fail_n} FAIL")

    if args.tsv:
        out = Path(args.tsv)
        out.parent.mkdir(parents=True, exist_ok=True)
        with out.open("w", encoding="utf-8", newline="") as f:
            f.write("status\tpath\twidth\theight\tmean_lum\tstd_lum\tlr_diff\ttb_diff\tmacro_contrast\tp01\tp99\tp99_sat\treasons\n")
            for r in results:
                f.write(
                    f"{r.status}\t{r.path}\t{r.width}\t{r.height}\t{r.mean_lum:.4f}\t{r.std_lum:.4f}\t"
                    f"{r.lr_diff:.4f}\t{r.tb_diff:.4f}\t{r.macro_contrast:.4f}\t{r.p01:.4f}\t"
                    f"{r.p99:.4f}\t{r.p99_sat:.4f}\t{'; '.join(r.reasons)}\n"
                )

    if args.json_out:
        out = Path(args.json_out)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps([dataclasses.asdict(r) for r in results], indent=2) + "\n", encoding="utf-8")

    return 1 if (args.strict and fail_n > 0) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
