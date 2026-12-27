#!/usr/bin/env python3
"""FACE-01: Quake 4 / HL2-grade facial upgrade, UV/texture de-mirroring,
24+ FACS MRPH synthesis, 3D eyeball gaze, eyelash cards, and layered hair cards.

Works across both EF2 (data/ef2/model/char/*.dfo) and EF1 (data/ef1/model/ef1_char/*.dfo):
  1. Generates double-sided alpha-cutout hair & eyelash card PBR materials
     under data/shared/texture/hair/.
  2. De-mirrors bilateral UV shells (mirY >= 35%) on BOTH heads and bodies
     with seam-safe midline vertex splits and organic left/right asymmetric
     albedo, normal, and ORM maps (eliminating the early-2000s butterfly mirror look).
  3. Subdivides Tier A EF2 hero heads (~500 -> ~1.5K-2K tris) via collar-pinned
     Loop subdivision with exact barycentric transfer of SKIN weights and all
     19 Ritual MRPH targets; adds subtle organic 3D facial micro-asymmetry.
  4. Synthesizes 9 additional FACS MRPH targets on every EF2 MRPH character:
     4 real 3D eyeball rotation + eyelid-follow morphs (MORPH_EYE_LOOK_L/R/U/D)
     + 5 expression morphs (MORPH_SMILE, MORPH_ANGRY, MORPH_SURPRISE,
     MORPH_PAIN, MORPH_JAW_WIDE).
  5. Generates curved upper-eyelash cards bound to eyelid SKIN + blink/gaze MRPH
     and layered color-matched asymmetric hair cards for non-bald/non-helmet actors.
  6. Upgrades EF1 humanoid cast (Janeway, Seven, Torres, Doctor, Neelix, Paris,
     Kim, Chakotay, crew) by grafting an upgraded 24+ FACS EF2 donor head +
     3D eyeballs/teeth + eyelashes + hair cards onto head_root and projecting
     each EF1 actor's de-mirrored likeness texture onto the donor UV layout.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import time
from typing import Any

import numpy as np
from PIL import Image, ImageFilter

REPO_ROOT = Path("/home/ivan/eliteforce/repo")
DATA_ROOT = Path("/home/ivan/eliteforce/data")
BUILD_DIR = Path("/home/ivan/eliteforcebuild")

sys.path.insert(0, str(REPO_ROOT / "tools/migrate"))
import ef_dfo_io as dio

# Tier A EF2 hero stems that receive full Loop head subdivision (~1.5K-2K tris)
EF2_TIER_A_TOKENS = (
    "munro", "picard", "tuvok", "telsia", "chell", "chang",
    "jurot", "korban", "barclay", "kleeya", "franklin",
    "krindo", "omag", "gonzales", "sydney", "dallas", "stemmons",
)

# Characters that must stay bald/helmeted (eyelashes yes, hair cards NO)
NO_HAIR_TOKENS = (
    "picard", "doctor", "evosuit", "borg", "helmet", "visor", "mask",
    "attrexian", "idryll", "drull", "exomorph", "stalker", "lurker",
    "chewer", "basher", "predator", "quad", "mutant", "bot", "droid",
    "probe", "turret", "species8472", "hirogen", "malon", "harvester",
    "reaver", "vohrsoth", "stasis", "spider", "parasite", "biohulk",
    "chaotica", "satan", "alien", "monster", "klingon", "chell",
    "korban", "omag", "vorik", "tuvok",
)

# EF1 humanoid models eligible for upgraded EF2 donor-head graft (female vs male)
EF1_FEMALE_CAST = {
    "janeway", "seven", "sevenblack", "sevenblue", "sevenbrown", "sevenhazard",
    "torres", "telsia", "jurot", "alexandria", "alexandria_lt", "alexascav",
    "inya", "salma", "arachnia",
    "bluef1", "bluef2", "bluef3", "goldf1", "goldf2", "goldf3",
    "redf1", "redf2", "redf3", "imperialfem", "imperialfemblue", "imperialfemred",
    "klingonfem", "klingonfem2", "klingonfem3",
}
EF1_MALE_CAST = {
    "doctor", "neelix", "paris", "kim", "chakotay", "foster", "fosternobadge",
    "tuvok", "tuvokhaz", "munro", "munro_lt", "munroscav", "chell", "chang",
    "biessman", "pelletier", "vorik", "boothby", "odell", "odellnobadge",
    "nelson", "oviedo", "jaworski", "csatlos", "dischler", "goodheart",
    "green", "kenn", "laird", "lang", "renner", "showers", "redshirt",
    "security", "proton", "paladin", "desperado", "buster", "kray", "kreege",
    "pasty", "bluem1", "bluem2", "bluem3", "bluem4", "bluem5", "bluem6",
    "bluem7", "bluem8", "goldm1", "goldm2", "goldm3", "goldm4", "goldm5",
    "goldm6", "goldm7", "goldm8", "redm1", "redm2", "redm3", "redm4",
    "redm5", "redm6", "redm7", "redm8",
}

HAIR_PALETTES = {
    "black":     (30, 27, 26),
    "darkbrown": (64, 46, 36),
    "brown":     (108, 76, 52),
    "auburn":    (138, 68, 42),
    "blonde":    (192, 152, 88),
    "gray":      (148, 146, 144),
}


def stable_seed(text: str) -> int:
    h = hashlib.sha256(text.encode("utf-8", errors="ignore")).digest()
    return struct.unpack("<I", h[:4])[0]


# ---------------------------------------------------------------------------
# MRPH binary chunk reader/writer (matches src/asset/dfo_df3.cpp)

def parse_mrph(dfo: dict[str, Any]) -> list[list[list[dict[str, Any]]]]:
    geosets = dfo["geosets"]
    empty = [[[] for _ in gs] for gs in geosets]
    raw = dfo.get("raw_chunks", {}).get(b"MRPH")
    if not raw:
        return empty
    r = dio._Reader(raw)
    ver = r.u32()
    if ver != 1:
        raise ValueError(f"Unsupported MRPH version {ver}")
    ng = r.u32()
    if ng != len(geosets):
        return empty
    out: list[list[list[dict[str, Any]]]] = []
    for g in range(ng):
        nm = r.u32()
        gm: list[list[dict[str, Any]]] = []
        for m in range(nm):
            nt = r.u32()
            targets: list[dict[str, Any]] = []
            for _ in range(nt):
                name = r.s()
                dw = r.f32()
                nd = r.u32()
                deltas: dict[int, tuple[float, float, float, float, float, float]] = {}
                for _ in range(nd):
                    vi = r.u32()
                    dpdn = r.f32_arr(6)
                    deltas[vi] = (dpdn[0], dpdn[1], dpdn[2], dpdn[3], dpdn[4], dpdn[5])
                targets.append({"name": name, "default_weight": dw, "deltas": deltas})
            gm.append(targets)
        out.append(gm)
    return out


def encode_mrph(mrph: list[list[list[dict[str, Any]]]], dfo: dict[str, Any]) -> bytes | None:
    any_target = any(targets for gs in mrph for targets in gs)
    if not any_target:
        return None
    w = dio._Writer()
    w.u32(1)
    w.u32(len(mrph))
    for g, gs in enumerate(mrph):
        w.u32(len(gs))
        for m, targets in enumerate(gs):
            nv = len(dfo["geosets"][g][m]["positions"]) // 3
            w.u32(len(targets))
            for t in targets:
                w.s(t["name"])
                w.f32(float(t.get("default_weight", 0.0)))
                valid = [
                    (vi, d) for vi, d in sorted(t["deltas"].items())
                    if 0 <= vi < nv and (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > 1e-10
                                         or d[3] * d[3] + d[4] * d[4] + d[5] * d[5] > 1e-10)
                ]
                w.u32(len(valid))
                for vi, d in valid:
                    w.u32(vi)
                    w.f32_arr([d[0], d[1], d[2], d[3], d[4], d[5]])
    return bytes(w.buf)


def upsert_morph_target(targets: list[dict[str, Any]], name: str, deltas: dict[int, tuple[float, float, float, float, float, float]]):
    if not deltas:
        return
    low = name.lower()
    for t in targets:
        if t["name"].lower() == low:
            t["deltas"] = deltas
            return
    targets.append({"name": name, "default_weight": 0.0, "deltas": deltas})


# ---------------------------------------------------------------------------
# Normal/ORM helpers (boomer-shooter crisp PBR matching ART-01)

def height_to_normal_png(height: np.ndarray, strength: float = 2.0) -> Image.Image:
    h = height.astype(np.float32)
    gx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * strength
    gy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * strength
    nx = -gx
    ny = -gy
    nz = np.ones_like(h)
    inv = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz + 1e-8)
    rgb = np.stack([
        np.clip((nx * inv * 0.5 + 0.5) * 255.0, 0, 255),
        np.clip((ny * inv * 0.5 + 0.5) * 255.0, 0, 255),
        np.clip((nz * inv * 0.5 + 0.5) * 255.0, 0, 255),
    ], axis=-1).astype(np.uint8)
    return Image.fromarray(rgb, mode="RGB")


def smooth_noise_2d(h: int, w: int, scale: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    gh = max(2, h // max(1, scale))
    gw = max(2, w // max(1, scale))
    grid = rng.uniform(-1.0, 1.0, size=(gh, gw)).astype(np.float32)
    im = Image.fromarray(((grid * 0.5 + 0.5) * 255.0).astype(np.uint8), mode="L")
    up = im.resize((w, h), resample=Image.BICUBIC)
    return (np.asarray(up, dtype=np.float32) / 255.0) * 2.0 - 1.0


def generate_shared_hair_assets(data_root: Path) -> list[Path]:
    """Generate double-sided alpha-cutout hair & eyelash card textures + .dfm."""
    out_dir = data_root / "shared/texture/hair"
    out_dir.mkdir(parents=True, exist_ok=True)
    generated_pngs: list[Path] = []

    # 1. Eyelash strips (dark & brown), 256x128: root along bottom (v=1), tips sweep up/out (v=0)
    for lname, base_rgb in (("eyelash_dark", (18, 15, 14)), ("eyelash_brown", (52, 36, 26))):
        W, H = 256, 128
        rgba = np.zeros((H, W, 4), dtype=np.uint8)
        # Pre-fill transparent RGB with base color to prevent dark bilinear halos under alphatest
        rgba[:, :, 0] = base_rgb[0]
        rgba[:, :, 1] = base_rgb[1]
        rgba[:, :, 2] = base_rgb[2]
        height = np.zeros((H, W), dtype=np.float32)
        rng = np.random.default_rng(stable_seed(lname))

        # Delicate thin lash root line along bottom 6-10%
        for x in range(W):
            u = x / float(W - 1)
            edge_fade = max(0.0, math.sin(u * math.pi)) ** 0.55
            base_h = int(H * (0.05 + 0.05 * edge_fade))
            for y in range(H - base_h, H):
                rgba[y, x, :3] = base_rgb
                rgba[y, x, 3] = int(225 * min(1.0, edge_fade * 1.4))
                height[y, x] = 0.6

        # 38 distinct gently curved lash strands, slightly longer toward outer corner (u -> 1)
        n_lashes = 38
        for li in range(n_lashes):
            u0 = (li + 0.5 + rng.uniform(-0.22, 0.22)) / n_lashes
            edge_env = math.sin(max(0.02, min(0.98, u0)) * math.pi) ** 0.45
            outer_boost = 0.72 + 0.40 * u0
            length_px = int(H * min(0.82, 0.52 * edge_env * outer_boost * rng.uniform(0.86, 1.12)))
            sweep_px = (u0 - 0.35) * 26.0 + rng.uniform(-5.0, 5.0)
            thick0 = rng.uniform(1.4, 2.3)
            for s in range(length_px):
                t = s / float(max(1, length_px - 1))
                cy = (H - 4) - s
                cx = u0 * (W - 1) + sweep_px * (t ** 1.45)
                rad = max(0.55, thick0 * (1.0 - 0.82 * (t ** 0.9)))
                alpha = int(np.clip((1.0 - 0.55 * (t ** 2.2)) * 255.0, 0, 255))
                x0 = max(0, int(cx - rad - 1))
                x1 = min(W - 1, int(cx + rad + 1))
                for xi in range(x0, x1 + 1):
                    d = abs(xi - cx)
                    if d <= rad:
                        cov = 1.0 - (d / (rad + 0.25)) ** 2
                        a_val = int(alpha * cov)
                        if a_val > rgba[cy, xi, 3]:
                            shade = 0.85 + 0.25 * t
                            rgba[cy, xi, 0] = int(min(255, base_rgb[0] * shade))
                            rgba[cy, xi, 1] = int(min(255, base_rgb[1] * shade))
                            rgba[cy, xi, 2] = int(min(255, base_rgb[2] * shade))
                            rgba[cy, xi, 3] = a_val
                            height[cy, xi] = max(height[cy, xi], 0.4 + 0.6 * cov)

        p_alb = out_dir / f"{lname}.png"
        p_nrm = out_dir / f"{lname}_n.png"
        p_orm = out_dir / f"{lname}_orm.png"
        Image.fromarray(rgba, mode="RGBA").save(p_alb)
        height_to_normal_png(height, strength=2.2).save(p_nrm)
        orm = np.zeros((H, W, 3), dtype=np.uint8)
        orm[:, :, 0] = 225  # AO
        orm[:, :, 1] = 115  # subtle lash sheen roughness ~0.45
        orm[:, :, 2] = 0    # dielectric
        Image.fromarray(orm, mode="RGB").save(p_orm)
        generated_pngs.extend([p_alb, p_nrm, p_orm])

        dfm = (
            "@version 2\n@kind dfm\n\nmaterial {\n"
            "  cull: none\n"
            "  alphatest: ge128\n"
            f"  albedo: texture/hair/{lname}\n"
            f"  normal: texture/hair/{lname}_n\n"
            f"  orm: texture/hair/{lname}_orm\n"
            "  roughness: 0.45\n"
            "  specular_reflectance: 0.05\n"
            "}\n"
        )
        (out_dir / f"{lname}.dfm").write_text(dfm, encoding="utf-8")

    # 2. Layered hair card sheets (256x256 RGBA): root at top (v=0), feathered lock tips at bottom (v=1)
    for hname, base_rgb in HAIR_PALETTES.items():
        W, H = 256, 256
        rgba = np.zeros((H, W, 4), dtype=np.uint8)
        # Alpha-bleed RGB fill so bilinear filtering around alphatest cutout never shows black fringes
        bleed = np.clip(np.array(base_rgb, dtype=np.float32) * 0.85, 0, 255).astype(np.uint8)
        rgba[:, :, 0] = bleed[0]
        rgba[:, :, 1] = bleed[1]
        rgba[:, :, 2] = bleed[2]
        height = np.zeros((H, W), dtype=np.float32)
        rough = np.full((H, W), 0.42, dtype=np.float32)
        rng = np.random.default_rng(stable_seed("hair_" + hname))

        # 82 overlapping fine tapered hair strands forming 4 organic feathered locks
        for si in range(82):
            lock_id = si % 4
            lock_cx = (lock_id + 0.5) / 4.0 + rng.uniform(-0.07, 0.07)
            u0 = float(np.clip(lock_cx + rng.uniform(-0.11, 0.11), 0.05, 0.95))
            len_frac = rng.uniform(0.56, 0.96)
            length_px = int(H * len_frac)
            bend = rng.uniform(-14.0, 14.0)
            freq = rng.uniform(1.0, 2.3)
            phase = rng.uniform(0.0, math.tau)
            thick0 = rng.uniform(2.0, 4.1)
            tone = rng.uniform(0.76, 1.24)
            col = np.array(base_rgb, dtype=np.float32) * tone

            for y in range(length_px):
                t = y / float(max(1, length_px - 1))
                cx = u0 * (W - 1) + bend * (t ** 1.3) + 3.2 * math.sin(t * freq * math.pi + phase)
                rad = max(0.8, thick0 * (1.0 - 0.72 * (t ** 1.25)))
                # Root darkening + subtle mid-length specular highlight sheen
                root_ao = 0.62 + 0.38 * min(1.0, t * 3.2)
                tip_fade = 1.0 - 0.75 * max(0.0, (t - 0.72) / 0.28) ** 1.6
                sheen = 1.0 + 0.14 * math.exp(-((t - 0.38) / 0.16) ** 2)
                x0 = max(0, int(cx - rad - 1))
                x1 = min(W - 1, int(cx + rad + 1))
                for xi in range(x0, x1 + 1):
                    d = abs(xi - cx)
                    if d <= rad:
                        prof = math.sqrt(max(0.0, 1.0 - (d / (rad + 0.2)) ** 2))
                        a_val = int(np.clip(tip_fade * (0.55 + 0.45 * prof) * 255.0, 0, 255))
                        if a_val >= rgba[y, xi, 3]:
                            c_px = np.clip(col * root_ao * sheen * (0.82 + 0.24 * prof), 0, 255)
                            rgba[y, xi, :3] = c_px.astype(np.uint8)
                            rgba[y, xi, 3] = a_val
                            height[y, xi] = 0.25 + 0.75 * prof
                            rough[y, xi] = 0.30 + 0.18 * (1.0 - prof)

        # Softly feathered root backing across top 14% so scalp attachment never shows a hard bar
        for y in range(int(H * 0.14)):
            t = y / float(H * 0.14)
            for x in range(int(W * 0.08), int(W * 0.92)):
                u_norm = (x - W * 0.08) / (W * 0.84)
                edge = max(0.0, math.sin(u_norm * math.pi)) ** 0.75
                jagged = 0.70 + 0.30 * math.sin(u_norm * 23.0 + 1.1)
                a_back = int(max(0.0, 1.0 - (t / jagged) ** 1.8) * edge * 205)
                if a_back > rgba[y, x, 3]:
                    rgba[y, x, :3] = np.clip(np.array(base_rgb) * 0.68, 0, 255).astype(np.uint8)
                    rgba[y, x, 3] = a_back
                    height[y, x] = max(height[y, x], 0.30)

        stem = f"hair_{hname}"
        p_alb = out_dir / f"{stem}.png"
        p_nrm = out_dir / f"{stem}_n.png"
        p_orm = out_dir / f"{stem}_orm.png"
        Image.fromarray(rgba, mode="RGBA").save(p_alb)
        height_to_normal_png(height, strength=3.0).save(p_nrm)
        orm = np.zeros((H, W, 3), dtype=np.uint8)
        orm[:, :, 0] = np.clip((0.68 + 0.32 * height) * 255.0, 0, 255).astype(np.uint8)
        orm[:, :, 1] = np.clip(rough * 255.0, 0, 255).astype(np.uint8)
        orm[:, :, 2] = 0
        Image.fromarray(orm, mode="RGB").save(p_orm)
        generated_pngs.extend([p_alb, p_nrm, p_orm])

        dfm = (
            "@version 2\n@kind dfm\n\nmaterial {\n"
            "  cull: none\n"
            "  alphatest: ge128\n"
            f"  albedo: texture/hair/{stem}\n"
            f"  normal: texture/hair/{stem}_n\n"
            f"  orm: texture/hair/{stem}_orm\n"
            "  roughness: 0.38\n"
            "  specular_reflectance: 0.06\n"
            "}\n"
        )
        (out_dir / f"{stem}.dfm").write_text(dfm, encoding="utf-8")

    return generated_pngs


# ---------------------------------------------------------------------------
# Material / texture path lookup + de-mirrored asymmetric texture synthesis

def resolve_material_texture(game: str, mat_name: str) -> tuple[Path | None, str]:
    """Return (png_path, canonical_rel_stem_in_game_data) for a DFO material name."""
    low = mat_name.replace("\\", "/").strip()
    if low.startswith("models/"):
        low = "model/" + low[7:]
    elif low.startswith("textures/"):
        low = "texture/" + low[9:]

    search_roots = [DATA_ROOT / game]
    if game == "ef1":
        search_roots.append(DATA_ROOT / "ef2")
    search_roots.append(DATA_ROOT / "shared")

    # 1. Direct PNG match
    for root in search_roots:
        p = root / (low + ".png")
        if p.is_file():
            return p, low

    # 2. Look inside <mat>.dfm for map: or albedo:
    for root in search_roots:
        dfm_p = root / (low + ".dfm")
        if dfm_p.is_file():
            txt = dfm_p.read_text(encoding="utf-8", errors="ignore")
            for line in txt.splitlines():
                ls = line.strip()
                if ls.lower().startswith(("albedo:", "map:")):
                    val = ls.split(":", 1)[1].strip().strip('"').split()[0]
                    val = val.replace("\\", "/")
                    for ext in (".tga", ".dds", ".png", ".jpg", ".ktx2"):
                        if val.lower().endswith(ext):
                            val = val[: -len(ext)]
                    if val.lower().startswith("models/"):
                        val = "model/" + val[7:]
                    elif val.lower().startswith("textures/"):
                        val = "texture/" + val[9:]
                    for r2 in search_roots:
                        p2 = r2 / (val + ".png")
                        if p2.is_file():
                            return p2, val
    return None, low


def build_demirrored_texture(
    src_png: Path,
    dst_root: Path,
    dst_stem: str,
    mode: str,  # "flip_left" ([flip|orig]), "flip_right" ([orig|flip]), "side_by_side" ([orig|orig])
    is_head: bool,
    seed_key: str,
    is_cull_none: bool = False,
) -> list[Path]:
    """Create unfolded asymmetric albedo + _n + _orm + .dfm without butterfly symmetry."""
    p_alb = dst_root / (dst_stem + ".png")
    p_nrm = dst_root / (dst_stem + "_n.png")
    p_orm = dst_root / (dst_stem + "_orm.png")
    p_dfm = dst_root / (dst_stem + ".dfm")
    p_alb.parent.mkdir(parents=True, exist_ok=True)

    im = Image.open(src_png)
    has_alpha = im.mode in ("RGBA", "LA")
    im = im.convert("RGBA" if has_alpha else "RGB")
    w, h = im.size

    # Keep within crisp boomer-shooter bounds (max 1024 wide for 512px body atlases)
    if w * 2 > 1024:
        im = im.resize((512, max(64, h)), resample=Image.LANCZOS)
        w, h = im.size

    arr = np.asarray(im, dtype=np.float32)
    flipped = arr[:, ::-1, :]

    if mode == "flip_left":
        out = np.concatenate([flipped, arr], axis=1)
    elif mode == "flip_right":
        out = np.concatenate([arr, flipped], axis=1)
    else:
        out = np.concatenate([arr, arr], axis=1)

    H2, W2 = out.shape[:2]
    seed = stable_seed(seed_key)

    # Smooth horizontal envelope that reaches 0 right along seam borders (0, W, 2W)
    # so adjacent island edges NEVER mismatch while interior left/right halves diverge organically.
    xs = np.linspace(0.0, 1.0, w, dtype=np.float32)
    env_half = np.maximum(0.0, np.sin(xs * math.pi)) ** 0.55  # 0 at 0 and w, 1 in middle
    env = np.concatenate([env_half, env_half])[None, :]  # [1, W2]
    ys = np.linspace(0.0, 1.0, H2, dtype=np.float32)
    env_v = (np.maximum(0.0, np.sin(ys * math.pi)) ** 0.35)[:, None]
    env2d = env * env_v

    # Distinct left-vs-right multi-scale organic variation
    n_low_L = smooth_noise_2d(H2, w, max(12, w // 6), seed + 11)
    n_low_R = smooth_noise_2d(H2, w, max(12, w // 6), seed + 97)
    n_mid_L = smooth_noise_2d(H2, w, max(5, w // 18), seed + 23)
    n_mid_R = smooth_noise_2d(H2, w, max(5, w // 18), seed + 131)
    n_fine_L = smooth_noise_2d(H2, w, 2, seed + 41)
    n_fine_R = smooth_noise_2d(H2, w, 2, seed + 173)

    n_low = np.concatenate([n_low_L, n_low_R], axis=1)
    n_mid = np.concatenate([n_mid_L, n_mid_R], axis=1)
    n_fine = np.concatenate([n_fine_L, n_fine_R], axis=1)

    # Mask out pitch-black unused atlas padding so we don't tint background pixels
    luma = (0.299 * out[:, :, 0] + 0.587 * out[:, :, 1] + 0.114 * out[:, :, 2]) / 255.0
    active = np.clip((luma - 0.03) / 0.08, 0.0, 1.0) * env2d

    if is_head:
        # Organic skin warmth / melanin / micro-pore asymmetry on left vs right side of face & hair
        warm = (n_low * 5.2 + n_mid * 3.0) * active
        cool = (n_low * 2.6 + n_mid * 1.8) * active
        grain = n_fine * 2.8 * active
        out[:, :, 0] = np.clip(out[:, :, 0] + warm + grain, 0, 255)
        out[:, :, 1] = np.clip(out[:, :, 1] + warm * 0.62 + grain * 0.85, 0, 255)
        out[:, :, 2] = np.clip(out[:, :, 2] + cool * 0.45 + grain * 0.70, 0, 255)

        # For half-face seam at x = w, gently soften 4px across the nose bridge so mirror crease vanishes
        if mode in ("flip_left", "flip_right") and w >= 32:
            strip = out[:, w - 4 : w + 4, :3].copy()
            blur_im = Image.fromarray(strip.astype(np.uint8), mode="RGB").filter(ImageFilter.GaussianBlur(radius=1.0))
            blur_arr = np.asarray(blur_im, dtype=np.float32)
            blend_w = np.array([0.12, 0.35, 0.65, 0.88, 0.88, 0.65, 0.35, 0.12], dtype=np.float32)[None, :, None]
            out[:, w - 4 : w + 4, :3] = strip * (1.0 - blend_w) + blur_arr * blend_w
    else:
        # Subtle asymmetric cloth fold / micro-wear / weave phase shift on uniforms & bodies
        fold = (n_low * 6.5 + n_mid * 4.0 + n_fine * 2.5) * active
        # Slight side-specific exposure lift/drop on right side vs left side (breaks identical shading)
        side_bias = np.concatenate([np.full((H2, w), -1.4, dtype=np.float32),
                                    np.full((H2, w), +1.4, dtype=np.float32)], axis=1) * active
        for c in range(3):
            out[:, :, c] = np.clip(out[:, :, c] + fold + side_bias, 0, 255)

    out_u8 = np.clip(out, 0, 255).astype(np.uint8)
    Image.fromarray(out_u8, mode="RGBA" if has_alpha else "RGB").save(p_alb)

    # Asymmetric PBR Normal & ORM maps (different micro-relief left vs right!)
    luma_final = (0.299 * out[:, :, 0] + 0.587 * out[:, :, 1] + 0.114 * out[:, :, 2]) / 255.0
    relief = luma_final + (n_mid * 0.06 + n_fine * 0.035) * active
    height_to_normal_png(relief, strength=1.8 if is_head else 2.4).save(p_nrm)

    ao = np.clip(0.78 + 0.22 * luma_final + n_low * 0.04 * active, 0.45, 1.0)
    if is_head:
        base_r = 0.54
        rough = np.clip(base_r + n_low * 0.07 * active + n_mid * 0.04 * active, 0.34, 0.78)
    else:
        base_r = 0.66
        rough = np.clip(base_r + n_low * 0.09 * active + n_mid * 0.05 * active, 0.38, 0.88)
    orm = np.zeros((H2, W2, 3), dtype=np.uint8)
    orm[:, :, 0] = (ao * 255.0).astype(np.uint8)
    orm[:, :, 1] = (rough * 255.0).astype(np.uint8)
    orm[:, :, 2] = 0
    Image.fromarray(orm, mode="RGB").save(p_orm)

    lines = [
        "@version 2",
        "@kind dfm",
        "",
        "material {",
    ]
    if is_cull_none:
        lines.append("  cull: none")
    lines.extend([
        f"  albedo: {dst_stem}",
        f"  normal: {dst_stem}_n",
        f"  orm: {dst_stem}_orm",
        f"  roughness: {0.54 if is_head else 0.66:.2f}",
        "  specular_reflectance: 0.04",
    ])
    if is_head:
        lines.append("  sss: skin")
    lines.append("}")
    p_dfm.write_text("\n".join(lines) + "\n", encoding="utf-8")

    return [p_alb, p_nrm, p_orm]


def upgrade_eyeball_face_pbr(game: str, mat_name: str) -> list[Path]:
    """Give EF2 *-face eyeball/teeth textures glossy corneal PBR roughness + normal."""
    src_png, stem = resolve_material_texture(game, mat_name)
    if not src_png:
        return []
    dst_root = DATA_ROOT / game
    p_orm = dst_root / (stem + "_orm.png")
    p_nrm = dst_root / (stem + "_n.png")
    p_dfm = dst_root / (stem + ".dfm")

    im = Image.open(src_png).convert("RGB")
    arr = np.asarray(im, dtype=np.float32) / 255.0
    H, W = arr.shape[:2]
    luma = 0.299 * arr[:, :, 0] + 0.587 * arr[:, :, 1] + 0.114 * arr[:, :, 2]

    # In EF2 *-face atlas, eyeballs sit at u in [0.52, 0.99], v in [0.14, 0.75] (glossy cornea!)
    orm = np.zeros((H, W, 3), dtype=np.uint8)
    orm[:, :, 0] = np.clip((0.75 + 0.25 * luma) * 255.0, 0, 255).astype(np.uint8)
    rough = np.full((H, W), 0.36, dtype=np.float32)  # wet teeth/mouth cavity
    x0, x1 = int(W * 0.50), W
    y0, y1 = int(H * 0.14), int(H * 0.76)
    rough[y0:y1, x0:x1] = 0.07  # crisp specular cornea highlight on 3D eyeballs!
    orm[:, :, 1] = np.clip(rough * 255.0, 0, 255).astype(np.uint8)
    orm[:, :, 2] = 0

    height_to_normal_png(luma, strength=1.2).save(p_nrm)
    Image.fromarray(orm, mode="RGB").save(p_orm)
    dfm = (
        "@version 2\n@kind dfm\n\nmaterial {\n"
        f"  albedo: {stem}\n"
        f"  normal: {stem}_n\n"
        f"  orm: {stem}_orm\n"
        "  roughness: 0.20\n"
        "  specular_reflectance: 0.06\n"
        "}\n"
    )
    p_dfm.write_text(dfm, encoding="utf-8")
    return [p_nrm, p_orm]


# ---------------------------------------------------------------------------
# Geometry operations on DFO meshes (seam-safe de-mirror, Loop subdiv, MRPH)

def compute_mirror_pct(me: dict[str, Any]) -> tuple[float, float, str]:
    pos = me["positions"]
    uv = me["uvs"]
    nv = len(pos) // 3
    if nv < 30:
        return 0.0, 0.0, "none"
    ys = pos[1::3]
    y_mid = 0.5 * (min(ys) + max(ys))
    # Only consider roughly centered meshes around Y=0
    if abs(y_mid) > 3.5 or (max(ys) - min(ys)) < 2.0:
        return 0.0, y_mid, "none"

    pos_uv = set((round(uv[i * 2], 2), round(uv[i * 2 + 1], 2)) for i in range(nv) if ys[i] > y_mid + 0.25)
    neg_uv = set((round(uv[i * 2], 2), round(uv[i * 2 + 1], 2)) for i in range(nv) if ys[i] < y_mid - 0.25)
    if not pos_uv or not neg_uv:
        return 0.0, y_mid, "none"
    pct = 100.0 * len(pos_uv & neg_uv) / min(len(pos_uv), len(neg_uv))

    # Determine seam U edge for half-face portrait strips
    mid_us = [uv[i * 2] for i in range(nv) if abs(ys[i] - y_mid) < 0.45]
    mode = "side_by_side"
    if mid_us:
        frac_zero = sum(1 for u in mid_us if u < 0.10) / len(mid_us)
        frac_one = sum(1 for u in mid_us if u > 0.90) / len(mid_us)
        if frac_zero >= 0.65:
            mode = "flip_left"
        elif frac_one >= 0.65:
            mode = "flip_right"
    return pct, y_mid, mode


def demirror_mesh_uvs(
    me: dict[str, Any],
    skin_me: dict[str, Any] | None,
    targets: list[dict[str, Any]],
    y_mid: float,
    mode: str,
) -> None:
    """Split midline vertices cleanly and unfold left/right UVs into [0, 0.5] and [0.5, 1.0]."""
    pos = me["positions"]
    norm = me["normals"]
    uvs = me["uvs"]
    b_int = bool(me.get("b_intensity"))
    inten = me.get("intensity", [])
    nv = len(pos) // 3
    if nv == 0:
        return

    wc = skin_me["weight_count"] if (skin_me and skin_me.get("weight_count", 0) > 0) else 0
    joints = list(skin_me["joints"]) if wc > 0 else []
    weights = list(skin_me["weights"]) if wc > 0 else []

    new_pos = list(pos)
    new_norm = list(norm)
    new_uvs = list(uvs)
    new_int = list(inten) if b_int else []

    # Track vertex side ownership: +1 = left (y >= y_mid), -1 = right (y < y_mid)
    vert_side: dict[int, int] = {}
    dup_map: dict[tuple[int, int], int] = {}  # (orig_v, side) -> new_v

    def get_side_vert(orig_v: int, side: int) -> int:
        cur = vert_side.get(orig_v)
        if cur is None:
            vert_side[orig_v] = side
            return orig_v
        if cur == side:
            return orig_v
        key = (orig_v, side)
        if key in dup_map:
            return dup_map[key]
        idx = len(new_pos) // 3
        new_pos.extend(pos[orig_v * 3 : orig_v * 3 + 3])
        new_norm.extend(norm[orig_v * 3 : orig_v * 3 + 3])
        new_uvs.extend(uvs[orig_v * 2 : orig_v * 2 + 2])
        if b_int:
            new_int.append(inten[orig_v])
        if wc > 0:
            joints.extend(joints[orig_v * wc : orig_v * wc + wc])
            weights.extend(weights[orig_v * wc : orig_v * wc + wc])
        for t in targets:
            if orig_v in t["deltas"]:
                t["deltas"][idx] = t["deltas"][orig_v]
        dup_map[key] = idx
        vert_side[idx] = side
        return idx

    for sf in me["surfaces"]:
        idx = sf["indices"]
        out_idx = list(idx)
        for ti in range(0, len(idx), 3):
            a, b, c = idx[ti], idx[ti + 1], idx[ti + 2]
            cy = (pos[a * 3 + 1] + pos[b * 3 + 1] + pos[c * 3 + 1]) / 3.0
            side = 1 if cy >= y_mid else -1
            out_idx[ti] = get_side_vert(a, side)
            out_idx[ti + 1] = get_side_vert(b, side)
            out_idx[ti + 2] = get_side_vert(c, side)
        sf["indices"] = out_idx

    total_v = len(new_pos) // 3
    for vi in range(total_v):
        side = vert_side.get(vi, 1 if new_pos[vi * 3 + 1] >= y_mid else -1)
        u = new_uvs[vi * 2]
        if mode == "flip_left":
            new_uvs[vi * 2] = (0.5 - 0.5 * u) if side > 0 else (0.5 + 0.5 * u)
        elif mode == "flip_right":
            new_uvs[vi * 2] = (0.5 * u) if side > 0 else (1.0 - 0.5 * u)
        else:
            new_uvs[vi * 2] = (0.5 * u) if side > 0 else (0.5 + 0.5 * u)

    me["positions"] = new_pos
    me["normals"] = new_norm
    me["uvs"] = new_uvs
    if b_int:
        me["intensity"] = new_int
    if wc > 0 and skin_me is not None:
        skin_me["joints"] = joints
        skin_me["weights"] = weights


def remap_onesided_mesh_uvs(me: dict[str, Any], y_mid: float, mode: str) -> None:
    """Remap a non-spanning mesh sharing a de-mirrored material onto its left or right UV half."""
    pos = me["positions"]
    uvs = list(me["uvs"])
    nv = len(pos) // 3
    if nv == 0:
        return
    mean_y = sum(pos[1::3]) / float(nv)
    side = 1 if mean_y >= y_mid else -1
    for vi in range(nv):
        u = uvs[vi * 2]
        if mode == "flip_left":
            uvs[vi * 2] = (0.5 - 0.5 * u) if side > 0 else (0.5 + 0.5 * u)
        elif mode == "flip_right":
            uvs[vi * 2] = (0.5 * u) if side > 0 else (1.0 - 0.5 * u)
        else:
            uvs[vi * 2] = (0.5 * u) if side > 0 else (0.5 + 0.5 * u)
    me["uvs"] = uvs


def recompute_weighted_normals(me: dict[str, Any]) -> None:
    pos = np.asarray(me["positions"], dtype=np.float32).reshape(-1, 3)
    nv = pos.shape[0]
    if nv == 0:
        return
    acc = np.zeros((nv, 3), dtype=np.float32)
    for sf in me["surfaces"]:
        idx = np.asarray(sf["indices"], dtype=np.int64).reshape(-1, 3)
        if idx.size == 0:
            continue
        p0 = pos[idx[:, 0]]
        p1 = pos[idx[:, 1]]
        p2 = pos[idx[:, 2]]
        fn = np.cross(p1 - p0, p2 - p0)  # magnitude = 2 * triangle area (face-area weighted!)
        np.add.at(acc, idx[:, 0], fn)
        np.add.at(acc, idx[:, 1], fn)
        np.add.at(acc, idx[:, 2], fn)
    lens = np.linalg.norm(acc, axis=1, keepdims=True)
    good = lens[:, 0] > 1e-8
    out_n = np.asarray(me["normals"], dtype=np.float32).reshape(-1, 3).copy()
    out_n[good] = acc[good] / lens[good]
    me["normals"] = out_n.reshape(-1).tolist()


def blend_skin_pair(
    joints: list[int], weights: list[float], wc: int, a: int, b: int
) -> tuple[list[int], list[float]]:
    acc: dict[int, float] = defaultdict(float)
    for vi in (a, b):
        for k in range(wc):
            w = weights[vi * wc + k]
            if w > 1e-6:
                acc[joints[vi * wc + k]] += 0.5 * w
    top = sorted(acc.items(), key=lambda kv: -kv[1])[:wc]
    tot = sum(w for _, w in top)
    if tot <= 1e-8:
        return joints[a * wc : a * wc + wc], weights[a * wc : a * wc + wc]
    out_j = [j for j, _ in top]
    out_w = [w / tot for _, w in top]
    while len(out_j) < wc:
        out_j.append(out_j[0])
        out_w.append(0.0)
    return out_j, out_w


def loop_subdivide_head(
    me: dict[str, Any],
    skin_me: dict[str, Any] | None,
    targets: list[dict[str, Any]],
) -> None:
    """Collar-pinned 1-level Loop subdivision with exact barycentric SKIN & MRPH transfer."""
    pos = me["positions"]
    norm = me["normals"]
    uvs = me["uvs"]
    b_int = bool(me.get("b_intensity"))
    inten = me.get("intensity", [])
    nv = len(pos) // 3
    if nv == 0:
        return

    wc = skin_me["weight_count"] if (skin_me and skin_me.get("weight_count", 0) > 0) else 0
    old_j = skin_me["joints"] if wc > 0 else []
    old_w = skin_me["weights"] if wc > 0 else []

    # Build topological adjacency by spatial position so UV seams stay welded smoothly
    pos_arr = np.asarray(pos, dtype=np.float64).reshape(nv, 3)
    min_z = float(pos_arr[:, 2].min())
    collar_pin_z = min_z + 1.25  # keep neck collar seam 100% pinned to body

    # Spatial key for detecting open boundary edges (neck seam / eye holes / mouth rim)
    def pkey(vi: int) -> tuple[int, int, int]:
        return (int(round(pos_arr[vi, 0] * 100.0)),
                int(round(pos_arr[vi, 1] * 100.0)),
                int(round(pos_arr[vi, 2] * 100.0)))

    pkeys = [pkey(i) for i in range(nv)]
    spatial_edge_opp: dict[tuple[tuple[int, int, int], tuple[int, int, int]], list[np.ndarray]] = defaultdict(list)
    spatial_nbrs: dict[tuple[int, int, int], set[tuple[int, int, int]]] = defaultdict(set)
    spatial_pos: dict[tuple[int, int, int], np.ndarray] = {}
    for i in range(nv):
        spatial_pos[pkeys[i]] = pos_arr[i]

    for sf in me["surfaces"]:
        idx = sf["indices"]
        for ti in range(0, len(idx), 3):
            tri = (idx[ti], idx[ti + 1], idx[ti + 2])
            for e0, e1, opp in ((tri[0], tri[1], tri[2]), (tri[1], tri[2], tri[0]), (tri[2], tri[0], tri[1])):
                k0, k1 = pkeys[e0], pkeys[e1]
                ek = (k0, k1) if k0 < k1 else (k1, k0)
                spatial_edge_opp[ek].append(pos_arr[opp])
                spatial_nbrs[k0].add(k1)
                spatial_nbrs[k1].add(k0)

    boundary_keys = set()
    for (k0, k1), opps in spatial_edge_opp.items():
        if len(opps) != 2:
            boundary_keys.add(k0)
            boundary_keys.add(k1)

    # 1. Smooth original interior vertices (Loop weights, conservative alpha=0.65 to keep likeness sharp)
    new_pos_arr = pos_arr.copy()
    for i in range(nv):
        pk = pkeys[i]
        if pk in boundary_keys or pos_arr[i, 2] <= collar_pin_z:
            continue
        nbrs = spatial_nbrs[pk]
        n = len(nbrs)
        if n < 3:
            continue
        beta = (3.0 / 16.0) if n == 3 else (3.0 / (8.0 * n))
        # Blend 60% Loop smooth + 40% original so likeness contours stay crisp
        beta *= 0.60
        nbr_sum = np.zeros(3, dtype=np.float64)
        for nk in nbrs:
            nbr_sum += spatial_pos[nk]
        new_pos_arr[i] = (1.0 - n * beta) * pos_arr[i] + beta * nbr_sum

    out_pos = new_pos_arr.astype(np.float32).reshape(-1).tolist()
    out_norm = list(norm)
    out_uvs = list(uvs)
    out_int = list(inten) if b_int else []
    out_j = list(old_j)
    out_w = list(old_w)

    edge_mid_cache: dict[tuple[int, int], int] = {}

    def get_midpoint(a: int, b: int) -> int:
        ek_idx = (a, b) if a < b else (b, a)
        if ek_idx in edge_mid_cache:
            return edge_mid_cache[ek_idx]
        mid_i = len(out_pos) // 3

        k0, k1 = pkeys[a], pkeys[b]
        ek_sp = (k0, k1) if k0 < k1 else (k1, k0)
        opps = spatial_edge_opp.get(ek_sp, [])
        if len(opps) == 2 and pos_arr[a, 2] > collar_pin_z and pos_arr[b, 2] > collar_pin_z:
            # Loop edge point (blended slightly conservatively to avoid shrinking eyelids/lips)
            p_loop = 0.375 * (pos_arr[a] + pos_arr[b]) + 0.125 * (opps[0] + opps[1])
            p_lin = 0.5 * (pos_arr[a] + pos_arr[b])
            mp = 0.65 * p_loop + 0.35 * p_lin
        else:
            mp = 0.5 * (pos_arr[a] + pos_arr[b])

        out_pos.extend([float(mp[0]), float(mp[1]), float(mp[2])])
        nx = 0.5 * (norm[a * 3] + norm[b * 3])
        ny = 0.5 * (norm[a * 3 + 1] + norm[b * 3 + 1])
        nz = 0.5 * (norm[a * 3 + 2] + norm[b * 3 + 2])
        nl = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
        out_norm.extend([nx / nl, ny / nl, nz / nl])
        out_uvs.extend([0.5 * (uvs[a * 2] + uvs[b * 2]), 0.5 * (uvs[a * 2 + 1] + uvs[b * 2 + 1])])
        if b_int:
            out_int.append(0.5 * (inten[a] + inten[b]))
        if wc > 0:
            mj, mw = blend_skin_pair(old_j, old_w, wc, a, b)
            out_j.extend(mj)
            out_w.extend(mw)

        # Exact barycentric 0.5/0.5 transfer of ALL MRPH deltas!
        for t in targets:
            da = t["deltas"].get(a)
            db = t["deltas"].get(b)
            if da is not None or db is not None:
                va = da if da is not None else (0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
                vb = db if db is not None else (0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
                t["deltas"][mid_i] = tuple(0.5 * (va[k] + vb[k]) for k in range(6))

        edge_mid_cache[ek_idx] = mid_i
        return mid_i

    for sf in me["surfaces"]:
        idx = sf["indices"]
        new_idx: list[int] = []
        for ti in range(0, len(idx), 3):
            a, b, c = idx[ti], idx[ti + 1], idx[ti + 2]
            ab = get_midpoint(a, b)
            bc = get_midpoint(b, c)
            ca = get_midpoint(c, a)
            new_idx.extend([a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca])
        sf["indices"] = new_idx

    me["positions"] = out_pos
    me["normals"] = out_norm
    me["uvs"] = out_uvs
    if b_int:
        me["intensity"] = out_int
    if wc > 0 and skin_me is not None:
        skin_me["joints"] = out_j
        skin_me["weights"] = out_w
    recompute_weighted_normals(me)


def apply_facial_micro_asymmetry(me: dict[str, Any], seed_key: str) -> None:
    """Apply subtle natural 2-4 mm human facial asymmetry (brow/cheek/lip) to break CAD mirroring."""
    pos = np.asarray(me["positions"], dtype=np.float32).reshape(-1, 3)
    if pos.shape[0] < 60:
        return
    zmin, zmax = float(pos[:, 2].min()), float(pos[:, 2].max())
    zh = max(1.0, zmax - zmin)
    ymid = 0.5 * (float(pos[:, 1].min()) + float(pos[:, 1].max()))
    rng = np.random.default_rng(stable_seed("asym_" + seed_key))
    brow_dz = float(rng.uniform(-0.11, 0.11))
    cheek_dy = float(rng.uniform(-0.08, 0.08))
    lip_dz = float(rng.uniform(-0.07, 0.07))

    # Pin collar seam (bottom 15%) completely
    for i in range(pos.shape[0]):
        zt = (pos[i, 2] - zmin) / zh
        if zt < 0.18:
            continue
        side = 1.0 if pos[i, 1] >= ymid else -1.0
        # Slight asymmetric brow lift on one side (zt ~ 0.62..0.78)
        w_brow = math.exp(-((zt - 0.68) / 0.10) ** 2)
        # Slight asymmetric cheek/jaw width (zt ~ 0.35..0.55)
        w_cheek = math.exp(-((zt - 0.45) / 0.12) ** 2)
        # Slight natural lip corner asymmetry (zt ~ 0.28..0.40)
        w_lip = math.exp(-((zt - 0.34) / 0.08) ** 2)
        if side > 0.0:
            pos[i, 2] += brow_dz * w_brow + lip_dz * w_lip
            pos[i, 1] += cheek_dy * w_cheek
    me["positions"] = pos.reshape(-1).tolist()
    recompute_weighted_normals(me)


def add_eyeball_look_morphs(
    face_me: dict[str, Any],
    face_targets: list[dict[str, Any]],
    head_me: dict[str, Any] | None,
    head_targets: list[dict[str, Any]] | None,
) -> bool:
    """Synthesize MORPH_EYE_LOOK_L/R/U/D by rotating the 3D eyeball components around sphere centers."""
    pos = np.asarray(face_me["positions"], dtype=np.float32).reshape(-1, 3)
    nrm = np.asarray(face_me["normals"], dtype=np.float32).reshape(-1, 3)
    uv = np.asarray(face_me["uvs"], dtype=np.float32).reshape(-1, 2)
    nv = pos.shape[0]
    if nv < 12:
        return False

    # Connected components of face_me
    adj = [set() for _ in range(nv)]
    for sf in face_me["surfaces"]:
        idx = sf["indices"]
        for i in range(0, len(idx), 3):
            a, b, c = idx[i], idx[i + 1], idx[i + 2]
            adj[a].update((b, c))
            adj[b].update((a, c))
            adj[c].update((a, b))

    seen = [False] * nv
    eyeballs: list[list[int]] = []
    zmax_all = float(pos[:, 2].max())
    for i in range(nv):
        if seen[i]:
            continue
        q = [i]
        seen[i] = True
        comp = []
        while q:
            u = q.pop()
            comp.append(u)
            for v in adj[u]:
                if not seen[v]:
                    seen[v] = True
                    q.append(v)
        cpos = pos[comp]
        cuv = uv[comp]
        # Eyeballs sit in upper portion of *-face and map to u > 0.48
        if len(comp) >= 8 and float(cpos[:, 2].mean()) > zmax_all - 2.6 and float(cuv[:, 0].mean()) > 0.48:
            eyeballs.append(comp)

    if not eyeballs:
        return False

    def rot_deltas(yaw_deg: float, pitch_deg: float) -> dict[int, tuple[float, float, float, float, float, float]]:
        yr = math.radians(yaw_deg)
        pr = math.radians(pitch_deg)
        cy, sy = math.cos(yr), math.sin(yr)
        cp, sp = math.cos(pr), math.sin(pr)
        out: dict[int, tuple[float, float, float, float, float, float]] = {}
        for comp in eyeballs:
            cpos = pos[comp]
            # Eyeball sphere center sits slightly behind the front cornea vertices along -X
            cx = float(cpos[:, 0].min()) - 0.15
            cy0 = 0.5 * (float(cpos[:, 1].min()) + float(cpos[:, 1].max()))
            cz0 = 0.5 * (float(cpos[:, 2].min()) + float(cpos[:, 2].max()))
            center = np.array([cx, cy0, cz0], dtype=np.float32)
            for vi in comp:
                rel = pos[vi] - center
                # Pitch around Y (positive pitch_deg = look UP: +X rotates toward +Z)
                px = rel[0] * cp - rel[2] * sp
                py = rel[1]
                pz = rel[0] * sp + rel[2] * cp
                # Yaw around Z (positive yaw_deg = look LEFT: +X rotates toward +Y)
                rx = px * cy - py * sy
                ry = px * sy + py * cy
                rz = pz
                dp = (center + np.array([rx, ry, rz], dtype=np.float32)) - pos[vi]

                nv0 = nrm[vi]
                npx = nv0[0] * cp - nv0[2] * sp
                npy = nv0[1]
                npz = nv0[0] * sp + nv0[2] * cp
                nrx = npx * cy - npy * sy
                nry = npx * sy + npy * cy
                nrz = npz
                dn = np.array([nrx, nry, nrz], dtype=np.float32) - nv0
                out[vi] = (float(dp[0]), float(dp[1]), float(dp[2]), float(dn[0]), float(dn[1]), float(dn[2]))
        return out

    # +Y is left in DF3 (+yaw turns gaze +X toward +Y = look left); +pitch tilts +X toward +Z = look up
    upsert_morph_target(face_targets, "MORPH_EYE_LOOK_L", rot_deltas(+21.0, 0.0))
    upsert_morph_target(face_targets, "MORPH_EYE_LOOK_R", rot_deltas(-21.0, 0.0))
    upsert_morph_target(face_targets, "MORPH_EYE_LOOK_U", rot_deltas(0.0, +14.0))
    upsert_morph_target(face_targets, "MORPH_EYE_LOOK_D", rot_deltas(0.0, -14.0))

    # Subtle upper-eyelid follow on head mesh when looking up/down
    if head_me is not None and head_targets is not None:
        by_name = {t["name"].lower(): t["deltas"] for t in head_targets}
        lid_l = by_name.get("morph_lid-lshut", {})
        lid_r = by_name.get("morph_lid-rshut", {})
        lid_all = dict(lid_l)
        lid_all.update(lid_r)
        if lid_all:
            up_d = {vi: tuple(-0.22 * d[k] for k in range(6)) for vi, d in lid_all.items()}
            dn_d = {vi: tuple(+0.30 * d[k] for k in range(6)) for vi, d in lid_all.items()}
            upsert_morph_target(head_targets, "MORPH_EYE_LOOK_U", up_d)
            upsert_morph_target(head_targets, "MORPH_EYE_LOOK_D", dn_d)
    return True


def synthesize_5_facs_morphs(targets: list[dict[str, Any]]) -> None:
    """Synthesize MORPH_SMILE, ANGRY, SURPRISE, PAIN, JAW_WIDE from existing Ritual anatomical masks."""
    if not targets:
        return
    by_name = {t["name"].lower(): t["deltas"] for t in targets}

    def combine(terms: list[tuple[str, float]]) -> dict[int, tuple[float, float, float, float, float, float]]:
        acc: dict[int, list[float]] = {}
        for nm, scale in terms:
            src = by_name.get(nm.lower())
            if not src or abs(scale) < 1e-5:
                continue
            for vi, d in src.items():
                cur = acc.get(vi)
                if cur is None:
                    acc[vi] = [d[k] * scale for k in range(6)]
                else:
                    for k in range(6):
                        cur[k] += d[k] * scale
        return {vi: tuple(v) for vi, v in acc.items() if (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) > 1e-9}

    # Smile: inverted frown (lifts mouth corners) + subtle wide E + gentle lower-lid Duchenne squint
    smile = combine([
        ("morph_frown", -1.15),
        ("morph_e", +0.28),
        ("morph_lid-lshut", +0.16),
        ("morph_lid-rshut", +0.16),
    ])
    # Angry: lowered brows + deepened frown + subtle sneer
    angry = combine([
        ("morph_brow-ldn", +0.95),
        ("morph_brow-rdn", +0.95),
        ("morph_frown", +0.65),
        ("morph_sneer-l", +0.35),
        ("morph_sneer-r", +0.35),
    ])
    # Surprise: lifted brows + wide eyes (inverted lid shut) + dropped jaw
    surprise = combine([
        ("morph_brows-up", +1.15),
        ("morph_lid-lshut", -0.26),
        ("morph_lid-rshut", -0.26),
        ("morph_o", +0.42),
    ])
    # Pain: tight wince (brows down + squinted eyes + pulled-back frown/E)
    pain = combine([
        ("morph_brow-ldn", +0.75),
        ("morph_brow-rdn", +0.75),
        ("morph_lid-lshut", +0.58),
        ("morph_lid-rshut", +0.58),
        ("morph_frown", +0.70),
        ("morph_e", +0.22),
    ])
    # Jaw wide: strong open vowel / shout
    jaw_wide = combine([
        ("morph_a-i", +0.85),
        ("morph_o", +0.45),
    ])

    upsert_morph_target(targets, "MORPH_SMILE", smile)
    upsert_morph_target(targets, "MORPH_ANGRY", angry)
    upsert_morph_target(targets, "MORPH_SURPRISE", surprise)
    upsert_morph_target(targets, "MORPH_PAIN", pain)
    upsert_morph_target(targets, "MORPH_JAW_WIDE", jaw_wide)


# ---------------------------------------------------------------------------
# Eyelash cards & layered hair cards builders (bound to SKIN + eyelid MRPH!)

def classify_hair_color(src_png: Path | None, stem: str) -> str | None:
    low = stem.lower()
    if any(tok in low for tok in NO_HAIR_TOKENS):
        return None
    # Explicit canon overrides for iconic Star Trek heroes
    if "janeway" in low or "telsia" in low:
        return "auburn"
    if "seven" in low or "paris" in low or "sydney" in low:
        return "blonde"
    if "barclay" in low or "boothby" in low or "franklin" in low:
        return "gray" if "boothby" in low else "brown"
    if "torres" in low or "munro" in low or "chang" in low or "kim" in low or "chakotay" in low:
        return "darkbrown"
    if "jurot" in low:
        return "black"

    if not src_png or not src_png.is_file():
        return "darkbrown"
    im = Image.open(src_png).convert("RGB")
    arr = np.asarray(im, dtype=np.float32)
    H, W = arr.shape[:2]
    # Sample left/top hair regions of EF2 head atlas (x < 0.35*W or y < 0.22*H)
    patch = np.concatenate([
        arr[: max(4, H // 4), :, :].reshape(-1, 3),
        arr[:, : max(4, W // 3), :].reshape(-1, 3),
    ], axis=0)
    luma = 0.299 * patch[:, 0] + 0.587 * patch[:, 1] + 0.114 * patch[:, 2]
    # Filter out black atlas background and bright white alpha fringes
    valid = patch[(luma > 14.0) & (luma < 235.0)]
    if valid.shape[0] < 20:
        return "darkbrown"

    med = np.median(valid, axis=0)
    r, g, b = float(med[0]), float(med[1]), float(med[2])
    med_luma = 0.299 * r + 0.587 * g + 0.114 * b

    # Detect golden/yellow blonde BEFORE skin fallback (blonde has strong G over B, NOT pinkish R-G)
    if med_luma >= 95.0 and r >= 130.0 and g >= 92.0 and (g - b) >= 24.0 and (r - g) < (g - b) * 1.15:
        return "blonde"

    # Only fall back to darker 30th percentile when pinkish peach skin dominates the sampled patch
    if r > 145.0 and g > 95.0 and b > 75.0 and (r - g) > (g - b) * 1.15:
        dark = valid[np.argsort(0.299 * valid[:, 0] + 0.587 * valid[:, 1] + 0.114 * valid[:, 2])[: max(10, len(valid) // 3)]]
        med = np.median(dark, axis=0)
        r, g, b = float(med[0]), float(med[1]), float(med[2])

    # Require genuine reddish/copper hue for auburn; otherwise match non-auburn palettes
    allow_auburn = (r > g * 1.48) and (r > b * 2.15)
    best_name, best_dist = "darkbrown", 1e9
    for pname, prgb in HAIR_PALETTES.items():
        if pname == "auburn" and not allow_auburn:
            continue
        d = (r - prgb[0]) ** 2 + (g - prgb[1]) ** 2 + (b - prgb[2]) ** 2
        if d < best_dist:
            best_dist = d
            best_name = pname
    return best_name


def ensure_material(dfo: dict[str, Any], mat_name: str) -> int:
    for i, m in enumerate(dfo["materials"]):
        if m.lower() == mat_name.lower():
            return i
    dfo["materials"].append(mat_name)
    return len(dfo["materials"]) - 1


def build_eyelash_cards(
    dfo: dict[str, Any],
    head_me: dict[str, Any],
    head_skin: dict[str, Any] | None,
    head_targets: list[dict[str, Any]],
    lash_mat_name: str,
) -> tuple[dict[str, Any], dict[str, Any], list[dict[str, Any]]] | None:
    """Build curved upper-eyelash cards directly on upper-eyelid rim + bind to blink MRPH."""
    by_name = {t["name"].lower(): t["deltas"] for t in head_targets}
    lid_l = by_name.get("morph_lid-lshut")
    lid_r = by_name.get("morph_lid-rshut")
    if not lid_l or not lid_r:
        return None

    pos = np.asarray(head_me["positions"], dtype=np.float32).reshape(-1, 3)
    wc = head_skin["weight_count"] if (head_skin and head_skin.get("weight_count", 0) > 0) else 0

    out_pos: list[float] = []
    out_nrm: list[float] = []
    out_uv: list[float] = []
    out_idx: list[int] = []
    out_j: list[int] = []
    out_w: list[float] = []
    morph_deltas_by_name: dict[str, dict[int, tuple[float, float, float, float, float, float]]] = defaultdict(dict)

    for is_left, lid_dict in ((True, lid_l), (False, lid_r)):
        # Upper eyelid vertices move predominantly DOWN (-dz) when closing lid
        upper_vs = [vi for vi, d in lid_dict.items() if vi < pos.shape[0] and d[2] < -0.04]
        if len(upper_vs) < 3:
            continue
        # Sort across eye width (from inner corner to outer corner)
        upper_vs.sort(key=lambda vi: pos[vi, 1] if is_left else -pos[vi, 1])

        # Select 5 well-spaced rim anchors along the highest-X (front-most) eyelid arc
        ys = np.array([pos[vi, 1] for vi in upper_vs], dtype=np.float32)
        y_lo, y_hi = float(ys.min()), float(ys.max())
        if abs(y_hi - y_lo) < 0.25:
            continue
        n_bins = 5
        anchors: list[int] = []
        for bi in range(n_bins):
            b0 = y_lo + (y_hi - y_lo) * (bi / n_bins)
            b1 = y_lo + (y_hi - y_lo) * ((bi + 1) / n_bins) + 1e-4
            cands = [vi for vi in upper_vs if b0 <= pos[vi, 1] <= b1]
            if not cands:
                # Pick nearest by Y
                mid_y = 0.5 * (b0 + b1)
                cands = [min(upper_vs, key=lambda vi: abs(pos[vi, 1] - mid_y))]
            # Front-most rim vertex (max X, lower edge of upper lid)
            best = max(cands, key=lambda vi: pos[vi, 0] - 0.15 * pos[vi, 2])
            anchors.append(best)

        # Build a 2-row curved delicate lash ribbon (base row -> mid row -> curled lash tip row)
        base_v0 = len(out_pos) // 3
        lash_len = 0.28
        for ai, src_vi in enumerate(anchors):
            u = ai / float(max(1, len(anchors) - 1))
            if not is_left:
                u = 1.0 - u
            p0 = pos[src_vi]
            # Subtle outward fan at outer eye corner
            fan_y = (0.10 if is_left else -0.10) * u
            p1 = p0 + np.array([lash_len * 0.55, fan_y * 0.4, +0.05], dtype=np.float32)
            p2 = p0 + np.array([lash_len * 0.95, fan_y, +0.16], dtype=np.float32)

            for ri, (pt, v_coord) in enumerate(((p0, 1.0), (p1, 0.5), (p2, 0.0))):
                vi_new = len(out_pos) // 3
                out_pos.extend([float(pt[0]), float(pt[1]), float(pt[2])])
                out_nrm.extend([0.55, fan_y, 0.82])
                out_uv.extend([u, v_coord])
                if wc > 0:
                    out_j.extend(head_skin["joints"][src_vi * wc : src_vi * wc + wc])
                    out_w.extend(head_skin["weights"][src_vi * wc : src_vi * wc + wc])
                # Bind EVERY relevant eyelid morph directly to this lash vertex!
                for t in head_targets:
                    if src_vi in t["deltas"]:
                        d = t["deltas"][src_vi]
                        # Eyelash tips rotate slightly downward when lid shuts
                        tip_rot_z = -0.18 * (ri / 2.0) if "lid-" in t["name"].lower() else 0.0
                        morph_deltas_by_name[t["name"]][vi_new] = (
                            d[0], d[1], d[2] + tip_rot_z, d[3], d[4], d[5]
                        )

        # Stitch ribbon quads (3 verts per anchor column)
        for ai in range(len(anchors) - 1):
            c0 = base_v0 + ai * 3
            c1 = base_v0 + (ai + 1) * 3
            for row in range(2):
                a, b = c0 + row, c1 + row
                c, d_i = c1 + row + 1, c0 + row + 1
                out_idx.extend([a, b, c, a, c, d_i])

    if not out_idx:
        return None

    mat_idx = ensure_material(dfo, lash_mat_name)
    lash_me = {
        "name": "eyelash_cards",
        "node": head_me["node"],
        "geometry_mode": head_me["geometry_mode"],
        "lighting_mode": head_me["lighting_mode"],
        "texture_mode": head_me["texture_mode"],
        "radius": head_me["radius"],
        "b_intensity": False,
        "positions": out_pos,
        "normals": out_nrm,
        "uvs": out_uv,
        "intensity": [],
        "surfaces": [{
            "material": mat_idx,
            "face_flags": 0,
            "geometry_mode": 4,
            "lighting_mode": 3,
            "texture_mode": 2,
            "extra_light": 0.0,
            "indices": out_idx,
        }],
    }
    recompute_weighted_normals(lash_me)
    lash_skin = {"weight_count": wc, "joints": out_j, "weights": out_w}
    lash_targets = [
        {"name": nm, "default_weight": 0.0, "deltas": deltas}
        for nm, deltas in morph_deltas_by_name.items()
    ]
    return lash_me, lash_skin, lash_targets


def build_hair_cards(
    dfo: dict[str, Any],
    head_me: dict[str, Any],
    head_skin: dict[str, Any] | None,
    hair_color: str,
    seed_key: str,
    is_female: bool,
) -> tuple[dict[str, Any], dict[str, Any], list[dict[str, Any]]] | None:
    """Build layered asymmetric alpha-cutout hair cards breaking up the scalp silhouette."""
    pos = np.asarray(head_me["positions"], dtype=np.float32).reshape(-1, 3)
    nrm = np.asarray(head_me["normals"], dtype=np.float32).reshape(-1, 3)
    if pos.shape[0] < 40:
        return None

    xmin, xmax = float(pos[:, 0].min()), float(pos[:, 0].max())
    ymin, ymax = float(pos[:, 1].min()), float(pos[:, 1].max())
    zmin, zmax = float(pos[:, 2].min()), float(pos[:, 2].max())
    cx = 0.5 * (xmin + xmax)
    cy = 0.5 * (ymin + ymax)
    cz = zmin + 0.58 * (zmax - zmin)
    rx = max(2.2, 0.5 * (xmax - xmin))
    ry = max(2.0, 0.5 * (ymax - ymin))
    rz = max(2.5, 0.44 * (zmax - zmin))

    # Find dominant head bone from the top-of-skull vertices
    top_vi = int(np.argmax(pos[:, 2]))
    wc = head_skin["weight_count"] if (head_skin and head_skin.get("weight_count", 0) > 0) else 0
    dom_j = head_skin["joints"][top_vi * wc : top_vi * wc + wc] if wc > 0 else []
    dom_w = head_skin["weights"][top_vi * wc : top_vi * wc + wc] if wc > 0 else []

    rng = np.random.default_rng(stable_seed("haircards_" + seed_key))
    part_side = 1.0 if rng.uniform() >= 0.5 else -1.0  # asymmetric side hair parting!
    center = np.array([cx, cy, cz], dtype=np.float32)
    head_rel = pos - center
    head_rad = np.linalg.norm(head_rel, axis=1)
    head_dir = head_rel / (head_rad[:, None] + 1e-8)

    out_pos: list[float] = []
    out_nrm: list[float] = []
    out_uv: list[float] = []
    out_idx: list[int] = []
    out_j: list[int] = []
    out_w: list[float] = []

    def project_to_skull_shell(pt: np.ndarray, offset: float) -> tuple[np.ndarray, np.ndarray]:
        """Hug the actual head mesh silhouette tightly so hair cards never stick out like flaps."""
        rel = pt - center
        rn = float(np.linalg.norm(rel))
        if rn < 1e-4:
            return pt, np.array([0.0, 0.0, 1.0], dtype=np.float32)
        ray = rel / rn
        dots = head_dir @ ray
        # Smooth radius average over top-4 closest directional skull vertices
        top_k = np.argpartition(dots, -4)[-4:]
        w_k = np.maximum(dots[top_k], 0.01) ** 4
        shell_r = float(np.sum(head_rad[top_k] * w_k) / np.sum(w_k))
        return center + ray * (shell_r + offset), ray

    def add_card(root_pt: np.ndarray, flow_dir: np.ndarray, side_dir: np.ndarray,
                 length: float, width: float, lift: float, tip_flare: float):
        base_v = len(out_pos) // 3
        fd = flow_dir / (np.linalg.norm(flow_dir) + 1e-8)
        sd = side_dir / (np.linalg.norm(side_dir) + 1e-8)

        n_segs = 3
        for si in range(n_segs + 1):
            t = si / float(n_segs)
            raw_mid = root_pt + fd * (length * t)
            # Soft crown arch (0.06 at root -> lift at mid -> gentle feathering at tip)
            shell_off = 0.06 + lift * math.sin(t * math.pi) + tip_flare * (t * t)
            mid, nd = project_to_skull_shell(raw_mid, shell_off)
            # Keep card tangent perpendicular to local skull outward normal
            sd_loc = sd - nd * float(np.dot(sd, nd))
            sl = float(np.linalg.norm(sd_loc))
            sd_loc = (sd_loc / sl) if sl > 1e-4 else sd
            w_cur = width * (1.0 - 0.34 * (t ** 1.35))
            for side_s, u_c in ((-0.5, 0.05), (+0.5, 0.95)):
                pt = mid + sd_loc * (w_cur * side_s)
                out_pos.extend([float(pt[0]), float(pt[1]), float(pt[2])])
                out_nrm.extend([float(nd[0]), float(nd[1]), float(nd[2])])
                out_uv.extend([u_c, t])
                if wc > 0:
                    out_j.extend(dom_j)
                    out_w.extend(dom_w)

        for si in range(n_segs):
            a = base_v + si * 2
            b = a + 1
            c = a + 3
            d_i = a + 2
            out_idx.extend([a, b, c, a, c, d_i])

    # Helper to sample an actual skull surface point near a target direction
    def skull_anchor(dir_vec: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        dv = dir_vec / (np.linalg.norm(dir_vec) + 1e-8)
        best = int(np.argmax(head_dir @ dv))
        return pos[best] + nrm[best] * 0.05, nrm[best]

    # 1. Asymmetric bangs / fringe cards hugging upper forehead & sweeping past temples
    n_bangs = 7 if is_female else 5
    for bi in range(n_bangs):
        ang = (bi / float(max(1, n_bangs - 1)) - 0.5) * 1.12 + part_side * 0.16
        dvec = np.array([math.cos(ang) * 0.72, math.sin(ang) * 0.65, 0.70], dtype=np.float32)
        anch, _ = skull_anchor(dvec)
        sweep = np.array([0.42, -part_side * 0.56 + rng.uniform(-0.14, 0.14), -0.66], dtype=np.float32)
        sdir = np.cross(sweep, np.array([1.0, 0.0, 0.3], dtype=np.float32))
        if np.linalg.norm(sdir) < 1e-4:
            sdir = np.array([0.0, 1.0, 0.0], dtype=np.float32)
        length = (1.55 if is_female else 1.05) * rng.uniform(0.88, 1.12)
        width = (1.15 if is_female else 0.90) * rng.uniform(0.88, 1.10)
        add_card(anch, sweep, sdir, length, width, lift=0.04, tip_flare=0.015)

    # 2. Crown, temple & nape layered strands hugging the skull contour
    n_crown = 16 if is_female else 10
    for ci in range(n_crown):
        az = (ci / float(n_crown)) * math.tau + rng.uniform(-0.10, 0.10)
        # Keep front face window wide open so cards never intrude near eyes/cheeks
        if abs(math.atan2(math.sin(az), math.cos(az))) < 0.95:
            continue
        el = rng.uniform(0.38, 0.84)
        dvec = np.array([math.cos(az) * math.cos(el), math.sin(az) * math.cos(el), math.sin(el)], dtype=np.float32)
        anch, _ = skull_anchor(dvec)
        flow = np.array([-0.24 * math.cos(az), rng.uniform(-0.14, 0.14) + part_side * 0.06, -0.94], dtype=np.float32)
        sdir = np.array([-math.sin(az), math.cos(az), 0.0], dtype=np.float32)
        length = (2.05 if is_female else 1.25) * rng.uniform(0.86, 1.14)
        width = (1.30 if is_female else 1.00) * rng.uniform(0.88, 1.12)
        add_card(anch, flow, sdir, length, width, lift=0.04, tip_flare=0.015)

    if not out_idx:
        return None

    mat_idx = ensure_material(dfo, f"texture/hair/hair_{hair_color}")
    hair_me = {
        "name": "hair_cards",
        "node": head_me["node"],
        "geometry_mode": head_me["geometry_mode"],
        "lighting_mode": head_me["lighting_mode"],
        "texture_mode": head_me["texture_mode"],
        "radius": head_me["radius"],
        "b_intensity": False,
        "positions": out_pos,
        "normals": out_nrm,
        "uvs": out_uv,
        "intensity": [],
        "surfaces": [{
            "material": mat_idx,
            "face_flags": 0,
            "geometry_mode": 4,
            "lighting_mode": 3,
            "texture_mode": 2,
            "extra_light": 0.0,
            "indices": out_idx,
        }],
    }
    recompute_weighted_normals(hair_me)
    hair_skin = {"weight_count": wc, "joints": out_j, "weights": out_w}
    return hair_me, hair_skin, []


# ---------------------------------------------------------------------------
# Mesh classification helpers

def is_head_material(mat: str) -> bool:
    ml = mat.lower()
    if any(k in ml for k in ("face", "eyes", "hair", "body", "legs", "torso", "hand", "gear", "badge", "pip")):
        return False
    return "head" in ml or "skull" in ml


def is_face_eyeball_material(mat: str) -> bool:
    ml = mat.lower()
    return ("char/face/" in ml or ml.endswith("-face") or "/face-" in ml) and "_dm" not in ml


def is_body_material(mat: str) -> bool:
    ml = mat.lower()
    return any(k in ml for k in ("body", "torso", "legs", "uniform", "armor", "suit", "top"))


def has_native_hair_material(dfo: dict[str, Any]) -> bool:
    for mat in dfo.get("materials", []):
        ml = mat.lower()
        if "texture/hair/" in ml:
            continue
        if any(k in ml for k in ("hair", "braid", "ponytail")):
            return True
    return False


EF1_LONG_HAIR_CARD_TOKENS = ("janeway", "seven", "torres", "telsia")


def should_use_hair_cards(dfo: dict[str, Any], stem: str, is_female: bool, is_ef1: bool) -> bool:
    # FIX-04: Never stack procedural hair_cards over native Ritual hairalpha meshes,
    # short-cropped male scalps, or tight female buns (where flat cards read as floating tufts).
    if has_native_hair_material(dfo):
        return False
    if not is_ef1 or not is_female:
        return False
    low = stem.lower()
    return any(tok in low for tok in EF1_LONG_HAIR_CARD_TOKENS)


def remove_mesh_by_name(
    dfo: dict[str, Any],
    mrph: list[list[list[dict[str, Any]]]],
    mesh_name: str,
) -> bool:
    if not dfo.get("geosets"):
        return False
    gs = dfo["geosets"][0]
    skin = dfo.get("skin")
    tang = dfo.get("tangents")
    removed = False
    for i in range(len(gs) - 1, -1, -1):
        if gs[i]["name"] == mesh_name:
            del gs[i]
            if skin is not None and skin.get("geosets") and i < len(skin["geosets"][0]):
                del skin["geosets"][0][i]
            if tang is not None and tang and i < len(tang[0]):
                del tang[0][i]
            if mrph and i < len(mrph[0]):
                del mrph[0][i]
            removed = True
    return removed


def append_or_replace_mesh(
    dfo: dict[str, Any],
    mrph: list[list[list[dict[str, Any]]]],
    new_me: dict[str, Any],
    new_skin: dict[str, Any],
    new_targets: list[dict[str, Any]],
) -> None:
    gs = dfo["geosets"][0]
    skin = dfo.get("skin")
    tang = dfo.get("tangents")

    # Replace in place if already present (idempotency!)
    for i, me in enumerate(gs):
        if me["name"] == new_me["name"]:
            gs[i] = new_me
            if skin is not None and skin["geosets"]:
                skin["geosets"][0][i] = new_skin
            if tang is not None and tang:
                tang[0][i] = dio.compute_mesh_tangents(new_me)
            mrph[0][i] = new_targets
            return

    # Stay safely under EF2's 32-surface visibility bitmask ceiling
    if len(gs) >= 30:
        return
    gs.append(new_me)
    if skin is not None and skin["geosets"]:
        skin["geosets"][0].append(new_skin)
    if tang is not None and tang:
        tang[0].append(dio.compute_mesh_tangents(new_me))
    mrph[0].append(new_targets)


# ---------------------------------------------------------------------------
# EF2 Character Upgrade (Tier A & Tier B)

def upgrade_ef2_character(
    dfo_path: Path,
    built_dm_cache: set[str],
    pngs_out: list[Path],
    stats: dict[str, int],
) -> None:
    dfo = dio.read_dfo(dfo_path)
    if not dfo["geosets"]:
        return
    stem = dfo_path.stem.lower()
    mrph = parse_mrph(dfo)
    has_mrph = any(targets for targets in mrph[0])
    gs = dfo["geosets"][0]
    skin_gs = dfo["skin"]["geosets"][0] if (dfo.get("skin") and dfo["skin"]["geosets"]) else None
    is_tier_a = any(tok in stem for tok in EF2_TIER_A_TOKENS)
    is_female = any(tok in stem for tok in ("female", "telsia", "jurot", "kleeya", "sydney", "fem"))
    changed = False

    head_idx = -1
    head_best_tris = -1
    face_idx = -1
    face_best_tris = -1
    head_src_png: Path | None = None

    # 1a. Pick largest-triangle head and face/eyeball meshes; group meshes by material index
    mat_meshes: dict[int, list[int]] = defaultdict(list)
    for mi, me in enumerate(gs):
        if me["name"] in ("eyelash_cards", "hair_cards") or not me["surfaces"]:
            continue
        mat_i = me["surfaces"][0]["material"]
        if mat_i < 0 or mat_i >= len(dfo["materials"]):
            continue
        mat_meshes[mat_i].append(mi)
        mlow = dfo["materials"][mat_i].lower()
        nt = sum(len(sf["indices"]) // 3 for sf in me["surfaces"])
        if is_head_material(mlow) and nt > head_best_tris:
            head_idx = mi
            head_best_tris = nt
        if is_face_eyeball_material(mlow) and nt > face_best_tris:
            face_idx = mi
            face_best_tris = nt
            if mlow not in built_dm_cache:
                built_dm_cache.add(mlow)
                pngs_out.extend(upgrade_eyeball_face_pbr("ef2", dfo["materials"][mat_i]))

    # 1b. De-mirror per material group so ALL meshes sharing a material remap UVs consistently!
    for mat_i, m_indices in mat_meshes.items():
        mat_name = dfo["materials"][mat_i]
        mlow = mat_name.lower()
        is_head = is_head_material(mlow)
        is_body = is_body_material(mlow)
        if not (is_head or is_body) or mlow.endswith("_dm"):
            continue
        src_png, canon_stem = resolve_material_texture("ef2", mat_name)
        if is_head and src_png and head_src_png is None:
            head_src_png = src_png
        if not src_png:
            continue

        # Check highest mirY among meshes using this material
        best_mir, best_ymid, best_mode = 0.0, 0.0, "side_by_side"
        for mi in m_indices:
            mir_pct, y_mid, mode = compute_mirror_pct(gs[mi])
            if mir_pct > best_mir:
                best_mir, best_ymid, best_mode = mir_pct, y_mid, mode

        if best_mir >= 35.0:
            dm_stem = canon_stem + "_dm"
            if dm_stem not in built_dm_cache:
                built_dm_cache.add(dm_stem)
                cull_none = "telsia-head" in mlow
                pngs_out.extend(build_demirrored_texture(
                    src_png, DATA_ROOT / "ef2", dm_stem, best_mode, is_head, canon_stem, is_cull_none=cull_none
                ))
            for mi in m_indices:
                me = gs[mi]
                ys = me["positions"][1::3]
                if ys and min(ys) < best_ymid - 0.3 and max(ys) > best_ymid + 0.3:
                    demirror_mesh_uvs(me, skin_gs[mi] if skin_gs else None, mrph[0][mi], best_ymid, best_mode)
                else:
                    remap_onesided_mesh_uvs(me, best_ymid, best_mode)
            dfo["materials"][mat_i] = dm_stem
            stats["demirrored_meshes"] += len(m_indices)
            changed = True
        elif is_head and not (DATA_ROOT / "ef2" / (canon_stem + ".dfm")).is_file():
            if canon_stem not in built_dm_cache:
                built_dm_cache.add(canon_stem)
                dfm = (
                    "@version 2\n@kind dfm\n\nmaterial {\n"
                    f"  albedo: {canon_stem}\n"
                    f"  normal: {canon_stem}_n\n"
                    f"  orm: {canon_stem}_orm\n"
                    "  roughness: 0.54\n"
                    "  specular_reflectance: 0.04\n"
                    "  sss: skin\n"
                    "}\n"
                )
                (DATA_ROOT / "ef2" / (canon_stem + ".dfm")).write_text(dfm, encoding="utf-8")

    # 2. Tier A head Loop subdivision (~500 -> ~1.6K-2.2K tris) + organic facial micro-asymmetry
    already_upgraded = any(m["name"] == "eyelash_cards" for m in gs)
    if head_idx >= 0:
        head_me = gs[head_idx]
        cur_tris = sum(len(sf["indices"]) // 3 for sf in head_me["surfaces"])
        if is_tier_a and has_mrph and 120 <= cur_tris < 1100:
            loop_subdivide_head(head_me, skin_gs[head_idx] if skin_gs else None, mrph[0][head_idx])
            stats["subdivided_heads"] += 1
            changed = True
        if has_mrph and cur_tris >= 120 and not already_upgraded:
            apply_facial_micro_asymmetry(head_me, stem)
            changed = True

    # 3. Synthesize 5 missing FACS emotions + 4 real 3D eyeball look morphs on ALL MRPH characters
    if has_mrph:
        if head_idx >= 0:
            synthesize_5_facs_morphs(mrph[0][head_idx])
            changed = True
        if face_idx >= 0:
            synthesize_5_facs_morphs(mrph[0][face_idx])
            if add_eyeball_look_morphs(
                gs[face_idx], mrph[0][face_idx],
                gs[head_idx] if head_idx >= 0 else None,
                mrph[0][head_idx] if head_idx >= 0 else None,
            ):
                stats["eyeball_look_models"] += 1
            changed = True

        # 4. Eyelash cards bound to blink/gaze MRPH + layered hair cards for non-bald actors
        if head_idx >= 0:
            if head_src_png is None:
                mi0 = gs[head_idx]["surfaces"][0]["material"]
                mname = dfo["materials"][mi0]
                base_mname = mname[:-3] if mname.lower().endswith("_dm") else mname
                head_src_png, _ = resolve_material_texture("ef2", base_mname)
            hcolor = classify_hair_color(head_src_png, stem)
            lash_mat = "texture/hair/eyelash_brown" if hcolor in ("blonde", "auburn") else "texture/hair/eyelash_dark"
            lash_res = build_eyelash_cards(
                dfo, gs[head_idx], skin_gs[head_idx] if skin_gs else None, mrph[0][head_idx], lash_mat
            )
            if lash_res is not None:
                append_or_replace_mesh(dfo, mrph, *lash_res)
                stats["eyelash_models"] += 1
                changed = True

            if hcolor is not None and should_use_hair_cards(dfo, stem, is_female, is_ef1=False):
                hair_res = build_hair_cards(
                    dfo, gs[head_idx], skin_gs[head_idx] if skin_gs else None, hcolor, stem, is_female
                )
                if hair_res is not None:
                    append_or_replace_mesh(dfo, mrph, *hair_res)
                    stats["haircard_models"] += 1
                    changed = True
            elif remove_mesh_by_name(dfo, mrph, "hair_cards"):
                changed = True

    if not changed:
        return

    # Recompute MikkTSpace tangents across all meshes and write MRPH + DFO cleanly
    if dfo.get("tangents") is not None:
        dfo["tangents"] = [[dio.compute_mesh_tangents(me) for me in gs_l] for gs_l in dfo["geosets"]]
    mrph_bytes = encode_mrph(mrph, dfo)
    if mrph_bytes is not None:
        dfo["raw_chunks"][b"MRPH"] = mrph_bytes
    dio.write_dfo(dfo_path, dfo)
    stats["ef2_upgraded"] += 1


# ---------------------------------------------------------------------------
# EF1 Humanoid Cast Donor Head Graft + Texture Re-projection + De-Mirror

def load_donor_head_package(donor_path: Path) -> dict[str, Any]:
    """Extract upgraded head + eyeball/teeth + eyelash meshes, MRPH, and bounding box from EF2 donor."""
    dfo = dio.read_dfo(donor_path)
    mrph = parse_mrph(dfo)
    gs = dfo["geosets"][0]

    head_i = face_i = lash_i = -1
    hb = fb = -1
    for i, me in enumerate(gs):
        if me["name"] == "eyelash_cards":
            lash_i = i
        elif me["surfaces"]:
            m = dfo["materials"][me["surfaces"][0]["material"]].lower()
            nt = sum(len(sf["indices"]) // 3 for sf in me["surfaces"])
            if is_head_material(m) and nt > hb:
                head_i, hb = i, nt
            elif is_face_eyeball_material(m) and nt > fb:
                face_i, fb = i, nt
    if head_i < 0 or face_i < 0:
        raise RuntimeError(f"Donor {donor_path} missing head/face meshes")

    hpos = np.asarray(gs[head_i]["positions"], dtype=np.float32).reshape(-1, 3)
    return {
        "dfo": dfo,
        "head_me": gs[head_i],
        "head_mrph": mrph[0][head_i],
        "face_me": gs[face_i],
        "face_mrph": mrph[0][face_i],
        "face_mat": dfo["materials"][gs[face_i]["surfaces"][0]["material"]],
        "lash_me": gs[lash_i] if lash_i >= 0 else None,
        "lash_mrph": mrph[0][lash_i] if lash_i >= 0 else None,
        "lash_mat": dfo["materials"][gs[lash_i]["surfaces"][0]["material"]] if lash_i >= 0 else "texture/hair/eyelash_dark",
        "bmin": hpos.min(axis=0),
        "bmax": hpos.max(axis=0),
    }


def _bilinear_sample(img_arr: np.ndarray, u: np.ndarray, v: np.ndarray) -> np.ndarray:
    h, w = img_arr.shape[:2]
    fx = np.clip(u % 1.0, 0.0, 1.0) * (w - 1)
    fy = np.clip(v % 1.0, 0.0, 1.0) * (h - 1)
    x0 = np.floor(fx).astype(np.int32)
    y0 = np.floor(fy).astype(np.int32)
    x1 = np.minimum(x0 + 1, w - 1)
    y1 = np.minimum(y0 + 1, h - 1)
    tx = (fx - x0)[:, None]
    ty = (fy - y0)[:, None]
    c00 = img_arr[y0, x0]
    c10 = img_arr[y0, x1]
    c01 = img_arr[y1, x0]
    c11 = img_arr[y1, x1]
    return (c00 * (1.0 - tx) + c10 * tx) * (1.0 - ty) + (c01 * (1.0 - tx) + c11 * tx) * ty


def _closest_points_on_triangles(
    pts: np.ndarray,  # [Q, 3]
    a: np.ndarray,    # [T, 3]
    b: np.ndarray,    # [T, 3]
    c: np.ndarray,    # [T, 3]
) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Vectorized closest-point barycentric projection of Q points onto T triangles (Ericson RTCD)."""
    ab = b - a  # [T, 3]
    ac = c - a  # [T, 3]
    d11 = np.sum(ab * ab, axis=1)[None, :]  # [1, T]
    d12 = np.sum(ab * ac, axis=1)[None, :]
    d22 = np.sum(ac * ac, axis=1)[None, :]
    denom = np.maximum(d11 * d22 - d12 * d12, 1e-10)

    ap = pts[:, None, :] - a[None, :, :]  # [Q, T, 3]
    v1 = np.sum(ap * ab[None, :, :], axis=2)  # [Q, T]
    v2 = np.sum(ap * ac[None, :, :], axis=2)

    vb = (d22 * v1 - d12 * v2) / denom
    vc = (d11 * v2 - d12 * v1) / denom
    # Clamp barycentrics to triangle simplex
    vb = np.clip(vb, 0.0, 1.0)
    vc = np.clip(vc, 0.0, 1.0)
    s = vb + vc
    over = s > 1.0
    vb = np.where(over, vb / np.maximum(s, 1e-8), vb)
    vc = np.where(over, vc / np.maximum(s, 1e-8), vc)
    va = 1.0 - vb - vc

    proj = va[:, :, None] * a[None, :, :] + vb[:, :, None] * b[None, :, :] + vc[:, :, None] * c[None, :, :]
    diff = pts[:, None, :] - proj
    d2 = np.sum(diff * diff, axis=2)
    best = np.argmin(d2, axis=1)
    q_idx = np.arange(pts.shape[0])
    return best, va[q_idx, best], vb[q_idx, best], vc[q_idx, best]


