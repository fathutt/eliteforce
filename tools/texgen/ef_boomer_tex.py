#!/usr/bin/env python3
"""ART-01 / ART-02: Boomer-shooter texture authoring, PBR map generation & .dfm binding.

Enforces EF-Visual-Language.md rules:
  - Target resolution <= 512x512 (128-256 tex/m world, 256-384 tex/m hero/weapon)
  - Crisp pixel-art/retro albedo (never blurs/upscales existing retro PNGs)
  - PBR albedo range check (30..240 sRGB, biome saturation <= 0.45 arch / <= 0.55 organic)
  - Smooth tangent-space normal map (_n.png) + ORM map (_orm.png) + selective emissive (_e.png)
  - Safe .dfm binding (SHD-01: NO PBR maps on blended/transparent/sky/utility/glass/energy/UI)
  - .ktx2 compilation via df3convert textures
"""

from __future__ import annotations

import argparse
import colorsys
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor, as_completed
import math
import os
import re
import subprocess
import sys
import time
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


def _generate_pbr_maps_from_image(
    im: Image.Image,
    normal_strength: float,
    base_roughness: float,
    metallic: float,
    emissive_mode: str = "none",
):
    """Return (normal_img, orm_img, emissive_img_or_None) from an RGBA image."""
    w, h = im.size
    rgba = list(im.getdata())
    n = w * h
    height = [0.0] * n
    for i, (r, g, b, _a) in enumerate(rgba):
        height[i] = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0

    norm_px = [(128, 128, 255)] * n
    orm_px = [(224, int(round(base_roughness * 255.0)), int(round(metallic * 255.0)))] * n

    for y in range(h):
        ym = ((y - 1) % h) * w
        y0 = y * w
        yp = ((y + 1) % h) * w
        for x in range(w):
            xm = (x - 1) % w
            xp = (x + 1) % w
            tl = height[ym + xm]
            tc = height[ym + x]
            tr = height[ym + xp]
            ml = height[y0 + xm]
            mc = height[y0 + x]
            mr = height[y0 + xp]
            bl = height[yp + xm]
            bc = height[yp + x]
            br = height[yp + xp]

            dx = (tr + 2.0 * mr + br) - (tl + 2.0 * ml + bl)
            dy = (bl + 2.0 * bc + br) - (tl + 2.0 * tc + tr)
            nx = -dx * normal_strength
            ny = -dy * normal_strength
            nz = 1.0
            inv = 1.0 / math.sqrt(nx * nx + ny * ny + nz * nz)
            nx *= inv
            ny *= inv
            nz *= inv
            idx = y0 + x
            norm_px[idx] = (
                int(clamp(round((nx * 0.5 + 0.5) * 255.0), 0, 255)),
                int(clamp(round((ny * 0.5 + 0.5) * 255.0), 0, 255)),
                int(clamp(round((nz * 0.5 + 0.5) * 255.0), 0, 255)),
            )

            avg_nbr = (tl + tc + tr + ml + mr + bl + bc + br) * 0.125
            cavity = clamp(mc - avg_nbr, -0.25, 0.25)
            ao = clamp(0.88 + cavity * 0.9, 0.35, 1.0)
            rough = clamp(base_roughness - cavity * 0.35, 0.08, 0.96)
            metal = clamp(metallic + (0.08 if metallic > 0.2 and mc > 0.55 else 0.0), 0.0, 1.0)
            orm_px[idx] = (
                int(round(ao * 255.0)),
                int(round(rough * 255.0)),
                int(round(metal * 255.0)),
            )

    norm_out = Image.new("RGB", (w, h))
    norm_out.putdata(norm_px)
    orm_out = Image.new("RGB", (w, h))
    orm_out.putdata(orm_px)

    emissive_out = None
    if emissive_mode != "none" and n > 0:
        em_px = [(0, 0, 0)] * n
        active = 0
        for i, (r, g, b, _a) in enumerate(rgba):
            rf, gf, bf = r / 255.0, g / 255.0, b / 255.0
            _, sat, val = colorsys.rgb_to_hsv(rf, gf, bf)
            hit = False
            if emissive_mode == "borg":
                if (g > 110 and g > r * 1.25 and g > b * 1.10) or (sat > 0.58 and val > 0.62):
                    hit = True
            elif emissive_mode == "lcars":
                if (sat > 0.45 and val > 0.45) or val > 0.84:
                    hit = True
            elif emissive_mode == "tech":
                if (sat > 0.52 and val > 0.55) or val > 0.88:
                    hit = True
            if hit:
                em_px[i] = (r, g, b)
                active += 1
        frac = active / float(n)
        if 0.003 <= frac <= 0.65:
            emissive_out = Image.new("RGB", (w, h))
            emissive_out.putdata(em_px)

    return norm_out, orm_out, emissive_out


