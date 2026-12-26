#!/usr/bin/env python3
"""LGT-01: Rule-based automatic PBR material enhancement for EF2 and EF1 .dfm v2 files.
Adds physically plausible roughness, specular_reflectance, and emissive glow strictly
by path/material heuristics without any hand-authored PBR art (SCOPE.md compliant)."""

import os
import re
import sys

# Ordered heuristic rules: (category, keywords, roughness, specular_reflectance, glow)
PBR_RULES = [
    ("emissive_light",
     ("light", "lamp", "glow", "warp", "plasma", "laser", "beam", "pulsate", "forcefield", "flare", "core_glow", "neon"),
     0.18, 0.08, True),
    ("lcars_console",
     ("lcars", "screen", "console", "monitor", "display", "keypad", "computer", "comp_", "panel_light", "okuda", "viewscreen"),
     0.22, 0.09, True),
    ("glass_crystal",
     ("glass", "window", "visor", "ice", "crystal", "trans", "water", "liquid"),
     0.08, 0.12, False),
    ("polished_metal",
     ("chrome", "brass", "gold", "copper", "pipe", "conduit", "rail", "trim", "shiny", "polished"),
     0.26, 0.24, False),
    ("hull_metal",
     ("metal", "steel", "hull", "grate", "vent", "bulkhead", "door", "borg", "enterprise", "voyager",
      "deck", "floor", "wall", "panel", "bridge", "eng", "tech", "turbolift", "shuttle", "hall", "dreadnought", "forge", "scav"),
     0.38, 0.16, False),
    ("fabric_wood",
     ("carpet", "fabric", "cloth", "seat", "chair", "couch", "bed", "wood", "bench", "curtain", "leather"),
     0.86, 0.02, False),
    ("stone_organic",
     ("rock", "stone", "ruin", "drull", "cliff", "dirt", "sand", "ground", "mud", "stasis", "organic", "bio", "cave", "brick", "concrete", "plaster"),
     0.82, 0.03, False),
]

DEFAULT_PBR = ("default", 0.58, 0.05, False)


def classify_material(rel_path: str):
    lp = "/" + rel_path.replace("\\", "/").lstrip("/").lower()
    # Never add glow/specular heuristics to editor/common/sky/fog utility shaders.
    if any(tok in lp for tok in ("/common/", "/sky/", "sky", "fog", "caulk", "clip", "nodraw", "trigger", "portal")):
        return None
    for cat, kws, rough, spec, glow in PBR_RULES:
        if any(kw in lp for kw in kws):
            return (cat, rough, spec, glow)
    return DEFAULT_PBR


def strip_bad_pbr_from_stage(stage_lines: list[str], strip_pbr: bool, strip_glow: bool) -> tuple[list[str], bool]:
    """Remove previously injected roughness/specular_reflectance/glow from stages that must not have them."""
    changed = False
    out = []
    for ln in stage_lines:
        if strip_pbr and re.match(r"^\s*(roughness|specular_reflectance):", ln):
            changed = True
            continue
        if strip_glow and re.match(r"^\s*glow:\s*yes\b", ln):
            changed = True
            continue
        out.append(ln)
    return out, changed