def project_ef1_head_texture(
    donor_head_me: dict[str, Any],
    donor_head_mrph: list[dict[str, Any]],
    donor_bmin: np.ndarray,
    donor_bmax: np.ndarray,
    ef1_head_meshes: list[tuple[dict[str, Any], Path | None]],
    ef1_bmin: np.ndarray,
    ef1_bmax: np.ndarray,
    dst_stem: str,
    seed_key: str,
) -> list[Path]:
    """Smooth exact barycentric projection of EF1 likeness textures onto 512x256 de-mirrored donor atlas."""
    W, H = 512, 256
    ef1_span = np.maximum(ef1_bmax - ef1_bmin, 1e-3)

    tri_a, tri_b, tri_c = [], [], []
    tri_uva, tri_uvb, tri_uvc = [], [], []
    tri_tex_id = []
    tri_is_face = []
    tex_arrays: list[np.ndarray] = []

    for me, tex_p in ef1_head_meshes:
        if not tex_p or not tex_p.is_file():
            continue
        arr = np.asarray(Image.open(tex_p).convert("RGB"), dtype=np.float32)
        tid = len(tex_arrays)
        tex_arrays.append(arr)
        pos = np.asarray(me["positions"], dtype=np.float32).reshape(-1, 3)
        uv = np.asarray(me["uvs"], dtype=np.float32).reshape(-1, 2)
        is_front_face = "face" in me["name"].lower()
        pn = (pos - ef1_bmin) / ef1_span
        for sf in me["surfaces"]:
            idx = sf["indices"]
            for ti in range(0, len(idx), 3):
                a, b, c = idx[ti], idx[ti + 1], idx[ti + 2]
                tri_a.append(pn[a])
                tri_b.append(pn[b])
                tri_c.append(pn[c])
                tri_uva.append(uv[a])
                tri_uvb.append(uv[b])
                tri_uvc.append(uv[c])
                tri_tex_id.append(tid)
                tri_is_face.append(1.0 if is_front_face else 0.0)

    if not tri_a:
        return []

    A = np.asarray(tri_a, dtype=np.float32)
    B = np.asarray(tri_b, dtype=np.float32)
    C = np.asarray(tri_c, dtype=np.float32)
    UVA = np.asarray(tri_uva, dtype=np.float32)
    UVB = np.asarray(tri_uvb, dtype=np.float32)
    UVC = np.asarray(tri_uvc, dtype=np.float32)
    TID = np.asarray(tri_tex_id, dtype=np.int32)

    dpos = np.asarray(donor_head_me["positions"], dtype=np.float32).reshape(-1, 3)
    duv = np.asarray(donor_head_me["uvs"], dtype=np.float32).reshape(-1, 2)
    dspan = np.maximum(donor_bmax - donor_bmin, 1e-3)
    dn = (dpos - donor_bmin) / dspan

    # Rasterize donor head triangles into 512x256 UV atlas (marking eyelid-rim triangles so
    # EF1's painted flat eye pixels never bleed onto our 3D blinking eyelids!).
    lid_verts: set[int] = set()
    for t in donor_head_mrph:
        if "lid-" in t["name"].lower():
            for vi, d in t["deltas"].items():
                if abs(d[2]) > 0.04:
                    lid_verts.add(vi)

    atlas_pos = np.zeros((H, W, 3), dtype=np.float32)
    atlas_mask = np.zeros((H, W), dtype=bool)
    atlas_lid = np.zeros((H, W), dtype=bool)
    for sf in donor_head_me["surfaces"]:
        idx = sf["indices"]
        for ti in range(0, len(idx), 3):
            a, b, c = idx[ti], idx[ti + 1], idx[ti + 2]
            is_lid_tri = (a in lid_verts) or (b in lid_verts) or (c in lid_verts)
            ua, va = duv[a, 0] * (W - 1), duv[a, 1] * (H - 1)
            ub, vb = duv[b, 0] * (W - 1), duv[b, 1] * (H - 1)
            uc, vc = duv[c, 0] * (W - 1), duv[c, 1] * (H - 1)
            x0 = max(0, int(math.floor(min(ua, ub, uc))))
            x1 = min(W - 1, int(math.ceil(max(ua, ub, uc))))
            y0 = max(0, int(math.floor(min(va, vb, vc))))
            y1 = min(H - 1, int(math.ceil(max(va, vb, vc))))
            denom = (vb - vc) * (ua - uc) + (uc - ub) * (va - vc)
            if abs(denom) < 1e-6:
                continue
            inv_d = 1.0 / denom
            xs_g = np.arange(x0, x1 + 1, dtype=np.float32)[None, :]
            ys_g = np.arange(y0, y1 + 1, dtype=np.float32)[:, None]
            l1 = ((vb - vc) * (xs_g - uc) + (uc - ub) * (ys_g - vc)) * inv_d
            l2 = ((vc - va) * (xs_g - uc) + (ua - uc) * (ys_g - vc)) * inv_d
            l3 = 1.0 - l1 - l2
            inside = (l1 >= -0.02) & (l2 >= -0.02) & (l3 >= -0.02)
            if not np.any(inside):
                continue
            p_interp = (
                l1[:, :, None] * dn[a][None, None, :]
                + l2[:, :, None] * dn[b][None, None, :]
                + l3[:, :, None] * dn[c][None, None, :]
            )
            sub_mask = atlas_mask[y0 : y1 + 1, x0 : x1 + 1]
            sub_pos = atlas_pos[y0 : y1 + 1, x0 : x1 + 1]
            sub_pos[inside] = p_interp[inside]
            sub_mask[inside] = True
            if is_lid_tri:
                atlas_lid[y0 : y1 + 1, x0 : x1 + 1][inside] = True

    yy, xx = np.where(atlas_mask)
    qpts = atlas_pos[yy, xx]
    out_rgb = np.zeros((H, W, 3), dtype=np.float32)

    # Background fill = median color of front face texture (or first texture)
    bg_tex = tex_arrays[-1]
    out_rgb[:, :] = np.median(bg_tex.reshape(-1, 3), axis=0)

    # Exact closest-point-on-triangle barycentric UV interpolation + bilinear texture sampling!
    chunk = 1024
    for s0 in range(0, qpts.shape[0], chunk):
        q = qpts[s0 : s0 + chunk]
        best_t, wa, wb, wc_ = _closest_points_on_triangles(q, A, B, C)
        uv_q = wa[:, None] * UVA[best_t] + wb[:, None] * UVB[best_t] + wc_[:, None] * UVC[best_t]
        tids = TID[best_t]
        cols = np.zeros((q.shape[0], 3), dtype=np.float32)
        for tid in range(len(tex_arrays)):
            sel = tids == tid
            if np.any(sel):
                cols[sel] = _bilinear_sample(tex_arrays[tid], uv_q[sel, 0], uv_q[sel, 1])
        out_rgb[yy[s0 : s0 + chunk], xx[s0 : s0 + chunk]] = cols

    # Replace painted flat eye sclera/iris pixels on 3D blinking eyelids with exact surrounding cheek/brow skin
    if np.any(atlas_lid):
        lid_im = Image.fromarray((atlas_lid.astype(np.uint8) * 255), mode="L")
        dilated = np.asarray(lid_im.filter(ImageFilter.MaxFilter(15)), dtype=np.uint8) > 127
        ring = dilated & (~atlas_lid) & atlas_mask
        if np.any(ring):
            skin_ref = np.median(out_rgb[ring], axis=0) * 0.94
        else:
            skin_ref = np.median(out_rgb[atlas_mask], axis=0) * 0.94
        lid_soft = np.asarray(lid_im.filter(ImageFilter.GaussianBlur(radius=2.0)), dtype=np.float32) / 255.0
        lid_w = (lid_soft * 0.85)[:, :, None]
        out_rgb = out_rgb * (1.0 - lid_w) + skin_ref[None, None, :] * lid_w

    # Organic left/right skin micro-asymmetry so projected EF1 head is completely un-mirrored
    seed = stable_seed("ef1proj_" + seed_key)
    n_low = smooth_noise_2d(H, W, 24, seed + 5)
    n_mid = smooth_noise_2d(H, W, 8, seed + 17)
    n_fine = smooth_noise_2d(H, W, 2, seed + 37)
    m_f = atlas_mask.astype(np.float32)
    out_rgb[:, :, 0] = np.clip(out_rgb[:, :, 0] + (n_low * 4.5 + n_mid * 2.5 + n_fine * 2.2) * m_f, 0, 255)
    out_rgb[:, :, 1] = np.clip(out_rgb[:, :, 1] + (n_low * 2.8 + n_mid * 1.7 + n_fine * 1.8) * m_f, 0, 255)
    out_rgb[:, :, 2] = np.clip(out_rgb[:, :, 2] + (n_low * 2.0 + n_mid * 1.2 + n_fine * 1.4) * m_f, 0, 255)

    dst_root = DATA_ROOT / "ef1"
    p_alb = dst_root / (dst_stem + ".png")
    p_nrm = dst_root / (dst_stem + "_n.png")
    p_orm = dst_root / (dst_stem + "_orm.png")
    p_dfm = dst_root / (dst_stem + ".dfm")
    p_alb.parent.mkdir(parents=True, exist_ok=True)

    Image.fromarray(out_rgb.astype(np.uint8), mode="RGB").save(p_alb)
    luma = (0.299 * out_rgb[:, :, 0] + 0.587 * out_rgb[:, :, 1] + 0.114 * out_rgb[:, :, 2]) / 255.0
    height_to_normal_png(luma + n_mid * 0.05 + n_fine * 0.03, strength=1.9).save(p_nrm)
    orm = np.zeros((H, W, 3), dtype=np.uint8)
    orm[:, :, 0] = np.clip((0.78 + 0.22 * luma) * 255.0, 0, 255).astype(np.uint8)
    orm[:, :, 1] = np.clip((0.54 + n_low * 0.06) * 255.0, 0, 255).astype(np.uint8)
    orm[:, :, 2] = 0
    Image.fromarray(orm, mode="RGB").save(p_orm)
    dfm = (
        "@version 2\n@kind dfm\n\nmaterial {\n"
        f"  albedo: {dst_stem}\n"
        f"  normal: {dst_stem}_n\n"
        f"  orm: {dst_stem}_orm\n"
        "  roughness: 0.54\n"
        "  specular_reflectance: 0.04\n"
        "  sss: skin\n"
        "}\n"
    )
    p_dfm.write_text(dfm, encoding="utf-8")
    return [p_alb, p_nrm, p_orm]


