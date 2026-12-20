#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================

"""FX-20: Deterministic procedural 8x8 flipbook & sprite atlas generator for DF3 explosions.

Generates 100% original, retail-free RGBA PNG atlases and matching .dfm materials
in data/shared/gfx/exp/ calibrated to DF3's OT / ME1-LE visual tier:
  - df3_fireball_8x8.png (1024x1024, 64 frames 128x128): turbulent expanding fireball
  - df3_smoke_8x8.png    (1024x1024, 64 frames 128x128): volume-shaded neutral smoke plume
  - df3_shockwave.png    (512x512): crisp shockwave ring with soft trailing halo
  - df3_spark.png        (256x64):  hot velocity-stretched spark streak
  - df3_flash.png        (256x256): intense core flash with subtle OT star spikes
"""

from __future__ import annotations

import math
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    denom = edge1 - edge0
    if abs(denom) < 1e-6:
        return np.zeros_like(x, dtype=np.float32)
    t = np.clip((x - edge0) / denom, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def make_perm(seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    p = np.arange(256, dtype=np.int32)
    rng.shuffle(p)
    return np.concatenate([p, p])


def value_noise_3d(x: np.ndarray, y: np.ndarray, z: np.ndarray, perm: np.ndarray) -> np.ndarray:
    xi = np.floor(x).astype(np.int32) & 255
    yi = np.floor(y).astype(np.int32) & 255
    zi = np.floor(z).astype(np.int32) & 255

    xf = x - np.floor(x)
    yf = y - np.floor(y)
    zf = z - np.floor(z)

    u = xf * xf * (3.0 - 2.0 * xf)
    v = yf * yf * (3.0 - 2.0 * yf)
    w = zf * zf * (3.0 - 2.0 * zf)

    def h(ix: np.ndarray, iy: np.ndarray, iz: np.ndarray) -> np.ndarray:
        return perm[perm[perm[ix & 255] + (iy & 255)] + (iz & 255)].astype(np.float32) * (1.0 / 255.0)

    c000 = h(xi, yi, zi)
    c100 = h(xi + 1, yi, zi)
    c010 = h(xi, yi + 1, zi)
    c110 = h(xi + 1, yi + 1, zi)
    c001 = h(xi, yi, zi + 1)
    c101 = h(xi + 1, yi, zi + 1)
    c011 = h(xi, yi + 1, zi + 1)
    c111 = h(xi + 1, yi + 1, zi + 1)

    x00 = c000 + (c100 - c000) * u
    x10 = c010 + (c110 - c010) * u
    x01 = c001 + (c101 - c001) * u
    x11 = c011 + (c111 - c011) * u

    y0 = x00 + (x10 - x00) * v
    y1 = x01 + (x11 - x01) * v
    return y0 + (y1 - y0) * w


def fbm_3d(x: np.ndarray, y: np.ndarray, z: np.ndarray, perm: np.ndarray, octaves: int = 4) -> np.ndarray:
    total = np.zeros_like(x, dtype=np.float32)
    amp = 0.5
    freq = 1.0
    norm = 0.0
    for _ in range(octaves):
        total += value_noise_3d(x * freq, y * freq, z * freq, perm) * amp
        norm += amp
        freq *= 2.03
        amp *= 0.5
    return total / norm


def generate_fireball_atlas(out_path: Path, grid: int = 8, cell: int = 128) -> None:
    perm_a = make_perm(19770525)
    perm_b = make_perm(19800521)

    # 7 asymmetric billowing explosion lobes expanding outward from center (breaks circular silhouette)
    lobes = [
        (0.00, 0.00, 0.54, 0.22),
        (0.42, -0.28, 0.42, 0.46),
        (-0.44, -0.22, 0.40, 0.48),
        (0.36, 0.34, 0.38, 0.45),
        (-0.34, 0.38, 0.39, 0.44),
        (0.05, -0.46, 0.37, 0.52),
        (-0.14, 0.12, 0.45, 0.34),
    ]

    atlas = np.zeros((grid * cell, grid * cell, 4), dtype=np.uint8)
    lin = np.linspace(-1.0, 1.0, cell, dtype=np.float32)
    gx, gy = np.meshgrid(lin, lin)
    r = np.sqrt(gx * gx + gy * gy)
    edge_fade = smoothstep(0.97, 0.72, r)

    total_frames = grid * grid
    for idx in range(total_frames):
        t = idx / float(total_frames - 1)
        expand = 0.36 + 0.64 * math.pow(t, 0.42)
        z_time = np.full_like(gx, t * 4.2, dtype=np.float32)

        # Multi-lobe turbulent fire cluster (distinct asymmetric billows, never a smooth ball)
        cluster = np.zeros_like(gx, dtype=np.float32)
        for lx, ly, lrad, ldrift in lobes:
            cx = lx * (0.30 + ldrift * math.pow(t, 0.55))
            cy = ly * (0.30 + ldrift * math.pow(t, 0.55)) - t * 0.08
            lr = lrad * expand
            d = np.sqrt((gx - cx) ** 2 + (gy - cy) ** 2) / max(lr, 0.08)
            cluster = np.maximum(cluster, np.clip(1.0 - d, 0.0, 1.0))

        # Domain-warped FBM + ridged billowing folds
        adv = 1.0 - 0.42 * t
        sx = gx * (3.1 * adv)
        sy = gy * (3.1 * adv) - t * 0.55
        wx = fbm_3d(sx + 3.1, sy + 1.7, z_time, perm_a, 3) - 0.5
        wy = fbm_3d(sx + 8.4, sy + 5.2, z_time + 1.3, perm_b, 3) - 0.5
        warp_strength = 0.65 + 0.65 * t
        n_main = fbm_3d(sx + wx * warp_strength, sy + wy * warp_strength, z_time * 1.2, perm_a, 4)
        n_detail = fbm_3d(sx * 2.8 - wy * 0.9, sy * 2.8 + wx * 0.9, z_time * 1.9 + 4.0, perm_b, 3)
        billow = 1.0 - np.abs(n_main * 2.0 - 1.0)

        density = cluster * 1.15 + (n_main - 0.44) * (0.95 + 0.55 * t) + (n_detail - 0.5) * 0.42
        age_thin = 1.0 - 0.52 * math.pow(t, 1.55)
        alpha = smoothstep(0.14 + 0.24 * t, 0.52 + 0.18 * t, density) * edge_fade * age_thin
        alpha = np.clip(alpha, 0.0, 1.0)

        # High-contrast turbulent temperature: blazing pockets & dark rolling smoke folds
        core_heat = np.power(np.clip(cluster, 0.0, 1.0), 0.75) * (1.0 - 0.45 * math.pow(t, 0.85))
        flame_pockets = np.clip((billow * 0.72 + n_detail * 0.48 - 0.28) * 1.85, 0.0, 1.0)
        temp = np.clip(core_heat * 0.72 + flame_pockets * (0.55 + 0.25 * (1.0 - t)), 0.0, 1.0)
        temp *= smoothstep(0.05, 0.40, alpha)

        red = np.clip(temp * 1.15, 0.0, 1.0)
        green = np.clip(np.power(temp, 1.50) * 0.88, 0.0, 1.0)
        blue = np.clip(np.power(temp, 2.80) * 0.58, 0.0, 1.0)

        row = idx // grid
        col = idx % grid
        y0, y1 = row * cell, (row + 1) * cell
        x0, x1 = col * cell, (col + 1) * cell
        atlas[y0:y1, x0:x1, 0] = (red * 255.0 + 0.5).astype(np.uint8)
        atlas[y0:y1, x0:x1, 1] = (green * 255.0 + 0.5).astype(np.uint8)
        atlas[y0:y1, x0:x1, 2] = (blue * 255.0 + 0.5).astype(np.uint8)
        atlas[y0:y1, x0:x1, 3] = (alpha * 255.0 + 0.5).astype(np.uint8)

    Image.fromarray(atlas, mode="RGBA").save(out_path, optimize=True)


def generate_smoke_atlas(out_path: Path, grid: int = 8, cell: int = 128) -> None:
    perm_a = make_perm(19830525)
    perm_b = make_perm(20020328)

    puffs = [
        (0.00, 0.05, 0.48, 0.24),
        (-0.36, -0.18, 0.42, 0.42),
        (0.38, -0.24, 0.40, 0.45),
        (-0.28, 0.34, 0.38, 0.40),
        (0.32, 0.30, 0.39, 0.42),
        (0.02, -0.38, 0.38, 0.48),
    ]

    atlas = np.zeros((grid * cell, grid * cell, 4), dtype=np.uint8)
    lin = np.linspace(-1.0, 1.0, cell, dtype=np.float32)
    gx, gy = np.meshgrid(lin, lin)
    r = np.sqrt(gx * gx + gy * gy)
    edge_fade = smoothstep(0.97, 0.68, r)

    total_frames = grid * grid
    for idx in range(total_frames):
        t = idx / float(total_frames - 1)
        expand = 0.48 + 0.52 * math.pow(t, 0.52)
        z_time = np.full_like(gx, t * 2.8, dtype=np.float32)

        cluster = np.zeros_like(gx, dtype=np.float32)
        for px, py, prad, pdrift in puffs:
            cx = px * (0.35 + pdrift * math.pow(t, 0.6))
            cy = py * (0.35 + pdrift * math.pow(t, 0.6)) - t * 0.10
            pr = prad * expand
            d = np.sqrt((gx - cx) ** 2 + (gy - cy) ** 2) / max(pr, 0.08)
            cluster = np.maximum(cluster, np.clip(1.0 - d, 0.0, 1.0))

        sx = gx * (2.8 - 0.5 * t)
        sy = gy * (2.8 - 0.5 * t) - t * 0.72
        wx = fbm_3d(sx + 2.1, sy + 6.3, z_time, perm_a, 3) - 0.5
        wy = fbm_3d(sx + 9.7, sy + 1.4, z_time + 2.0, perm_b, 3) - 0.5
        cloud = fbm_3d(sx + wx * 0.85, sy + wy * 0.85, z_time, perm_a, 4)
        detail = fbm_3d(sx * 2.5 - wy * 0.7, sy * 2.5 + wx * 0.7, z_time * 1.4 + 3.0, perm_b, 3)

        density = cluster * 1.10 + (cloud - 0.44) * 1.05 + (detail - 0.5) * 0.35
        env = (0.45 + 0.55 * min(1.0, t / 0.12)) * (1.0 - 0.50 * math.pow(t, 1.6))
        alpha = smoothstep(0.14 + 0.16 * t, 0.56 + 0.14 * t, density) * edge_fade * env
        alpha = np.clip(alpha, 0.0, 1.0)

        # Directional pseudo-3D puff lighting (R == G == B neutral gray on all profiles)
        top_bias = np.clip(0.58 - gy * 0.38, 0.14, 0.96)
        lobe_shade = np.clip(0.24 + cloud * 0.48 + detail * 0.16 + top_bias * 0.24 - (1.0 - cluster) * 0.14, 0.14, 0.96)
        gray = (lobe_shade * 255.0 + 0.5).astype(np.uint8)

        row = idx // grid
        col = idx % grid
        y0, y1 = row * cell, (row + 1) * cell
        x0, x1 = col * cell, (col + 1) * cell
        atlas[y0:y1, x0:x1, 0] = gray
        atlas[y0:y1, x0:x1, 1] = gray
        atlas[y0:y1, x0:x1, 2] = gray
        atlas[y0:y1, x0:x1, 3] = (alpha * 255.0 + 0.5).astype(np.uint8)

    Image.fromarray(atlas, mode="RGBA").save(out_path, optimize=True)


def generate_shockwave(out_path: Path, size: int = 512) -> None:
    perm = make_perm(19971010)
    lin = np.linspace(-1.0, 1.0, size, dtype=np.float32)
    gx, gy = np.meshgrid(lin, lin)
    r = np.sqrt(gx * gx + gy * gy)
    ang = np.arctan2(gy, gx)

    ripple = 0.93 + 0.07 * np.sin(ang * 14.0) * np.cos(ang * 5.0)
    noise = fbm_3d(gx * 4.5 + 1.5, gy * 4.5 + 2.5, np.zeros_like(gx), perm, 3)

    # Single crisp shockwave crest at r=0.80 with smooth inner trailing fade and sharp outer dropoff
    outer = smoothstep(0.92, 0.81, r)
    inner = smoothstep(0.45, 0.80, r)
    crest = np.exp(-np.power((r - 0.80) / 0.055, 2.0))
    intensity = np.clip((outer * inner * 0.55 + crest * 0.90) * ripple * (0.86 + 0.24 * noise), 0.0, 1.0)
    intensity *= smoothstep(0.96, 0.86, r)

    img = np.zeros((size, size, 4), dtype=np.uint8)
    val = (intensity * 255.0 + 0.5).astype(np.uint8)
    img[:, :, 0] = val
    img[:, :, 1] = val
    img[:, :, 2] = val
    img[:, :, 3] = val
    Image.fromarray(img, mode="RGBA").save(out_path, optimize=True)


def generate_spark(out_path: Path, width: int = 256, height: int = 64) -> None:
    u = np.linspace(0.0, 1.0, width, dtype=np.float32)
    v = np.linspace(-1.0, 1.0, height, dtype=np.float32)
    gu, gv = np.meshgrid(u, v)

    # Bright hot head near u=0.82, smooth tapered tail toward u=0.0.
    along = smoothstep(0.0, 0.78, gu) * smoothstep(1.0, 0.84, gu)
    head = np.exp(-np.power((gu - 0.82) / 0.11, 2.0)) * np.exp(-np.power(gv / 0.28, 2.0))
    across = np.exp(-np.power(gv / (0.14 + 0.22 * gu), 2.0))
    lum = np.clip(along * across * 0.85 + head * 0.95, 0.0, 1.0)

    img = np.zeros((height, width, 4), dtype=np.uint8)
    img[:, :, 0] = (np.clip(lum * 1.15, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    img[:, :, 1] = (np.clip(np.power(lum, 1.15) * 1.05, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    img[:, :, 2] = (np.clip(np.power(lum, 1.8) * 0.95, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    img[:, :, 3] = (lum * 255.0 + 0.5).astype(np.uint8)
    Image.fromarray(img, mode="RGBA").save(out_path, optimize=True)


def generate_flash(out_path: Path, size: int = 256) -> None:
    lin = np.linspace(-1.0, 1.0, size, dtype=np.float32)
    gx, gy = np.meshgrid(lin, lin)
    r = np.sqrt(gx * gx + gy * gy)

    core = np.exp(-np.power(r / 0.24, 2.0))
    halo = np.exp(-np.power(r / 0.52, 2.0)) * 0.45
    # Subtle horizontal anamorphic + 4-point OT flare accent
    h_streak = np.exp(-np.abs(gy) * 16.0) * np.exp(-np.abs(gx) * 2.6) * 0.35
    v_streak = np.exp(-np.abs(gx) * 22.0) * np.exp(-np.abs(gy) * 4.5) * 0.16
    lum = np.clip((core + halo + h_streak + v_streak) * smoothstep(0.98, 0.72, r), 0.0, 1.0)

    img = np.zeros((size, size, 4), dtype=np.uint8)
    val = (lum * 255.0 + 0.5).astype(np.uint8)
    img[:, :, 0] = val
    img[:, :, 1] = val
    img[:, :, 2] = val
    img[:, :, 3] = val
    Image.fromarray(img, mode="RGBA").save(out_path, optimize=True)


def write_dfm_materials(exp_dir: Path) -> None:
    materials = {
        "df3_fireball.dfm": """@version 2
@kind dfm
material {
  cull: none
  stage0 {
    map: gfx/exp/df3_fireball_8x8
    blend: src_alpha one_minus_src_alpha
    rgb: vertex
    alpha: vertex
  }
}
""",
        "df3_fireball_add.dfm": """@version 2
@kind dfm
material {
  cull: none
  stage0 {
    map: gfx/exp/df3_fireball_8x8
    blend: one one
    rgb: vertex
    alpha: vertex
  }
}
""",
        "df3_smoke.dfm": """@version 2
@kind dfm
material {
  cull: none
  stage0 {
    map: gfx/exp/df3_smoke_8x8
    blend: src_alpha one_minus_src_alpha
    rgb: vertex
    alpha: vertex
  }
}
""",
        "df3_shockwave.dfm": """@version 2
@kind dfm
material {
  cull: none
  stage0 {
    map: gfx/exp/df3_shockwave
    blend: one one
    rgb: vertex
    alpha: vertex
  }
}
""",
        "df3_spark.dfm": """@version 2
@kind dfm
material {
  cull: none
  stage0 {
    map: gfx/exp/df3_spark
    blend: one one
    rgb: vertex
    alpha: vertex
  }
}
""",
        "df3_flash.dfm": """@version 2
@kind dfm
material {
  cull: none
  stage0 {
    map: gfx/exp/df3_flash
    blend: one one
    rgb: vertex
    alpha: vertex
  }
}
""",
    }
    for name, body in materials.items():
        p = exp_dir / name
        p.write_text(body, encoding="utf-8", newline="\n")
        os.chmod(p, 0o644)


def main() -> int:
    repo_root = Path(__file__).resolve().parents[2]
    exp_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else (repo_root / "data" / "shared" / "gfx" / "exp")
    exp_dir.mkdir(parents=True, exist_ok=True)

    print(f"Generating DF3 explosion atlases into {exp_dir}...")
    generate_fireball_atlas(exp_dir / "df3_fireball_8x8.png")
    generate_smoke_atlas(exp_dir / "df3_smoke_8x8.png")
    generate_shockwave(exp_dir / "df3_shockwave.png")
    generate_spark(exp_dir / "df3_spark.png")
    generate_flash(exp_dir / "df3_flash.png")
    write_dfm_materials(exp_dir)
    for fn in ("df3_fireball_8x8.png", "df3_smoke_8x8.png", "df3_shockwave.png", "df3_spark.png", "df3_flash.png"):
        os.chmod(exp_dir / fn, 0o644)
    print("Done.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