def author_pbr_set(
    src_path: Path,
    out_dir: Path,
    size: int,
    normal_strength: float,
    base_roughness: float,
    metallic: float,
    organic: bool,
    emissive_mode: str = "none",
):
    out_dir.mkdir(parents=True, exist_ok=True)
    stem = src_path.stem
    im = Image.open(src_path).convert("RGBA")

    w, h = im.size
    if max(w, h) > size:
        scale = size / float(max(w, h))
        nw = max(32, int(round(w * scale)))
        nh = max(32, int(round(h * scale)))
        nw = 1 << int(round(math.log2(nw)))
        nh = 1 << int(round(math.log2(nh)))
        im = im.resize((nw, nh), Image.Resampling.BOX)

    albedo_path = out_dir / f"{stem}.png"
    im.save(albedo_path)

    norm_out, orm_out, emissive_out = _generate_pbr_maps_from_image(
        im, normal_strength, base_roughness, metallic, emissive_mode=emissive_mode
    )
    norm_path = out_dir / f"{stem}_n.png"
    orm_path = out_dir / f"{stem}_orm.png"
    norm_out.save(norm_path)
    orm_out.save(orm_path)
    if emissive_out is not None:
        emissive_out.save(out_dir / f"{stem}_e.png")

    report = audit_albedo(im, organic=organic)
    print(f"ART-01 authored {stem}: {im.width}x{im.height} luma={report['median_luma']} sat={report['mean_sat']} "
          f"(cap={report['sat_cap']}) ok={report['ok']}")
    return albedo_path, norm_path, orm_path, report


# ---------------------------------------------------------------------------
# ART-02 mass PBR texture generation & safe .dfm binding

SKIP_TEX_SEGMENTS = (
    "/common/", "/sky/", "/skies/", "/env/", "/gfx/", "/ui/", "/hud/", "/rml/",
    "/font/", "/fonts/", "/console", "/loading", "/menu", "/menus/", "/sprite",
    "/sprites/", "/fx/", "/video/", "/levelshots/",
    "caulk", "clip", "nodraw", "trigger", "portal", "water_", "lakewater",
    "wfall", "volume_", "light_volume_", "flare", "crosshair", "forcefield", "shield",
)

PBR_SUFFIXES = ("_n", "_normal", "_norm", "_nrm", "_nh", "_orm", "_orms", "_rmo",
                "_rmos", "_moxr", "_mosr", "_e", "_emissive", "_glow", "_mask",
                "_ao", "_rough", "_metal", "_height", "_disp", "_spec")

EMISSIVE_BORG_TOKENS = ("borg", "alcove", "implant", "regen", "vynclumn", "disnode")
EMISSIVE_LCARS_TOKENS = ("lcars", "console", "padd", "datapad", "tricorder", "monitor", "screen", "helm")
EMISSIVE_TECH_TOKENS = ("visor", "combadge", "badge", "phaser", "imod", "coil", "emitter", "prifle",
                        "photon", "tetryon", "arc", "stasis", "halllight", "walllight", "ceilinglight",
                        "cielinglight", "bwalllight", "bsteplight", "etubelight", "jtubelight")