def patch_dfm_text(text: str, rel_path: str):
    """Idempotently inject roughness, specular_reflectance, and glow into opaque albedo stages of a @version 2 @kind dfm."""
    if "@kind dfm" not in text:
        return text, False, "skip"
    rule = classify_material(rel_path)

    lines = text.splitlines()
    out = []
    in_stage = False
    stage_lines = []
    modified = False

    def flush_stage():
        nonlocal modified, stage_lines
        block = "\n".join(stage_lines)
        is_lightmap = "$lightmap" in block
        is_detail = re.search(r"^\s*detail:\s*yes\b", block, re.M) is not None
        is_envgen = re.search(r"^\s*tcgen:\s*environment\b", block, re.M) is not None
        has_blend = re.search(r"^\s*blend:", block, re.M) is not None
        is_blend_add = re.search(r"^\s*blend:\s*(add|one\s+one)\b", block, re.M) is not None
        is_mul_blend = re.search(r"^\s*blend:\s*(filter|dst_color\s+zero|zero\s+src_color)\b", block, re.M) is not None
        has_map = re.search(r"^\s*map:\s*\S+", block, re.M) is not None
        is_fake_vol = any(tok in rel_path.lower().replace("\\", "/") for tok in ("lights/volume_", "light_volume_", "lights/acyel", "lights/acblue", "lights/acred"))

        # Utility/common/sky/fake-light-volume shaders must never carry auto-PBR or glow.
        if rule is None or is_fake_vol:
            stage_lines, ch = strip_bad_pbr_from_stage(stage_lines, True, True)
            if ch:
                modified = True
            out.extend(stage_lines)
            return

        cat, rough, spec, _ = rule

        # Environment-reflection stages must never get roughness/specular or bloom glow.
        if is_envgen:
            stage_lines, ch = strip_bad_pbr_from_stage(stage_lines, True, True)
            if ch:
                modified = True
            out.extend(stage_lines)
            return

        # Blended stages: multiplicative albedo over $lightmap (dst_color zero / filter)
        # may keep roughness/specular but must never get glow: yes. Additive stages only
        # receive glow: yes when their texture path explicitly designates an emissive mask
        # (prevents whole walls/consoles/pedestals/light cones from blooming).
        if has_blend and not is_mul_blend:
            stage_lines, ch = strip_bad_pbr_from_stage(stage_lines, True, False)
            if ch:
                modified = True
            block = "\n".join(stage_lines)
            map_m = re.search(r"^\s*(?:map|clampmap):\s*(\S+)", block, re.M)
            map_low = map_m.group(1).lower() if map_m else ""
            is_emissive_mask = any(tok in map_low for tok in (
                "glow", "lcarsfx", "shaderfx", "flare", "laser", "plasma", "beam", "neon", "warp", "core"
            ))
            if is_blend_add and has_map and not is_lightmap and not is_detail and is_emissive_mask:
                if re.search(r"^\s*glow:", block, re.M) is None:
                    stage_lines.insert(len(stage_lines) - 1, "    glow: yes")
                    modified = True
            else:
                stage_lines, ch2 = strip_bad_pbr_from_stage(stage_lines, False, True)
                if ch2:
                    modified = True
            out.extend(stage_lines)
            return

        if has_map and not is_lightmap and not is_detail:
            # Never put bloom glow on base diffuse/wall/console stages (strips previous bad glow: yes).
            stage_lines, ch = strip_bad_pbr_from_stage(stage_lines, False, True)
            if ch:
                modified = True
            block = "\n".join(stage_lines)
            close_idx = len(stage_lines) - 1
            indent = "    "
            inserts = []
            if re.search(r"^\s*roughness:", block, re.M) is None:
                inserts.append(f"{indent}roughness: {rough:.2f}")
            if re.search(r"^\s*specular_reflectance:", block, re.M) is None:
                inserts.append(f"{indent}specular_reflectance: {spec:.2f}")
            if inserts:
                stage_lines[close_idx:close_idx] = inserts
                modified = True
        out.extend(stage_lines)

    for line in lines:
        if not in_stage and re.match(r"^\s*stage\d+\s*\{", line):
            in_stage = True
            stage_lines = [line]
        elif in_stage:
            stage_lines.append(line)
            if re.match(r"^\s*\}\s*$", line):
                flush_stage()
                in_stage = False
                stage_lines = []
        else:
            out.append(line)
    if stage_lines:
        out.extend(stage_lines)

    new_text = "\n".join(out) + ("\n" if text.endswith("\n") else "")
    return new_text, modified, (rule[0] if rule is not None else "utility")


def process_root(root_dir: str):
    total = 0
    changed = 0
    cats = {}
    tex_root = os.path.join(root_dir, "texture")
    if not os.path.isdir(tex_root):
        return total, changed, cats
    for dirpath, _, filenames in os.walk(tex_root):
        for fn in filenames:
            if not fn.endswith(".dfm"):
                continue
            total += 1
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, tex_root)
            with open(full, "r", encoding="utf-8", errors="replace") as f:
                orig = f.read()
            patched, mod, cat = patch_dfm_text(orig, rel)
            cats[cat] = cats.get(cat, 0) + 1
            if mod:
                with open(full, "w", encoding="utf-8") as f:
                    f.write(patched)
                changed += 1
    return total, changed, cats


def main():
    roots = sys.argv[1:] or ["/home/ivan/eliteforce/data/ef2", "/home/ivan/eliteforce/data/ef1"]
    for r in roots:
        total, changed, cats = process_root(r)
        summary = ", ".join(f"{k}={v}" for k, v in sorted(cats.items()))
        print(f"ef_auto_pbr [{os.path.basename(r)}]: scanned={total} enhanced={changed} ({summary})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
