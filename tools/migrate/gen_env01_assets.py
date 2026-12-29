#!/usr/bin/env python3
"""
Generate ENV-01 shared atmosphere assets for Hazard Engine:
  - 6 cinematic 17x17x17 3D .cube LUTs in <data>/shared/luts/
  - 256x256 RGBA alpha-cutout grass tuft sprite in <data>/shared/texture/env/grass_tuft.png
Zero external dependencies (Python 3 stdlib only, GPLv2-only).
"""

import argparse
import math
import os
import struct
import zlib


def clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


def smoothstep(e0: float, e1: float, x: float) -> float:
    t = clamp01((x - e0) / (e1 - e0)) if e1 != e0 else (0.0 if x < e0 else 1.0)
    return t * t * (3.0 - 2.0 * t)


def apply_grade(r: float, g: float, b: float, spec: dict) -> tuple[float, float, float]:
    # S-curve contrast around mid-gray.
    contrast = spec["contrast"]
    r = clamp01((r - 0.5) * contrast + 0.5)
    g = clamp01((g - 0.5) * contrast + 0.5)
    b = clamp01((b - 0.5) * contrast + 0.5)

    # Saturation adjustment around Rec.709 luma.
    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
    sat = spec["sat"]
    r = luma + (r - luma) * sat
    g = luma + (g - luma) * sat
    b = luma + (b - luma) * sat

    # Split-toning: shadow lift/tint, midtone bias, highlight warmth/coolness.
    sh_w = (1.0 - smoothstep(0.05, 0.55, luma))
    hi_w = smoothstep(0.45, 0.95, luma)
    mid_w = clamp01(1.0 - sh_w - hi_w)

    sr, sg, sb = spec["shadow"]
    mr, mg, mb = spec["mid"]
    hr, hg, hb = spec["high"]

    r = clamp01(r + sr * sh_w + mr * mid_w + hr * hi_w)
    g = clamp01(g + sg * sh_w + mg * mid_w + hg * hi_w)
    b = clamp01(b + sb * sh_w + mb * mid_w + hb * hi_w)
    return r, g, b


LUT_PRESETS = {
    "starfleet_clean": {
        "title": "Starfleet Clean TNG",
        "contrast": 1.05,
        "sat": 1.04,
        "shadow": (-0.010, -0.004, 0.016),
        "mid": (0.000, 0.002, 0.004),
        "high": (0.012, 0.006, -0.006),
    },
    "borg_emerald": {
        "title": "Borg Collective Emerald",
        "contrast": 1.09,
        "sat": 0.96,
        "shadow": (-0.024, 0.032, -0.010),
        "mid": (-0.016, 0.022, -0.008),
        "high": (0.004, 0.018, 0.004),
    },
    "romulan_teal": {
        "title": "Romulan Cold Teal",
        "contrast": 1.07,
        "sat": 0.95,
        "shadow": (-0.022, 0.014, 0.022),
        "mid": (-0.012, 0.010, 0.014),
        "high": (0.002, 0.012, 0.010),
    },
    "klingon_amber": {
        "title": "Klingon Warm Amber",
        "contrast": 1.08,
        "sat": 1.06,
        "shadow": (0.018, -0.004, -0.020),
        "mid": (0.022, 0.006, -0.018),
        "high": (0.024, 0.010, -0.012),
    },
    "alien_desert": {
        "title": "Alien Sunlit Ruins",
        "contrast": 1.06,
        "sat": 1.08,
        "shadow": (-0.012, 0.000, 0.018),
        "mid": (0.012, 0.004, -0.008),
        "high": (0.026, 0.014, -0.010),
    },
    "deep_space_noir": {
        "title": "Deep Space High Contrast",
        "contrast": 1.11,
        "sat": 0.98,
        "shadow": (-0.018, -0.008, 0.024),
        "mid": (-0.006, 0.002, 0.012),
        "high": (0.010, 0.012, 0.016),
    },
}