def classify_material(rel_posix: str) -> tuple[float, float, float, float, str]:
    """Return (normal_strength, roughness, metallic, specular_reflectance, emissive_mode)."""
    low = rel_posix.lower()

    em_mode = "none"
    if any(t in low for t in EMISSIVE_BORG_TOKENS):
        em_mode = "borg"
    elif any(t in low for t in EMISSIVE_LCARS_TOKENS):
        em_mode = "lcars"
    elif any(t in low for t in EMISSIVE_TECH_TOKENS):
        em_mode = "tech"

    if any(t in low for t in ("carpet", "cloth", "fabric", "uniform", "suit", "jacket", "chair", "seat", "sofa", "bed")):
        return 1.15, 0.82, 0.0, 0.03, em_mode
    if any(t in low for t in ("face", "head", "skin", "hand", "arm", "munro", "tuvok", "janeway", "seven", "picard", "chewer", "lurker", "bio")):
        return 1.10, 0.56, 0.0, 0.04, em_mode
    if any(t in low for t in ("stone", "rock", "cliff", "dirt", "mud", "sand", "swamp", "ruins", "drull", "cave", "brick", "snow", "ice", "grass", "foliage", "tree", "bark", "wood")):
        return 1.90, 0.78, 0.0, 0.04, em_mode
    if any(t in low for t in ("weapon", "phaser", "rifle", "imod", "photon", "tetryon", "metal", "steel", "chrome", "pipe", "conduit", "borg", "hull", "door", "grate", "console", "enterprise", "voyager", "dreadnought", "forge", "klingon", "romulan", "scavenger", "attrex", "trim", "panel")):
        return 1.75, 0.40, 0.65, 0.06, em_mode
    return 1.50, 0.55, 0.15, 0.04, em_mode


def _is_skippable_tex_rel(rel_posix: str) -> bool:
    low = "/" + rel_posix.lower().lstrip("/")
    stem = Path(low).stem
    if any(stem.endswith(suf) for suf in PBR_SUFFIXES):
        return True
    return any(tok in low for tok in SKIP_TEX_SEGMENTS)


def _process_one_png(task: tuple[str, str, bool]) -> tuple[str, int, int]:
    root_str, png_str, force = task
    root = Path(root_str)
    png_path = Path(png_str)
    rel = png_path.relative_to(root).as_posix()
    n_path = png_path.with_name(png_path.stem + "_n.png")
    orm_path = png_path.with_name(png_path.stem + "_orm.png")
    e_path = png_path.with_name(png_path.stem + "_e.png")

    if not force and n_path.is_file() and orm_path.is_file():
        return "skipped", 0, 0

    try:
        with Image.open(png_path) as src:
            im = src.convert("RGBA")
    except Exception:
        return "err", 0, 0

    # Enforce <= 512 boomer-shooter ceiling without ever upscaling or blurring smaller retro textures.
    w, h = im.size
    if max(w, h) > 512:
        scale = 512.0 / float(max(w, h))
        nw = 1 << int(round(math.log2(max(32, int(round(w * scale))))))
        nh = 1 << int(round(math.log2(max(32, int(round(h * scale))))))
        im = im.resize((nw, nh), Image.Resampling.BOX)
    elif w < 8 or h < 8:
        return "skipped", 0, 0

    n_str, rough, metal, _sr, em_mode = classify_material(rel)
    norm_img, orm_img, em_img = _generate_pbr_maps_from_image(im, n_str, rough, metal, emissive_mode=em_mode)

    n_tmp = n_path.with_suffix(".png.tmp")
    orm_tmp = orm_path.with_suffix(".png.tmp")
    norm_img.save(n_tmp, format="PNG")
    os.replace(n_tmp, n_path)
    orm_img.save(orm_tmp, format="PNG")
    os.replace(orm_tmp, orm_path)

    em_written = 0
    if em_img is not None and not e_path.is_file():
        e_tmp = e_path.with_suffix(".png.tmp")
        em_img.save(e_tmp, format="PNG")
        os.replace(e_tmp, e_path)
        em_written = 1

    return "generated", 1, em_written


def _dfm_resolve_stem(raw_tok: str) -> str:
    s = raw_tok.strip().strip('"').replace("\\", "/").lower()
    for ext in (".tga", ".jpg", ".jpeg", ".png", ".dds", ".ftx", ".dfm"):
        if s.endswith(ext):
            s = s[: -len(ext)]
            break
    for old, new in (("textures/", "texture/"), ("models/", "model/"), ("sprites/", "sprite/")):
        if s.startswith(old):
            s = new + s[len(old) :]
            break
    return s