def upgrade_ef1_character(
    dfo_path: Path,
    female_donor: dict[str, Any],
    male_donor: dict[str, Any],
    built_dm_cache: set[str],
    pngs_out: list[Path],
    stats: dict[str, int],
) -> None:
    dfo = dio.read_dfo(dfo_path)
    if not dfo["geosets"]:
        return
    stem = dfo_path.stem.lower()
    gs = dfo["geosets"][0]
    skin_gs = dfo["skin"]["geosets"][0] if (dfo.get("skin") and dfo["skin"]["geosets"]) else None
    mrph = parse_mrph(dfo)
    changed = False

    # 1. De-mirror EF1 body meshes per material group (so u_torso + u_larm + u_rarm stay UV-consistent!)
    ef1_mat_meshes: dict[int, list[int]] = defaultdict(list)
    for mi, me in enumerate(gs):
        if not me["surfaces"] or me["name"] in ("eyelash_cards", "hair_cards"):
            continue
        ml = me["name"].lower()
        mat_i = me["surfaces"][0]["material"]
        if mat_i < 0 or mat_i >= len(dfo["materials"]):
            continue
        if ml.startswith(("l_", "u_")) or is_body_material(dfo["materials"][mat_i]):
            ef1_mat_meshes[mat_i].append(mi)

    for mat_i, m_indices in ef1_mat_meshes.items():
        mat_name = dfo["materials"][mat_i]
        if mat_name.lower().endswith("_dm"):
            continue
        src_png, canon_stem = resolve_material_texture("ef1", mat_name)
        if not src_png:
            continue
        best_mir, best_ymid, best_mode = 0.0, 0.0, "side_by_side"
        for mi in m_indices:
            mir_pct, y_mid, mode = compute_mirror_pct(gs[mi])
            if mir_pct > best_mir:
                best_mir, best_ymid, best_mode = mir_pct, y_mid, mode
        if best_mir >= 35.0:
            dm_stem = canon_stem + "_dm"
            if dm_stem not in built_dm_cache:
                built_dm_cache.add(dm_stem)
                pngs_out.extend(build_demirrored_texture(
                    src_png, DATA_ROOT / "ef1", dm_stem, best_mode, False, canon_stem
                ))
            for mi in m_indices:
                me = gs[mi]
                ys = me["positions"][1::3]
                if ys and min(ys) < best_ymid - 0.3 and max(ys) > best_ymid + 0.3:
                    demirror_mesh_uvs(me, skin_gs[mi] if skin_gs else None, mrph[0][mi], best_ymid, best_mode)
                else:
                    remap_onesided_mesh_uvs(me, best_ymid, best_mode)
            dfo["materials"][mat_i] = dm_stem
            stats["demirrored_meshes"] += len(m_indices)
            changed = True

    # 2. For EF1 humanoid cast (Janeway, Seven, Torres, Doctor, Neelix, Paris, Kim, crew),
    #    graft upgraded 24+ FACS donor head + 3D eyeballs/teeth + eyelashes + hair cards!
    is_fem = stem in EF1_FEMALE_CAST
    is_male = stem in EF1_MALE_CAST
    if (is_fem or is_male) and not any(m["name"] == "face01_eyeballs" for m in gs):
        donor = female_donor if is_fem else male_donor
        # Locate EF1's native head + face meshes (preserve h_borgeye, h_borgear, h_pip!)
        ef1_head_indices: list[int] = []
        ef1_head_meshes: list[tuple[dict[str, Any], Path | None]] = []
        head_bone_j: list[int] = []
        head_bone_w: list[float] = []
        wc = 0
        head_node = 0
        primary_face_png: Path | None = None

        for mi, me in enumerate(gs):
            ml = me["name"].lower()
            if not ml.startswith("h_"):
                continue
            if any(keep in ml for keep in ("borg", "pip", "ear", "visor", "hat", "helmet", "implant", "glasses")):
                continue
            if len(me["positions"]) // 3 < 16:
                continue
            ef1_head_indices.append(mi)
            mat_name = dfo["materials"][me["surfaces"][0]["material"]] if me["surfaces"] else ""
            src_p, _ = resolve_material_texture("ef1", mat_name)
            ef1_head_meshes.append((me, src_p))
            if "face" in ml and src_p:
                primary_face_png = src_p
            if skin_gs and skin_gs[mi].get("weight_count", 0) > 0 and wc == 0:
                wc = skin_gs[mi]["weight_count"]
                head_bone_j = skin_gs[mi]["joints"][:wc]
                head_bone_w = skin_gs[mi]["weights"][:wc]
                head_node = me["node"]

        if ef1_head_indices:
            all_hpos = np.concatenate(
                [np.asarray(gs[i]["positions"], dtype=np.float32).reshape(-1, 3) for i in ef1_head_indices],
                axis=0,
            )
            ef1_bmin = all_hpos.min(axis=0)
            ef1_bmax = all_hpos.max(axis=0)
            ef1_center = 0.5 * (ef1_bmin + ef1_bmax)
            ef1_span = np.maximum(ef1_bmax - ef1_bmin, 1.0)

            d_center = 0.5 * (donor["bmin"] + donor["bmax"])
            d_span = np.maximum(donor["bmax"] - donor["bmin"], 1.0)
            # Uniform scale matching EF1 head height so proportions stay natural
            scale = float(ef1_span[2] / d_span[2]) * 1.02

            def xform_mesh(src_me: dict[str, Any], src_mrph: list[dict[str, Any]],
                           new_name: str, mat_idx: int) -> tuple[dict[str, Any], dict[str, Any], list[dict[str, Any]]]:
                sp = np.asarray(src_me["positions"], dtype=np.float32).reshape(-1, 3)
                tp = (sp - d_center) * scale + ef1_center
                nv = tp.shape[0]
                me_copy = {
                    "name": new_name,
                    "node": head_node,
                    "geometry_mode": src_me["geometry_mode"],
                    "lighting_mode": src_me["lighting_mode"],
                    "texture_mode": src_me["texture_mode"],
                    "radius": float(np.linalg.norm(tp, axis=1).max()) if nv else 1.0,
                    "b_intensity": False,
                    "positions": tp.reshape(-1).tolist(),
                    "normals": list(src_me["normals"]),
                    "uvs": list(src_me["uvs"]),
                    "intensity": [],
                    "surfaces": [{
                        "material": mat_idx,
                        "face_flags": sf["face_flags"],
                        "geometry_mode": sf["geometry_mode"],
                        "lighting_mode": sf["lighting_mode"],
                        "texture_mode": sf["texture_mode"],
                        "extra_light": sf["extra_light"],
                        "indices": list(sf["indices"]),
                    } for sf in src_me["surfaces"]],
                }
                sk = {
                    "weight_count": wc,
                    "joints": head_bone_j * nv if wc > 0 else [],
                    "weights": head_bone_w * nv if wc > 0 else [],
                }
                t_copy = []
                for t in src_mrph:
                    scaled_d = {
                        vi: (d[0] * scale, d[1] * scale, d[2] * scale, d[3], d[4], d[5])
                        for vi, d in t["deltas"].items()
                    }
                    t_copy.append({"name": t["name"], "default_weight": t["default_weight"], "deltas": scaled_d})
                return me_copy, sk, t_copy

            # Project EF1 actor's likeness onto donor head UV atlas
            proj_stem = f"model/ef1_char/faces/{stem}_head_dm"
            pngs_out.extend(project_ef1_head_texture(
                donor["head_me"], donor["head_mrph"], donor["bmin"], donor["bmax"],
                ef1_head_meshes, ef1_bmin, ef1_bmax,
                proj_stem, stem,
            ))

            head_mat_idx = ensure_material(dfo, proj_stem)
            face_mat_idx = ensure_material(dfo, donor["face_mat"])

            # Replace primary EF1 head slot with upgraded 24+ FACS donor head
            primary_slot = ef1_head_indices[0]
            new_h_me, new_h_sk, new_h_mrph = xform_mesh(
                donor["head_me"], donor["head_mrph"], gs[primary_slot]["name"], head_mat_idx
            )
            apply_facial_micro_asymmetry(new_h_me, "ef1_" + stem)
            gs[primary_slot] = new_h_me
            if skin_gs:
                skin_gs[primary_slot] = new_h_sk
            mrph[0][primary_slot] = new_h_mrph

            # Replace second EF1 head/face slot (e.g. h_face) with 3D eyeballs+teeth mesh (or append)
            new_f_me, new_f_sk, new_f_mrph = xform_mesh(
                donor["face_me"], donor["face_mrph"], "face01_eyeballs", face_mat_idx
            )
            if len(ef1_head_indices) >= 2:
                slot2 = ef1_head_indices[1]
                gs[slot2] = new_f_me
                if skin_gs:
                    skin_gs[slot2] = new_f_sk
                mrph[0][slot2] = new_f_mrph
                # Clear any extra redundant head pieces (>2) cleanly
                for extra_slot in ef1_head_indices[2:]:
                    for sf in gs[extra_slot]["surfaces"]:
                        sf["indices"] = []
            else:
                append_or_replace_mesh(dfo, mrph, new_f_me, new_f_sk, new_f_mrph)

            # Attach eyelashes bound to eyelid MRPH
            hcolor = classify_hair_color(primary_face_png, stem)
            if donor["lash_me"] is not None:
                lash_mat = "texture/hair/eyelash_brown" if hcolor in ("blonde", "auburn") else "texture/hair/eyelash_dark"
                lash_mi = ensure_material(dfo, lash_mat)
                l_me, l_sk, l_mrph = xform_mesh(donor["lash_me"], donor["lash_mrph"], "eyelash_cards", lash_mi)
                append_or_replace_mesh(dfo, mrph, l_me, l_sk, l_mrph)
                stats["eyelash_models"] += 1

            # Attach layered color-matched hair cards only on long-haired EF1 donor heads
            if hcolor is not None and should_use_hair_cards(dfo, stem, is_fem, is_ef1=True):
                hair_res = build_hair_cards(dfo, new_h_me, new_h_sk if wc > 0 else None, hcolor, "ef1_" + stem, is_fem)
                if hair_res is not None:
                    append_or_replace_mesh(dfo, mrph, *hair_res)
                    stats["haircard_models"] += 1
            else:
                remove_mesh_by_name(dfo, mrph, "hair_cards")

            stats["ef1_heads_grafted"] += 1
            changed = True

    if not changed:
        return

    if dfo.get("tangents") is not None:
        dfo["tangents"] = [[dio.compute_mesh_tangents(me) for me in gs_l] for gs_l in dfo["geosets"]]
    mrph_bytes = encode_mrph(mrph, dfo)
    if mrph_bytes is not None:
        dfo["raw_chunks"][b"MRPH"] = mrph_bytes
    dio.write_dfo(dfo_path, dfo)
    stats["ef1_upgraded"] += 1