def write_cube_lut(path: str, name: str, spec: dict, size: int = 17) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)
    lines = [
        f'TITLE "{spec["title"]}"',
        f"LUT_3D_SIZE {size}",
        "DOMAIN_MIN 0.0 0.0 0.0",
        "DOMAIN_MAX 1.0 1.0 1.0",
    ]
    inv = 1.0 / (size - 1)
    # Standard .cube order: red varies fastest, then green, then blue.
    for bi in range(size):
        b = bi * inv
        for gi in range(size):
            g = gi * inv
            for ri in range(size):
                r = ri * inv
                ro, go, bo = apply_grade(r, g, b, spec)
                lines.append(f"{ro:.6f} {go:.6f} {bo:.6f}")
    with open(path, "w", encoding="ascii", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def write_png_rgba(path: str, w: int, h: int, pixels: bytearray) -> None:
    os.makedirs(os.path.dirname(path), exist_ok=True)

    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    raw = bytearray()
    stride = w * 4
    for y in range(h):
        raw.append(0)  # filter type 0
        raw.extend(pixels[y * stride : (y + 1) * stride])

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", ihdr))
        f.write(chunk(b"IDAT", idat))
        f.write(chunk(b"IEND", b""))


def generate_grass_tuft_png(path: str, size: int = 256) -> None:
    # Procedural organic multi-blade grass tuft (clean alpha cutout, soft organic taper).
    blades = []
    for i in range(28):
        t = (i + 0.5) / 28.0
        base_x = 0.14 + t * 0.72 + math.sin(i * 4.17) * 0.03
        lean = (t - 0.5) * 0.34 + math.cos(i * 2.71) * 0.10
        height = 0.54 + 0.38 * (0.5 + 0.5 * math.sin(i * 3.31 + 0.7))
        width = 0.022 + 0.014 * (0.5 + 0.5 * math.cos(i * 5.13))
        tint = 0.85 + 0.30 * (0.5 + 0.5 * math.sin(i * 6.41))
        blades.append((base_x, lean, height, width, tint))

    pixels = bytearray(size * size * 4)
    for py in range(size):
        # v = 0 at bottom (root), 1 at top (tip)
        v = 1.0 - (py + 0.5) / size
        for px in range(size):
            u = (px + 0.5) / size
            best_a = 0.0
            best_rgb = (0.16, 0.28, 0.10)
            for base_x, lean, height, width, tint in blades:
                if v > height:
                    continue
                hv = v / height
                cx = base_x + lean * (hv * hv)
                half_w = width * (1.0 - 0.88 * (hv ** 1.15))
                if half_w <= 1e-4:
                    continue
                dx = abs(u - cx)
                if dx < half_w * 1.25:
                    cov = smoothstep(half_w * 1.25, half_w * 0.45, dx)
                    tip_fade = smoothstep(1.0, 0.90, hv)
                    a = cov * tip_fade
                    if a > best_a:
                        best_a = a
                        # Darker shaded root -> warm sunlit olive-green tip.
                        r = clamp01((0.12 + 0.24 * hv) * tint)
                        g = clamp01((0.20 + 0.34 * hv) * tint)
                        b = clamp01((0.08 + 0.12 * hv) * tint)
                        best_rgb = (r, g, b)

            idx = (py * size + px) * 4
            pixels[idx + 0] = int(round(best_rgb[0] * 255.0))
            pixels[idx + 1] = int(round(best_rgb[1] * 255.0))
            pixels[idx + 2] = int(round(best_rgb[2] * 255.0))
            pixels[idx + 3] = int(round(clamp01(best_a) * 255.0))

    write_png_rgba(path, size, size, pixels)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default="/home/ivan/eliteforce/data", help="Hazard Engine data dir")
    args = ap.parse_args()

    lut_dir = os.path.join(args.data, "shared", "luts")
    for name, spec in LUT_PRESETS.items():
        out_path = os.path.join(lut_dir, f"{name}.cube")
        write_cube_lut(out_path, name, spec)
    grass_path = os.path.join(args.data, "shared", "texture", "env", "grass_tuft.png")
    generate_grass_tuft_png(grass_path)
    print(f"gen_env01_assets: wrote {len(LUT_PRESETS)} LUTs to {lut_dir} and {grass_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