def _has_pbr_files(groot: Path, fallback_root: Path | None, stem: str) -> tuple[str, str, str] | None:
    if not stem or stem.startswith("$") or stem.startswith("*"):
        return None
    for base in ([groot, fallback_root] if fallback_root else [groot]):
        if base is None:
            continue
        p_n = base / (stem + "_n.png")
        p_o = base / (stem + "_orm.png")
        if p_n.is_file() and p_o.is_file():
            p_e = base / (stem + "_e.png")
            return (stem + "_n", stem + "_orm", (stem + "_e") if p_e.is_file() else "")
    return None


def _is_forbidden_dfm(rel_posix: str, txt: str) -> bool:
    low_rel = "/" + rel_posix.lower().lstrip("/")
    if any(tok in low_rel for tok in SKIP_TEX_SEGMENTS):
        return True
    low = txt.lower()
    for key in ("glass:", "energy:", "liquid:", "df3liquid:", "sky:", "backdrop_cube:", "portal:", "translucent:", "flat:"):
        if re.search(rf"^\s*{re.escape(key)}", low, re.M):
            if key in ("translucent:", "flat:"):
                if re.search(rf"^\s*{re.escape(key)}\s*yes\b", low, re.M):
                    return True
            else:
                return True
    if re.search(r"^\s*sort\s*:\s*(additive|underwater|portal|sky)\b", low, re.M):
        return True
    m_surf = re.search(r"^\s*surface(?:parm)?\s*:\s*(.+)$", low, re.M)
    if m_surf:
        svals = m_surf.group(1)
        if any(w in svals for w in ("sky", "nodraw", "trans", "water", "lava", "slime", "fog", "portal", "playerclip", "monsterclip")):
            return True
    return False