def compile_ktx2_batch(png_paths: list[Path], jobs: int) -> tuple[int, int]:
    uniq = sorted({p for p in png_paths if p.is_file()})
    if not uniq:
        return 0, 0
    conv = BUILD_DIR / "df3convert"

    def do_one(p: Path) -> bool:
        out = p.with_suffix(".ktx2")
        res = subprocess.run(
            [str(conv), "texture", "--in", str(p), "--out", str(out)],
            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, check=False,
        )
        return res.returncode == 0 and out.is_file()

    ok = fail = 0
    with ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        for res in pool.map(do_one, uniq):
            if res:
                ok += 1
            else:
                fail += 1
    return ok, fail


def main() -> int:
    ap = argparse.ArgumentParser(description="FACE-01: De-mirror heads/bodies, 24+ FACS MRPH, hair/eyelash cards.")
    ap.add_argument("--ef2-filter", type=str, default="", help="Optional substring filter on EF2 char stems")
    ap.add_argument("--ef1-filter", type=str, default="", help="Optional substring filter on EF1 char stems")
    ap.add_argument("--skip-ef2", action="store_true")
    ap.add_argument("--skip-ef1", action="store_true")
    ap.add_argument("--skip-ktx2", action="store_true")
    ap.add_argument("--jobs", type=int, default=min(12, os.cpu_count() or 8))
    args = ap.parse_args()

    t0 = time.monotonic()
    stats: dict[str, int] = defaultdict(int)
    pngs_out: list[Path] = []
    built_dm_cache: set[str] = set()

    # 1. Shared hair & eyelash card materials
    pngs_out.extend(generate_shared_hair_assets(DATA_ROOT))

    # 2. EF2 characters (model/char/*.dfo)
    if not args.skip_ef2:
        ef2_files = sorted((DATA_ROOT / "ef2/model/char").glob("*.dfo"))
        if args.ef2_filter:
            toks = [t.strip().lower() for t in args.ef2_filter.split(",") if t.strip()]
            ef2_files = [p for p in ef2_files if any(t in p.stem.lower() for t in toks)]
        for p in ef2_files:
            try:
                upgrade_ef2_character(p, built_dm_cache, pngs_out, stats)
            except Exception as exc:
                stats["errors"] += 1
                print(f"ERROR EF2 {p.name}: {exc}", file=sys.stderr)

    # 3. EF1 characters (model/ef1_char/*.dfo) using upgraded EF2 female/male donors
    if not args.skip_ef1:
        fem_donor_path = DATA_ROOT / "ef2/model/char/hazardteam_telsia-voyager.dfo"
        male_donor_path = DATA_ROOT / "ef2/model/char/hazardteam_munro-voyager.dfo"
        female_donor = load_donor_head_package(fem_donor_path)
        male_donor = load_donor_head_package(male_donor_path)

        ef1_files = sorted((DATA_ROOT / "ef1/model/ef1_char").glob("*.dfo"))
        if args.ef1_filter:
            toks = [t.strip().lower() for t in args.ef1_filter.split(",") if t.strip()]
            ef1_files = [p for p in ef1_files if any(t in p.stem.lower() for t in toks)]
        for p in ef1_files:
            try:
                upgrade_ef1_character(p, female_donor, male_donor, built_dm_cache, pngs_out, stats)
            except Exception as exc:
                stats["errors"] += 1
                print(f"ERROR EF1 {p.name}: {exc}", file=sys.stderr)

    ktx_ok = ktx_fail = 0
    if not args.skip_ktx2 and pngs_out:
        ktx_ok, ktx_fail = compile_ktx2_batch(pngs_out, args.jobs)

    dt = time.monotonic() - t0
    print(
        f"ef_face01_upgrade: ef2={stats['ef2_upgraded']} ef1={stats['ef1_upgraded']} "
        f"subdiv_heads={stats['subdivided_heads']} demirrored={stats['demirrored_meshes']} "
        f"eyeball_look={stats['eyeball_look_models']} eyelashes={stats['eyelash_models']} "
        f"haircards={stats['haircard_models']} ef1_grafts={stats['ef1_heads_grafted']} "
        f"ktx2={ktx_ok}/{ktx_ok + ktx_fail} errors={stats['errors']} elapsed={dt:.1f}s"
    )
    return 1 if (stats["errors"] or ktx_fail) else 0


if __name__ == "__main__":
    raise SystemExit(main())