def _bind_dfms_for_game(data_root: Path, game: str) -> tuple[int, int]:
    groot = data_root / game
    fallback_root = (data_root / "ef2") if game == "ef1" else None
    updated = 0
    emissive_bound = 0

    for dfm_path in sorted(groot.rglob("*.dfm")):
        rel = dfm_path.relative_to(groot).as_posix()
        txt = dfm_path.read_text(encoding="utf-8", errors="replace")
        if _is_forbidden_dfm(rel, txt):
            continue

        # Skip already-PBR-bound DFMs
        if re.search(r"^\s*(?:normal|normalmap|orm|ormmap)\s*:", txt, re.M | re.I):
            continue

        has_stages = re.search(r"^\s*stage\d*\s*\{", txt, re.M | re.I) is not None
        _ns, rough, _met, spec_ref, _em = classify_material(rel)
        dfm_stem = _dfm_resolve_stem(rel)

        if not has_stages:
            # Top-level shorthand .dfm (e.g. model/... or texture/... without stage blocks)
            m_alb = re.search(r"^\s*(?:albedo|map)\s*:\s*(\S+)", txt, re.M | re.I)
            alb_stem = _dfm_resolve_stem(m_alb.group(1)) if m_alb else dfm_stem
            pbr = _has_pbr_files(groot, fallback_root, alb_stem)
            if not pbr:
                continue
            n_stem, orm_stem, e_stem = pbr
            # Preserve top-level headers/properties, inject PBR or expand with glow stage
            lines = txt.splitlines()
            body_lines = []
            in_mat = False
            brace_depth = 0
            for ln in lines:
                s = ln.strip()
                if not in_mat:
                    if re.match(r"^material\s*\{", s, re.I):
                        in_mat = True
                        brace_depth = 1
                    continue
                brace_depth += s.count("{") - s.count("}")
                if brace_depth <= 0:
                    break
                if re.match(r"^(?:roughness|specular_reflectance|normal|normalmap|orm|ormmap)\s*:", s, re.I):
                    continue
                body_lines.append(ln)

            if not e_stem:
                # Top-level shorthand preserves DefaultLighting (Diffuse/Lightmap/etc.)
                out_lines = ["@version 2", "@kind dfm", "", "material {"]
                if not any(re.match(r"^\s*(?:albedo|map)\s*:", l, re.I) for l in body_lines):
                    out_lines.append(f"\talbedo: {alb_stem}")
                out_lines.extend(body_lines)
                out_lines.append(f"\tnormal: {n_stem}")
                out_lines.append(f"\torm: {orm_stem}")
                out_lines.append(f"\troughness: {rough:.2f}")
                out_lines.append(f"\tspecular_reflectance: {spec_ref:.2f}")
                out_lines.append("}")
                new_txt = "\n".join(out_lines) + "\n"
            else:
                # Expand with explicit lighting stage + glow: yes emissive stage
                non_alb = [l for l in body_lines if not re.match(r"^\s*(?:albedo|map)\s*:", l, re.I)]
                out_lines = ["@version 2", "@kind dfm", "", "material {"]
                out_lines.extend(non_alb)
                if rel.startswith("model/"):
                    out_lines.extend([
                        "\tstage0 {",
                        f"\t\tmap: {alb_stem}",
                        "\t\trgb: lightingdiffuse",
                        f"\t\tnormal: {n_stem}",
                        f"\t\torm: {orm_stem}",
                        f"\t\troughness: {rough:.2f}",
                        f"\t\tspecular_reflectance: {spec_ref:.2f}",
                        "\t}",
                        "\tstage1 {",
                        f"\t\tmap: {e_stem}",
                        "\t\tblend: one one",
                        "\t\tglow: yes",
                        "\t\trgb: identity",
                        "\t}",
                    ])
                else:
                    out_lines.extend([
                        "\tstage0 {",
                        "\t\tmap: $lightmap",
                        "\t\trgb: identity",
                        "\t}",
                        "\tstage1 {",
                        f"\t\tmap: {alb_stem}",
                        "\t\tblend: dst_color zero",
                        "\t\trgb: identity",
                        f"\t\tnormal: {n_stem}",
                        f"\t\torm: {orm_stem}",
                        f"\t\troughness: {rough:.2f}",
                        f"\t\tspecular_reflectance: {spec_ref:.2f}",
                        "\t}",
                        "\tstage2 {",
                        f"\t\tmap: {e_stem}",
                        "\t\tblend: one one",
                        "\t\tglow: yes",
                        "\t\trgb: identity",
                        "\t}",
                    ])
                out_lines.append("}")
                new_txt = "\n".join(out_lines) + "\n"
                emissive_bound += 1

            tmp = dfm_path.with_suffix(".dfm.tmp")
            tmp.write_text(new_txt, encoding="utf-8")
            os.replace(tmp, dfm_path)
            updated += 1
        else:
            # Explicit stageN .dfm: attach PBR ONLY on non-blended or mul-blended primary stage
            stage_matches = list(re.finditer(r"(stage(\d*)\s*\{)([^}]*)(\})", txt, re.S | re.I))
            if not stage_matches:
                continue

            already_glow = re.search(r"^\s*glow\s*:\s*yes\b", txt, re.M | re.I) is not None
            target_match = None
            target_pbr = None
            max_stage_idx = -1

            for m in stage_matches:
                if m.group(2):
                    max_stage_idx = max(max_stage_idx, int(m.group(2)))
                body = m.group(3)
                if re.search(r"^\s*detail\s*:\s*yes\b", body, re.M | re.I):
                    continue
                if re.search(r"^\s*tcgen\s*:\s*environment\b", body, re.M | re.I):
                    continue
                m_map = re.search(r"^\s*map\s*:\s*(\S+)", body, re.M | re.I)
                if not m_map:
                    continue
                m_blend = re.search(r"^\s*blend\s*:\s*(.+)$", body, re.M | re.I)
                if m_blend:
                    bval = " ".join(m_blend.group(1).strip().lower().split())
                    if bval not in ("filter", "dst_color zero", "zero src_color"):
                        continue
                alb_stem = _dfm_resolve_stem(m_map.group(1))
                pbr = _has_pbr_files(groot, fallback_root, alb_stem)
                if pbr:
                    target_match = m
                    target_pbr = pbr
                    break

            if target_match is None or target_pbr is None:
                continue

            n_stem, orm_stem, e_stem = target_pbr
            body = target_match.group(3)
            add_lines = [
                f"    normal: {n_stem}",
                f"    orm: {orm_stem}",
            ]
            if not re.search(r"^\s*roughness\s*:", body, re.M | re.I):
                add_lines.append(f"    roughness: {rough:.2f}")
            if not re.search(r"^\s*specular_reflectance\s*:", body, re.M | re.I):
                add_lines.append(f"    specular_reflectance: {spec_ref:.2f}")

            new_body = body.rstrip() + "\n" + "\n".join(add_lines) + "\n  "
            new_txt = txt[: target_match.start(3)] + new_body + txt[target_match.end(3) :]

            if e_stem and not already_glow and not re.search(r"blend\s*:\s*one\s+one\b", new_txt, re.I):
                next_idx = max(max_stage_idx + 1, len(stage_matches))
                glow_block = (
                    f"\n  stage{next_idx} {{\n"
                    f"    map: {e_stem}\n"
                    f"    blend: one one\n"
                    f"    glow: yes\n"
                    f"    rgb: identity\n"
                    f"  }}\n"
                )
                last_brace = new_txt.rfind("}")
                if last_brace != -1:
                    new_txt = new_txt[:last_brace] + glow_block + new_txt[last_brace:]
                    emissive_bound += 1

            tmp = dfm_path.with_suffix(".dfm.tmp")
            tmp.write_text(new_txt, encoding="utf-8")
            os.replace(tmp, dfm_path)
            updated += 1

    return updated, emissive_bound


def run_mass_pbr(data_root: Path, game_opt: str, jobs: int, force: bool, compile_ktx2: str) -> int:
    games = ["ef2", "ef1"] if game_opt == "all" else [game_opt]
    t0 = time.time()

    for game in games:
        groot = data_root / game
        tasks = []
        for sub in ("texture", "model"):
            sdir = groot / sub
            if not sdir.is_dir():
                continue
            for p in sorted(sdir.rglob("*.png")):
                rel = p.relative_to(groot).as_posix()
                if _is_skippable_tex_rel(rel):
                    continue
                tasks.append((str(groot), str(p), force))

        gen_cnt = 0
        em_cnt = 0
        skip_cnt = 0
        err_cnt = 0
        with ProcessPoolExecutor(max_workers=max(1, jobs)) as ex:
            for status, g_n, e_n in ex.map(_process_one_png, tasks, chunksize=32):
                if status == "generated":
                    gen_cnt += g_n
                    em_cnt += e_n
                elif status == "skipped":
                    skip_cnt += 1
                else:
                    err_cnt += 1

        dfm_upd, dfm_em = _bind_dfms_for_game(data_root, game)
        print(
            f"ART-02 PBR [{game}]: tex_scanned={len(tasks)} generated={gen_cnt} "
            f"emissive_png={em_cnt} skipped={skip_cnt} err={err_cnt} | "
            f"dfm_bound={dfm_upd} dfm_emissive={dfm_em}"
        )

        if compile_ktx2:
            cmd = [compile_ktx2, "textures", "--in", str(groot), "--jobs", str(max(1, jobs))]
            print(f"  compiling .ktx2 for {game}: {' '.join(cmd)}")
            subprocess.run(cmd, check=True)

    print(f"ART-02 mass PBR completed in {time.time() - t0:.1f}s")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="ART-01/ART-02 boomer-shooter texture authoring and mass PBR tool.")
    ap.add_argument("input", type=Path, nargs="?", default=None, help="Input image file or directory (omit with --mass-pbr)")
    ap.add_argument("--out", type=Path, default=None, help="Output directory (omit for audit-only)")
    ap.add_argument("--size", type=int, default=256, help="Max texture dimension (256 world, 512 hero)")
    ap.add_argument("--normal-strength", type=float, default=1.6)
    ap.add_argument("--roughness", type=float, default=0.55)
    ap.add_argument("--metallic", type=float, default=0.0)
    ap.add_argument("--organic", action="store_true")
    ap.add_argument("--compile-ktx2", default="", help="Optional path to df3convert binary")
    ap.add_argument("--mass-pbr", action="store_true", help="Run mass PBR _n/_orm/_e + .dfm binding across data/{ef1,ef2}")
    ap.add_argument("--data-dir", type=Path, default=Path("/home/ivan/eliteforce/data"))
    ap.add_argument("--game", choices=["ef1", "ef2", "all"], default="all")
    ap.add_argument("--jobs", type=int, default=12)
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()

    if args.mass_pbr:
        return run_mass_pbr(args.data_dir, args.game, args.jobs, args.force, args.compile_ktx2)

    if args.input is None:
        print("Provide an input path or use --mass-pbr.", file=sys.stderr)
        return 1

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
        subprocess.run([args.compile_ktx2, "textures", "--in", str(args.out)], check=True)
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
