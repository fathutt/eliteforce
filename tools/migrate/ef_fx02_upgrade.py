#!/usr/bin/env python3
"""FX-02: Multi-layer GPU FX upgrade for auto-.dffx and static world fake glow cards.

Modes:
  dffx        : Upgrade single-layer auto-.dffx sparks, explosions, and weapon
                shots/impacts in data/{ef1,ef2}/effect to multi-layer GPU-instanced
                effects (HDR core flash, velocity_streak tail sparks, blackbody
                fireballs, inner_glow smoke, shockwave rings, dynamic lights).
  world-cards : Replace decorative shaderfx/*glow* / *flare* / *lightcone* /
                lights/volume_* cards in level/src/<world>/{scene.glb,entities.src}
                with misc_light_cone (RT_LIGHT_CONE) entities and real KHR/LITS
                point/spot lights while strictly preserving functional forcefields
                (textures/shaderfx/forcefield*) and HUD/panel/teleporter materials.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import re
import struct
import sys
from pathlib import Path
from typing import Any

REPO_ROOT = Path("/home/ivan/eliteforce/repo")
DATA_ROOT = Path("/home/ivan/eliteforce/data")

GLB_MAGIC = 0x46546C67
GLB_CHUNK_JSON = 0x4E4F534A
GLB_CHUNK_BIN = 0x004E4942
METRES_PER_UNIT = 0.0254
INV_MPU = 1.0 / METRES_PER_UNIT

# Strictly preserved material substrings (functional forcefields, teleporters, UI/panels, world utility).
PRESERVE_MAT_TOKENS = (
    "forcefield",
    "tele_swirl",
    "tele_tube",
    "red_tele",
    "blue_tele",
    "bholedm",
    "noflare",
    "noglow",
    "skies/",
    "sky/",
    "skyportal",
    "caulk",
    "clip",
    "nodraw",
    "trigger",
    "water_",
    "lakewater",
    "wfall",
    "lcars",
    "hud",
    "controlpanel",
    "labmon_",
    "station1_bglow",
    "turboswitchglow",
    "glowarrow",
    "pod-cocoon",
    "pod-ground",
    "pod-wall",
    "ent-glowplasma",
    "dtech1glow",
    "dtrim1aglow",
    "hirogenpanel_glow",
    "jwallglow",
    "controlpn3glow",
    "bulbglow",
    "panel1_glow",
    "sprites/",
)

FAKE_CONE_TOKENS = (
    "lightcone",
    "light_cone",
    "lights/volume_",
    "light_volume_",
)

FAKE_FLARE_TOKENS = (
    "flareshader",
    "borg-lightglow",
    "hall_destroyed_light01",
    "hall_destroyed_top1",
    "singularity/flare_",
    "singularity/redflare",
    "singularity/blueflare",
    "lightflare",
    "fake_light",
)


def is_fake_glow_card_material(mat_name: str) -> str | None:
    """Classify a static world material as 'cone', 'flare', or None (preserve).

    Functional forcefields (e.g. textures/shaderfx/forcefieldblue), teleporters,
    console/HUD/panel glows, and utility materials always return None.
    """
    m = mat_name.strip().strip('"').lower().replace("\\", "/")
    if not m:
        return None
    if any(tok in m for tok in PRESERVE_MAT_TOKENS):
        return None
    if any(tok in m for tok in FAKE_CONE_TOKENS):
        return "cone"
    if "shaderfx/" in m and ("cone" in m or "volume" in m):
        return "cone"
    if any(tok in m for tok in FAKE_FLARE_TOKENS):
        return "flare"
    if "shaderfx/" in m and ("glow" in m or "flare" in m):
        return "flare"
    if ("borg/" in m or "scavenger/" in m) and ("_flare" in m or "lightglow" in m):
        return "flare"
    return None


def infer_light_color(mat_name: str) -> tuple[float, float, float]:
    m = mat_name.lower()
    if "blue" in m or "quantum" in m or "borg" in m and "green" not in m:
        if "borg" in m and "blue" not in m:
            return (0.45, 0.95, 0.55)
        return (0.38, 0.70, 1.00)
    if "green" in m:
        return (0.35, 1.00, 0.45)
    if "red" in m:
        return (1.00, 0.28, 0.22)
    if "purple" in m:
        return (0.78, 0.42, 1.00)
    if "sun" in m or "yellow" in m or "warm" in m or "orange" in m:
        return (1.00, 0.86, 0.58)
    return (0.88, 0.93, 1.00)


# ---------------------------------------------------------------------------
# Part 1: .dffx parser / validator / multi-layer FX-02 upgrader

_SKIP_EFFECT_TOKENS = (
    "shieldshell", "borgshield", "teleport", "waterbubble", "wake",
    "blood", "aliengib", "slime", "splat", "splash", "steam",
    "borgsteam", "vapor", "dustpuff", "rockdebris",
)

_EXPLOSION_TOKENS = (
    "explosion", "explode", "detonat", "blast", "quantumexplosion",
    "quantumaltexplosion", "photon", "scavexplosion", "imodexplosion",
    "surfaceexplosion", "fireexplosion", "electricalexplosion", "sml-exp",
)

_SPARK_TOKENS = ("spark", "yellowsparkle", "elec", "arc", "short")

_WEAPON_TOKENS = (
    "actorweapons/", "weapons/", "weapons2/", "phaser", "prifle",
    "compression", "imod", "tetryon", "photonburst", "radgun",
    "disruptor", "arc_welder", "flash", "impact", "quantumhit",
    "beamimpact",
)


def _strip_comments_lines(text: str) -> list[str]:
    out = []
    for raw in text.splitlines():
        out.append(raw)
    return out


def parse_dffx_blocks(text: str) -> tuple[dict[str, str], list[dict[str, Any]]]:
    """Parse an @version 1 @kind data .dffx into header props and prim dicts."""
    lines = _strip_comments_lines(text)
    header: dict[str, str] = {}
    prims: list[dict[str, Any]] = []

    in_effect = False
    cur_prim: dict[str, Any] | None = None
    cur_curve: str | None = None
    cur_curve_lines: list[str] = []

    for raw in lines:
        s = raw.strip()
        if not s or s.startswith("#") or s.startswith("@"):
            continue
        if not in_effect:
            if re.match(r"^effect\s*\{$", s, re.IGNORECASE):
                in_effect = True
            continue
        if cur_prim is None:
            if s == "}":
                break
            m = re.match(r"^([A-Za-z0-9_]+)\s*\{$", s)
            if m:
                cur_prim = {"_id": m.group(1), "props": {}, "curves": {}, "order": []}
            elif ":" in s:
                k, v = s.split(":", 1)
                header[k.strip().lower()] = v.strip()
            continue

        if cur_curve is not None:
            if s == "}":
                cur_prim["curves"][cur_curve] = cur_curve_lines
                cur_curve = None
                cur_curve_lines = []
            else:
                cur_curve_lines.append(s)
            continue

        if s == "}":
            prims.append(cur_prim)
            cur_prim = None
            continue

        cm = re.match(r"^([A-Za-z0-9_]+)\s*\{$", s)
        if cm:
            cur_curve = cm.group(1).lower()
            cur_curve_lines = []
            if cur_curve not in cur_prim["order"]:
                cur_prim["order"].append(("curve", cur_curve))
            continue

        if ":" in s:
            k, v = s.split(":", 1)
            kl = k.strip().lower()
            cur_prim["props"][kl] = v.strip()
            if ("prop", kl) not in cur_prim["order"]:
                cur_prim["order"].append(("prop", kl))

    return header, prims


def serialize_dffx(header: dict[str, str], prims: list[dict[str, Any]], tag_comment: str = "# FX-02: upgraded") -> str:
    out = ["@version 1", "@kind data", "", tag_comment, "effect {"]
    for k, v in header.items():
        out.append(f"\t{k}: {v}")
    for idx, prim in enumerate(prims):
        out.append(f"\tprim_{idx} {{")
        seen_props: set[str] = set()
        seen_curves: set[str] = set()
        for kind, key in prim.get("order", []):
            if kind == "prop" and key in prim["props"] and key not in seen_props:
                out.append(f"\t\t{key}: {prim['props'][key]}")
                seen_props.add(key)
            elif kind == "curve" and key in prim["curves"] and key not in seen_curves:
                out.append(f"\t\t{key} {{")
                for cl in prim["curves"][key]:
                    out.append(f"\t\t\t{cl}")
                out.append("\t\t}")
                seen_curves.add(key)
        for k, v in prim["props"].items():
            if k not in seen_props:
                out.append(f"\t\t{k}: {v}")
        for k, clines in prim["curves"].items():
            if k not in seen_curves:
                out.append(f"\t\t{k} {{")
                for cl in clines:
                    out.append(f"\t\t\t{cl}")
                out.append("\t\t}")
        out.append("\t}")
    out.append("}")
    return "\n".join(out) + "\n"


def validate_dffx_text(text: str) -> tuple[bool, str]:
    try:
        text.encode("ascii")
    except UnicodeEncodeError as exc:
        return False, f"non-ASCII character: {exc}"
    if "@version 1" not in text or "@kind data" not in text:
        return False, "missing @version 1 or @kind data"
    depth = 0
    for ch in text:
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth < 0:
                return False, "unbalanced '}'"
    if depth != 0:
        return False, "unbalanced '{'"
    _, prims = parse_dffx_blocks(text)
    if not prims:
        return False, "no primitives in effect"
    valid_types = {
        "particle", "line", "tail", "sound", "cylinder", "electricity",
        "emitter", "decal", "oriented_particle", "fx_runner", "light",
        "camera_shake", "flash", "debris",
    }
    for i, p in enumerate(prims):
        pt = p["props"].get("type", "").lower()
        if pt not in valid_types:
            return False, f"prim_{i} invalid type '{pt}'"
    return True, ""


def _set_prop(prim: dict[str, Any], key: str, val: str) -> None:
    kl = key.lower()
    if kl not in prim["props"]:
        prim["order"].append(("prop", kl))
    prim["props"][kl] = val


def _set_curve(prim: dict[str, Any], key: str, lines: list[str]) -> None:
    kl = key.lower()
    if kl not in prim["curves"]:
        prim["order"].append(("curve", kl))
    prim["curves"][kl] = lines


def _append_flag(prim: dict[str, Any], flag_tok: str) -> None:
    cur = prim["props"].get("flags", "")
    toks = [t.strip() for t in cur.split(",") if t.strip()]
    if flag_tok not in toks:
        toks.append(flag_tok)
        _set_prop(prim, "flags", ", ".join(toks))


def _first_material(prims: list[dict[str, Any]], fallback: str) -> str:
    for p in prims:
        m = p["props"].get("materials", "")
        if m:
            return m.split(",")[0].strip()
    return fallback


def _is_model_anim_effect(prims: list[dict[str, Any]]) -> tuple[bool, str]:
    for p in prims:
        nm = p["props"].get("name", "")
        if "|" in nm and not nm.startswith("companion_"):
            parts = nm.split("|")
            if parts[0] in ("entry", "0", "every", "init"):
                tag = parts[2] if len(parts) >= 3 else ""
                verb = parts[1] if len(parts) >= 2 else "originspawn"
                if verb in ("tagspawn", "originspawn", "tagtraceimpactspawn"):
                    return True, f"{parts[0]}|{verb}|{tag}"
    return False, ""


def _classify_effect_category(rel_low: str, prims: list[dict[str, Any]]) -> str:
    if any(tok in rel_low for tok in _SKIP_EFFECT_TOKENS) and "explosion" not in rel_low:
        return "skip"
    if "debris" in rel_low and "explosion" not in rel_low:
        return "skip"
    if any(tok in rel_low for tok in _EXPLOSION_TOKENS):
        return "explosion"
    if any(tok in rel_low for tok in _SPARK_TOKENS) and "beamsparkle" not in rel_low:
        return "spark"
    if any(tok in rel_low for tok in _WEAPON_TOKENS):
        return "weapon"
    mats_all = " ".join(p["props"].get("materials", "").lower() for p in prims)
    if any(tok in mats_all for tok in ("spark", "yellowsparkle")):
        return "spark"
    if any(tok in mats_all for tok in ("fireexplosion", "firepart", "explosion")):
        return "explosion"
    return "skip"


def _make_prim(
    ptype: str,
    name: str,
    props: dict[str, str],
    curves: dict[str, list[str]] | None = None,
) -> dict[str, Any]:
    order: list[tuple[str, str]] = [("prop", "type"), ("prop", "name")]
    all_props = {"type": ptype, "name": name}
    for k, v in props.items():
        kl = k.lower()
        all_props[kl] = v
        if ("prop", kl) not in order:
            order.append(("prop", kl))
    all_curves: dict[str, list[str]] = {}
    if curves:
        for k, v in curves.items():
            kl = k.lower()
            all_curves[kl] = v
            order.append(("curve", kl))
    return {"_id": "new", "props": all_props, "curves": all_curves, "order": order}


def upgrade_dffx_text(text: str, rel_path: str, force: bool = False) -> tuple[str, bool, str]:
    """Upgrade a single .dffx document to multi-layer FX-02 if applicable.

    Returns (new_text, changed, category).
    """
    if not force and ("# FX-02:" in text or "# FX-20:" in text):
        return text, False, "already_upgraded"

    rel_low = rel_path.lower().replace("\\", "/")
    header, prims = parse_dffx_blocks(text)
    if not prims:
        return text, False, "empty"

    cat = _classify_effect_category(rel_low, prims)
    if cat == "skip":
        return text, False, "skip"

    is_anim_fx, default_meta = _is_model_anim_effect(prims)
    stem = Path(rel_low).stem
    base_mat = _first_material(prims, stem)
    is_cool = any(t in rel_low for t in ("quantum", "elec", "arc", "imod", "borg", "blue", "tetryon"))
    rgb_str = "(0.55, 0.85, 1)" if is_cool else "(1, 0.72, 0.3)"
    light_rgb = "(0.55, 0.85, 1)" if is_cool else "(1, 0.72, 0.32)"

    has_tail = any(p["props"].get("type", "").lower() == "tail" for p in prims)
    has_blackbody = any("blackbody" in p["props"] for p in prims)
    has_inner_glow = any("inner_glow" in p["props"] for p in prims)
    has_shockwave = any(p["props"].get("type", "").lower() == "oriented_particle" for p in prims)
    has_light = any(p["props"].get("type", "").lower() == "light" for p in prims)
    has_core_flash = any(
        p["props"].get("type", "").lower() == "particle"
        and float(p["props"].get("emissive", "1").split(",")[0]) >= 2.5
        and "blackbody" not in p["props"]
        and "inner_glow" not in p["props"]
        for p in prims
    )

    changed = False

    if cat == "explosion":
        no_smoke = "nosmoke" in rel_low
        for p in prims:
            pt = p["props"].get("type", "").lower()
            if pt != "particle":
                continue
            fl = p["props"].get("flags", "").lower()
            if "use_model" in fl:
                continue
            mat = p["props"].get("materials", "").lower()
            if any(k in mat for k in ("smoke", "dust", "puff", "blastcloud")) and "fire" not in mat:
                if "inner_glow" not in p["props"]:
                    _set_prop(p, "inner_glow", "1, 0")
                    _set_prop(p, "soft_distance", "28")
                    has_inner_glow = True
                    changed = True
            elif any(k in mat for k in ("spark", "yellowsparkle")):
                _set_prop(p, "type", "tail")
                if "length" not in p["curves"]:
                    _set_curve(p, "length", ["start: 12", "end: 3", "flags: linear"])
                _set_prop(p, "emissive", "2.4")
                _set_prop(p, "soft_distance", "-1")
                has_tail = True
                changed = True
            elif not any(k in mat for k in ("saturation", "flare")):
                if "blackbody" not in p["props"]:
                    _set_prop(p, "blackbody", "0.9")
                    _set_prop(p, "erosion", "0.05, 0.9")
                    _set_prop(p, "distortion", "0.03")
                    _set_prop(p, "emissive", "2.5")
                    _set_prop(p, "soft_distance", "24")
                    has_blackbody = True
                    changed = True

        layer_meta = default_meta if is_anim_fx else f"{stem}_layer"
        if not has_core_flash:
            prims.insert(
                0,
                _make_prim(
                    "particle",
                    default_meta if is_anim_fx else f"{stem}_core",
                    {
                        "count": "1",
                        "life": "150",
                        "emissive": "3.2",
                        "soft_distance": "-1",
                        "flags": "use_alpha",
                        "materials": base_mat,
                    },
                    {
                        "size": ["start: 16", "end: 38", "flags: linear"],
                        "alpha": ["start: 1", "end: 0", "flags: linear"],
                    },
                ),
            )
            changed = True
        if not has_blackbody:
            prims.append(
                _make_prim(
                    "particle",
                    default_meta if is_anim_fx else f"{stem}_fireball",
                    {
                        "count": "4, 6",
                        "life": "480",
                        "velocity": "(-45, -45, 10), (45, 45, 75)",
                        "erosion": "0.05, 0.9",
                        "distortion": "0.03",
                        "emissive": "2.5",
                        "blackbody": "0.9",
                        "soft_distance": "24",
                        "flags": "use_alpha",
                        "materials": base_mat,
                    },
                    {
                        "size": ["start: 20", "end: 52", "flags: linear"],
                        "alpha": ["start: 1", "end: 0", "flags: linear"],
                    },
                )
            )
            changed = True
        if not has_shockwave:
            prims.append(
                _make_prim(
                    "oriented_particle",
                    default_meta if is_anim_fx else f"{stem}_shockwave",
                    {
                        "count": "1",
                        "life": "260",
                        "angle": "(0, 0, 0)",
                        "emissive": "2",
                        "flags": "use_alpha",
                        "materials": base_mat,
                    },
                    {
                        "size": ["start: 10", "end: 68", "flags: linear"],
                        "alpha": ["start: 0.75", "end: 0", "flags: linear"],
                    },
                )
            )
            changed = True
        if not has_tail:
            prims.append(
                _make_prim(
                    "tail",
                    layer_meta if is_anim_fx else f"{stem}_sparks",
                    {
                        "count": "10, 16",
                        "life": "380, 650",
                        "velocity": "(-170, -170, 35), (170, 170, 240)",
                        "accel": "(0, 0, -540)",
                        "bounce": "0.45",
                        "emissive": "2.6",
                        "soft_distance": "-1",
                        "flags": "use_alpha, apply_physics",
                        "materials": base_mat,
                    },
                    {
                        "size": ["start: 2.2", "end: 0.5", "flags: linear"],
                        "length": ["start: 14", "end: 4", "flags: linear"],
                        "alpha": ["start: 1", "end: 0", "flags: linear"],
                        "rgb": [f"start: {rgb_str}", f"end: {rgb_str}"],
                    },
                )
            )
            changed = True
        if not has_inner_glow and not no_smoke:
            prims.append(
                _make_prim(
                    "particle",
                    layer_meta if is_anim_fx else f"{stem}_smoke",
                    {
                        "count": "4, 6",
                        "life": "950, 1400",
                        "velocity": "(-24, -24, 22), (24, 24, 62)",
                        "inner_glow": "1, 0",
                        "soft_distance": "28",
                        "flags": "use_alpha",
                        "materials": base_mat,
                    },
                    {
                        "size": ["start: 22", "end: 58", "flags: linear"],
                        "alpha": ["start: 0.65", "end: 0", "flags: linear"],
                        "rgb": ["start: (0.45, 0.45, 0.45)", "end: (0.45, 0.45, 0.45)"],
                    },
                )
            )
            changed = True
        if not has_light:
            lname = f"companion_dlight|{default_meta}" if is_anim_fx else f"{stem}_light"
            prims.append(
                _make_prim(
                    "light",
                    lname,
                    {"life": "240"},
                    {
                        "size": ["start: 220", "end: 0", "flags: linear"],
                        "rgb": [f"start: {light_rgb}", f"end: {light_rgb}"],
                    },
                )
            )
            changed = True

    elif cat == "spark":
        for p in prims:
            pt = p["props"].get("type", "").lower()
            if pt != "particle":
                continue
            fl = p["props"].get("flags", "").lower()
            if "use_model" in fl:
                continue
            mat = p["props"].get("materials", "").lower()
            if any(k in mat for k in ("smoke", "dust")):
                if "inner_glow" not in p["props"]:
                    _set_prop(p, "inner_glow", "0.45, 0")
                    _set_prop(p, "soft_distance", "20")
                    has_inner_glow = True
                    changed = True
                continue
            if "velocity" in p["props"] or "apply_physics" in fl or "bounce" in p["props"]:
                _set_prop(p, "type", "tail")
                if "length" not in p["curves"]:
                    _set_curve(p, "length", ["start: 12", "end: 3", "flags: linear"])
                _set_prop(p, "emissive", "2.4")
                _set_prop(p, "soft_distance", "-1")
                _append_flag(p, "apply_physics")
                if "bounce" not in p["props"]:
                    _set_prop(p, "bounce", "0.45")
                has_tail = True
                changed = True

        layer_meta = default_meta if is_anim_fx else f"{stem}_layer"
        if not has_tail:
            prims.append(
                _make_prim(
                    "tail",
                    layer_meta if is_anim_fx else f"{stem}_sparks",
                    {
                        "count": "8, 14",
                        "life": "380, 650",
                        "velocity": "(-160, -160, 20), (160, 160, 210)",
                        "accel": "(0, 0, -540)",
                        "bounce": "0.45",
                        "emissive": "2.4",
                        "soft_distance": "-1",
                        "flags": "use_alpha, apply_physics",
                        "materials": base_mat,
                    },
                    {
                        "size": ["start: 1.8", "end: 0.4", "flags: linear"],
                        "length": ["start: 12", "end: 3", "flags: linear"],
                        "alpha": ["start: 1", "end: 0", "flags: linear"],
                        "rgb": [f"start: {rgb_str}", f"end: {rgb_str}"],
                    },
                )
            )
            changed = True
        if not has_core_flash:
            prims.insert(
                0,
                _make_prim(
                    "particle",
                    layer_meta if is_anim_fx else f"{stem}_core",
                    {
                        "count": "1",
                        "life": "120",
                        "emissive": "2.8",
                        "soft_distance": "-1",
                        "flags": "use_alpha",
                        "materials": base_mat,
                    },
                    {
                        "size": ["start: 10", "end: 20", "flags: linear"],
                        "alpha": ["start: 1", "end: 0", "flags: linear"],
                    },
                ),
            )
            changed = True
        if not has_light:
            lname = f"companion_dlight|{default_meta}" if is_anim_fx else f"{stem}_light"
            prims.append(
                _make_prim(
                    "light",
                    lname,
                    {"life": "140"},
                    {
                        "size": ["start: 112", "end: 0", "flags: linear"],
                        "rgb": [f"start: {light_rgb}", f"end: {light_rgb}"],
                    },
                )
            )
            changed = True

    elif cat == "weapon":
        has_impact_or_flash = any(k in rel_low for k in ("impact", "hit", "flash", "fire"))
        is_trace_fx = False
        trace_meta = default_meta
        for p in prims:
            pt = p["props"].get("type", "").lower()
            nm = p["props"].get("name", "")
            sf = p["props"].get("spawn_flags", "").lower()
            if "trace_impact_fx" in sf or "tagtraceimpactspawn" in nm:
                is_trace_fx = True
                trace_meta = nm
            if pt in ("particle", "oriented_particle") and "use_model" not in p["props"].get("flags", "").lower():
                if float(p["props"].get("emissive", "1").split(",")[0]) < 2.2:
                    _set_prop(p, "emissive", "2.4")
                    if pt == "particle":
                        _set_prop(p, "soft_distance", "-1")
                    changed = True
            elif pt == "cylinder":
                _set_prop(p, "emissive", "2.2")
                changed = True

        if has_impact_or_flash and not has_tail and (is_trace_fx or not is_anim_fx or "impact" in rel_low or "hit" in rel_low):
            sp_props = {
                "count": "6, 10",
                "life": "320, 520",
                "velocity": "(-110, -110, 20), (110, 110, 150)",
                "accel": "(0, 0, -520)",
                "bounce": "0.45",
                "emissive": "2.4",
                "soft_distance": "-1",
                "flags": "use_alpha, apply_physics",
                "materials": base_mat,
            }
            if is_trace_fx:
                sp_props["spawn_flags"] = "org2_from_trace, trace_impact_fx"
            prims.append(
                _make_prim(
                    "tail",
                    trace_meta if is_trace_fx else (default_meta if is_anim_fx else f"{stem}_sparks"),
                    sp_props,
                    {
                        "size": ["start: 1.8", "end: 0.4", "flags: linear"],
                        "length": ["start: 10", "end: 3", "flags: linear"],
                        "alpha": ["start: 1", "end: 0", "flags: linear"],
                        "rgb": [f"start: {rgb_str}", f"end: {rgb_str}"],
                    },
                )
            )
            changed = True
        if has_impact_or_flash and not has_light and (not is_anim_fx or is_trace_fx or default_meta):
            lname = f"companion_dlight|{trace_meta if is_trace_fx else default_meta}" if is_anim_fx else f"{stem}_light"
            prims.append(
                _make_prim(
                    "light",
                    lname,
                    {"life": "120"},
                    {
                        "size": ["start: 128", "end: 0", "flags: linear"],
                        "rgb": [f"start: {light_rgb}", f"end: {light_rgb}"],
                    },
                )
            )
            changed = True

    if not changed:
        return text, False, "unchanged"

    new_text = serialize_dffx(header, prims)
    ok, err = validate_dffx_text(new_text)
    if not ok:
        raise RuntimeError(f"FX-02 generated invalid .dffx for {rel_path}: {err}")
    return new_text, True, cat


def run_dffx_upgrade(data_root: Path, game: str, dry_run: bool, force: bool) -> dict[str, Any]:
    games = ["ef1", "ef2"] if game == "all" else [game]
    stats: dict[str, int] = {
        "scanned": 0,
        "upgraded": 0,
        "explosion": 0,
        "spark": 0,
        "weapon": 0,
        "skipped": 0,
        "failed": 0,
    }
    for g in games:
        eff_dir = data_root / g / "effect"
        if not eff_dir.is_dir():
            continue
        for p in sorted(eff_dir.rglob("*.dffx")):
            stats["scanned"] += 1
            rel = p.relative_to(eff_dir).as_posix()
            raw = p.read_text(encoding="utf-8", errors="replace")
            try:
                new_txt, changed, cat = upgrade_dffx_text(raw, rel, force=force)
            except Exception as exc:
                stats["failed"] += 1
                print(f"FAIL {g}/effect/{rel}: {exc}", file=sys.stderr)
                continue
            if changed:
                stats["upgraded"] += 1
                if cat in stats:
                    stats[cat] += 1
                if not dry_run:
                    tmp = p.with_suffix(".dffx.tmp")
                    tmp.write_text(new_txt, encoding="utf-8")
                    os.replace(tmp, p)
            else:
                stats["skipped"] += 1
    return stats


# ---------------------------------------------------------------------------
# Part 2: Static world fake glow/flare/lightcone card replacement

def _read_glb(path: Path) -> tuple[dict, bytes]:
    raw = path.read_bytes()
    if len(raw) < 20:
        raise ValueError(f"GLB too small: {path}")
    magic, version, total_len = struct.unpack_from("<III", raw, 0)
    if magic != GLB_MAGIC or version != 2:
        raise ValueError(f"Invalid GLB header: {path}")
    off = 12
    gltf = None
    bin_blob = b""
    while off + 8 <= min(total_len, len(raw)):
        clen, ctype = struct.unpack_from("<II", raw, off)
        off += 8
        chunk = raw[off : off + clen]
        off += clen
        if ctype == GLB_CHUNK_JSON and gltf is None:
            gltf = json.loads(chunk.decode("utf-8"))
        elif ctype == GLB_CHUNK_BIN and not bin_blob:
            bin_blob = chunk
    if gltf is None:
        raise ValueError(f"Missing JSON chunk in {path}")
    return gltf, bin_blob


def _write_glb(path: Path, gltf: dict, bin_blob: bytes) -> None:
    blob = bytearray(bin_blob)
    while len(blob) & 3:
        blob.append(0)
    if blob and gltf.get("buffers"):
        gltf["buffers"][0]["byteLength"] = len(blob)
    js = json.dumps(gltf, separators=(",", ":"), ensure_ascii=True).encode("utf-8")
    while len(js) & 3:
        js += b" "
    total_len = 12 + 8 + len(js) + (8 + len(blob) if blob else 0)
    out = bytearray()
    out += struct.pack("<III", GLB_MAGIC, 2, total_len)
    out += struct.pack("<II", len(js), GLB_CHUNK_JSON)
    out += js
    if blob:
        out += struct.pack("<II", len(blob), GLB_CHUNK_BIN)
        out += blob
    tmp = path.with_suffix(".glb.tmp")
    tmp.write_bytes(bytes(out))
    os.replace(tmp, path)


def _read_vec3_accessor(gltf: dict, bin_blob: bytes, acc_idx: int) -> list[tuple[float, float, float]]:
    acc = gltf["accessors"][acc_idx]
    bv = gltf["bufferViews"][acc["bufferView"]]
    count = int(acc["count"])
    base = int(bv.get("byteOffset", 0)) + int(acc.get("byteOffset", 0))
    stride = int(bv.get("byteStride") or 12)
    pts: list[tuple[float, float, float]] = []
    for i in range(count):
        x, y, z = struct.unpack_from("<fff", bin_blob, base + i * stride)
        pts.append((x, y, z))
    return pts


def _gltf_pos_to_q3(gx: float, gy: float, gz: float) -> tuple[float, float, float]:
    return (gz * INV_MPU, gx * INV_MPU, gy * INV_MPU)


def _q3_pos_to_gltf(qx: float, qy: float, qz: float) -> tuple[float, float, float]:
    return (qy * METRES_PER_UNIT, qz * METRES_PER_UNIT, qx * METRES_PER_UNIT)


def _read_indices_accessor(gltf: dict, bin_blob: bytes, acc_idx: int) -> list[int]:
    acc = gltf["accessors"][acc_idx]
    bv = gltf["bufferViews"][acc["bufferView"]]
    count = int(acc["count"])
    ctype = int(acc["componentType"])
    base = int(bv.get("byteOffset", 0)) + int(acc.get("byteOffset", 0))
    if ctype == 5123:  # UNSIGNED_SHORT
        return list(struct.unpack_from(f"<{count}H", bin_blob, base))
    if ctype == 5125:  # UNSIGNED_INT
        return list(struct.unpack_from(f"<{count}I", bin_blob, base))
    if ctype == 5121:  # UNSIGNED_BYTE
        return list(struct.unpack_from(f"<{count}B", bin_blob, base))
    return []


def _extract_prim_clusters_q3(
    pts_q3: list[tuple[float, float, float]],
    indices: list[int] | None,
    merge_radius_u: float,
) -> list[dict[str, Any]]:
    """Group a primitive's triangles into per-fixture clusters via triangle connectivity + spatial merge."""
    n = len(pts_q3)
    if n == 0:
        return []
    parent = list(range(n))

    def find(x: int) -> int:
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    def union(a: int, b: int) -> None:
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[rb] = ra

    # Weld identical/adjacent vertex positions (2u grid) so split-normal quads/cones connect.
    qgrid: dict[tuple[int, int, int], int] = {}
    for i, (x, y, z) in enumerate(pts_q3):
        key = (int(round(x * 0.5)), int(round(y * 0.5)), int(round(z * 0.5)))
        prev = qgrid.get(key)
        if prev is None:
            qgrid[key] = i
        else:
            union(prev, i)

    if indices:
        for k in range(0, len(indices) - 2, 3):
            a, b, c = indices[k], indices[k + 1], indices[k + 2]
            if a < n and b < n and c < n:
                union(a, b)
                union(b, c)
    else:
        for k in range(0, n - 2, 3):
            union(k, k + 1)
            union(k + 1, k + 2)

    islands: dict[int, dict[str, Any]] = {}
    for i, (x, y, z) in enumerate(pts_q3):
        r = find(i)
        cl = islands.get(r)
        if cl is None:
            islands[r] = {"sx": x, "sy": y, "sz": z, "n": 1, "min": (x, y, z), "max": (x, y, z)}
        else:
            cl["sx"] += x
            cl["sy"] += y
            cl["sz"] += z
            cl["n"] += 1
            mn, mx = cl["min"], cl["max"]
            cl["min"] = (min(mn[0], x), min(mn[1], y), min(mn[2], z))
            cl["max"] = (max(mx[0], x), max(mx[1], y), max(mx[2], z))

    r2 = merge_radius_u * merge_radius_u
    merged: list[dict[str, Any]] = []
    for isl in islands.values():
        cnt = isl["n"]
        cx, cy, cz = isl["sx"] / cnt, isl["sy"] / cnt, isl["sz"] / cnt
        placed = False
        for m in merged:
            mcx, mcy, mcz = m["center"]
            dx, dy, dz = cx - mcx, cy - mcy, cz - mcz
            if dx * dx + dy * dy + dz * dz <= r2:
                tot = m["n"] + cnt
                m["center"] = ((mcx * m["n"] + isl["sx"]) / tot, (mcy * m["n"] + isl["sy"]) / tot, (mcz * m["n"] + isl["sz"]) / tot)
                m["n"] = tot
                mn, mx = m["min"], m["max"]
                imn, imx = isl["min"], isl["max"]
                m["min"] = (min(mn[0], imn[0]), min(mn[1], imn[1]), min(mn[2], imn[2]))
                m["max"] = (max(mx[0], imx[0]), max(mx[1], imx[1]), max(mx[2], imx[2]))
                placed = True
                break
        if not placed:
            merged.append({"center": (cx, cy, cz), "n": cnt, "min": isl["min"], "max": isl["max"]})
    return merged


def _existing_light_positions_q3(gltf: dict) -> list[tuple[float, float, float]]:
    pts: list[tuple[float, float, float]] = []
    for nd in gltf.get("nodes", []):
        if "KHR_lights_punctual" in nd.get("extensions", {}):
            tr = nd.get("translation", [0.0, 0.0, 0.0])
            pts.append(_gltf_pos_to_q3(float(tr[0]), float(tr[1]), float(tr[2])))
    return pts


def _near_existing_light(pos: tuple[float, float, float], existing: list[tuple[float, float, float]], thresh_u: float) -> bool:
    t2 = thresh_u * thresh_u
    px, py, pz = pos
    for ex, ey, ez in existing:
        dx, dy, dz = px - ex, py - ey, pz - ez
        if dx * dx + dy * dy + dz * dz <= t2:
            return True
    return False


def upgrade_world_fake_glow_cards(
    src_dir: Path,
    dry_run: bool = False,
    force: bool = False,
) -> dict[str, int]:
    """Strip decorative glow/flare/lightcone cards from scene.glb and replace them
    with misc_light_cone entities (entities.src) and KHR_lights_punctual lights (scene.glb).
    """
    scene_glb = src_dir / "scene.glb"
    entities_src = src_dir / "entities.src"
    if not scene_glb.is_file():
        raise FileNotFoundError(f"Missing {scene_glb}")

    gltf, bin_blob = _read_glb(scene_glb)
    extras = gltf.setdefault("asset", {}).setdefault("extras", {})
    if not force and extras.get("fx02_cards_upgraded"):
        return {"stripped_prims": 0, "cones_added": 0, "lights_added": 0, "already_upgraded": 1}

    mats = gltf.get("materials", [])
    meshes = gltf.get("meshes", [])
    nodes = gltf.get("nodes", [])

    # Map mesh_index -> node transforms (translation only if present; static worldspawn uses identity)
    mesh_to_nodes: dict[int, list[dict]] = {}
    for nd in nodes:
        if "mesh" in nd:
            mesh_to_nodes.setdefault(int(nd["mesh"]), []).append(nd)

    existing_lights = _existing_light_positions_q3(gltf)
    new_cones: list[dict[str, Any]] = []
    new_lights: list[dict[str, Any]] = []
    stripped_prims = 0

    for mi, mesh in enumerate(meshes):
        nd_list = mesh_to_nodes.get(mi, [])
        # Leave moving/bmodel submodels untouched unless explicitly worldspawn (df3_model == 0 or absent)
        if nd_list and all((nd.get("extras") or {}).get("df3_model", 0) not in (0, None) for nd in nd_list):
            continue

        offset_g = (0.0, 0.0, 0.0)
        if nd_list and "translation" in nd_list[0]:
            t = nd_list[0]["translation"]
            offset_g = (float(t[0]), float(t[1]), float(t[2]))

        kept_prims = []
        for prim in mesh.get("primitives", []):
            mat_idx = prim.get("material")
            mat_name = mats[mat_idx].get("name", "") if (mat_idx is not None and 0 <= mat_idx < len(mats)) else ""
            kind = is_fake_glow_card_material(mat_name)
            if kind is None:
                kept_prims.append(prim)
                continue

            stripped_prims += 1
            pos_acc = prim.get("attributes", {}).get("POSITION")
            if pos_acc is None:
                continue
            pts_g = _read_vec3_accessor(gltf, bin_blob, int(pos_acc))
            pts_q3 = [
                _gltf_pos_to_q3(gx + offset_g[0], gy + offset_g[1], gz + offset_g[2])
                for gx, gy, gz in pts_g
            ]
            idx_acc = prim.get("indices")
            indices = _read_indices_accessor(gltf, bin_blob, int(idx_acc)) if idx_acc is not None else None
            clusters = _extract_prim_clusters_q3(pts_q3, indices, merge_radius_u=96.0 if kind == "flare" else 160.0)
            col = infer_light_color(mat_name)

            for cl in clusters:
                bmin = cl["min"]
                bmax = cl["max"]
                cx, cy, cz = cl["center"]
                sx = max(4.0, bmax[0] - bmin[0])
                sy = max(4.0, bmax[1] - bmin[1])
                sz = max(4.0, bmax[2] - bmin[2])

                if kind == "cone":
                    length = max(32.0, min(1024.0, sz if sz >= 24.0 else max(sx, sy)))
                    top_org = (cx, cy, bmax[2] - 2.0) if sz >= 24.0 else (cx, cy, cz)
                    horiz = max(sx, sy)
                    start_r = max(4.0, min(96.0, horiz * 0.22))
                    end_r = max(start_r * 1.5, min(256.0, horiz * 0.55))
                    new_cones.append({
                        "origin": top_org,
                        "dir": (0.0, 0.0, -1.0),
                        "radius": start_r,
                        "end_radius": end_r,
                        "length": length,
                        "color": col,
                        "intensity": 0.48,
                        "dust": 0.25,
                    })
                    if not _near_existing_light(top_org, existing_lights, 80.0):
                        new_lights.append({
                            "type": "spot",
                            "origin": top_org,
                            "color": col,
                            "intensity": 35.0,
                            "range": max(192.0, length * 1.35),
                        })
                        existing_lights.append(top_org)
                else:
                    if not _near_existing_light((cx, cy, cz), existing_lights, 64.0):
                        rad = max(96.0, min(320.0, max(sx, sy, sz) * 2.5))
                        new_lights.append({
                            "type": "point",
                            "origin": (cx, cy, cz),
                            "color": col,
                            "intensity": 28.0,
                            "range": rad,
                        })
                        existing_lights.append((cx, cy, cz))

        if len(kept_prims) != len(mesh.get("primitives", [])):
            mesh["primitives"] = kept_prims

    # Detach empty meshes from scene nodes safely (without shifting remaining node indices).
    empty_meshes = {i for i, m in enumerate(meshes) if len(m.get("primitives", [])) == 0}
    if empty_meshes:
        detached_nodes = set()
        for ni, nd in enumerate(nodes):
            if nd.get("mesh") in empty_meshes:
                nd.pop("mesh", None)
                if "children" not in nd and "extensions" not in nd and "camera" not in nd:
                    detached_nodes.add(ni)
        for sc in gltf.get("scenes", []):
            if "nodes" in sc:
                sc["nodes"] = [i for i in sc["nodes"] if i not in detached_nodes]

    # Append newly synthesized KHR_lights_punctual point/spot lights.
    if new_lights:
        khr = gltf.setdefault("extensions", {}).setdefault("KHR_lights_punctual", {})
        lights_arr = khr.setdefault("lights", [])
        used = gltf.setdefault("extensionsUsed", [])
        if "KHR_lights_punctual" not in used:
            used.append("KHR_lights_punctual")
        if not gltf.get("scenes"):
            gltf["scenes"] = [{"nodes": []}]
        sc0_nodes = gltf["scenes"][0].setdefault("nodes", [])

        for lt in new_lights:
            li = len(lights_arr)
            ldef: dict[str, Any] = {
                "name": f"fx02_light_{li}",
                "type": lt["type"],
                "color": [round(c, 4) for c in lt["color"]],
                "intensity": round(float(lt["intensity"]), 4),
                "range": round(float(lt["range"]) * METRES_PER_UNIT, 4),
            }
            if lt["type"] == "spot":
                ldef["spot"] = {"innerConeAngle": 0.35, "outerConeAngle": 0.78}
            lights_arr.append(ldef)

            gx, gy, gz = _q3_pos_to_gltf(*lt["origin"])
            new_nd: dict[str, Any] = {
                "name": f"fx02_light_{li}",
                "translation": [round(gx, 6), round(gy, 6), round(gz, 6)],
                "extensions": {"KHR_lights_punctual": {"light": li}},
            }
            if lt["type"] == "spot":
                # Q3 down (0,0,-1) -> glTF -Y (0,-1,0); rotate glTF default -Z to -Y via +90 deg around X.
                new_nd["rotation"] = [0.7071068, 0.0, 0.0, 0.7071068]
            ni = len(nodes)
            nodes.append(new_nd)
            sc0_nodes.append(ni)

    if not dry_run:
        extras["fx02_cards_upgraded"] = 1
        _write_glb(scene_glb, gltf, bin_blob)

        if new_cones and entities_src.is_file():
            ent_txt = entities_src.read_text(encoding="utf-8", errors="replace")
            if ent_txt and not ent_txt.endswith("\n"):
                ent_txt += "\n"
            blocks = []
            for c in new_cones:
                ox, oy, oz = c["origin"]
                dx, dy, dz = c["dir"]
                cr, cg, cb = c["color"]
                blocks.append(
                    "{\n"
                    '"classname" "misc_light_cone"\n'
                    f'"origin" "{ox:.2f} {oy:.2f} {oz:.2f}"\n'
                    f'"dir" "{dx:.3f} {dy:.3f} {dz:.3f}"\n'
                    f'"radius" "{c["radius"]:.2f}"\n'
                    f'"end_radius" "{c["end_radius"]:.2f}"\n'
                    f'"length" "{c["length"]:.2f}"\n'
                    f'"color" "{cr:.3f} {cg:.3f} {cb:.3f}"\n'
                    f'"intensity" "{c["intensity"]:.2f}"\n'
                    f'"dust" "{c["dust"]:.2f}"\n'
                    "}\n"
                )
            tmp_ent = entities_src.with_suffix(".src.tmp")
            tmp_ent.write_text(ent_txt + "".join(blocks), encoding="utf-8")
            os.replace(tmp_ent, entities_src)

    return {
        "stripped_prims": stripped_prims,
        "cones_added": len(new_cones),
        "lights_added": len(new_lights),
    }


def run_world_cards_upgrade(data_root: Path, game: str, worlds: str, dry_run: bool, force: bool) -> dict[str, int]:
    subset = {x.strip().lower() for x in worlds.split(",") if x.strip()} if worlds else None
    games = ["ef1", "ef2"] if game == "all" else [game]
    tot = {"worlds": 0, "stripped_prims": 0, "cones_added": 0, "lights_added": 0}
    for g in games:
        lvl_src = data_root / g / "level/src"
        if not lvl_src.is_dir():
            continue
        for wd in sorted(lvl_src.iterdir()):
            if not wd.is_dir() or not (wd / "scene.glb").is_file():
                continue
            if subset and wd.name.lower() not in subset:
                continue
            res = upgrade_world_fake_glow_cards(wd, dry_run=dry_run, force=force)
            tot["worlds"] += 1
            tot["stripped_prims"] += res["stripped_prims"]
            tot["cones_added"] += res["cones_added"]
            tot["lights_added"] += res["lights_added"]
    return tot


def main() -> int:
    ap = argparse.ArgumentParser(description="FX-02 multi-layer GPU FX & static world fake-glow card upgrader")
    ap.add_argument("--mode", choices=["dffx", "world-cards", "all"], required=True)
    ap.add_argument("--game", choices=["ef1", "ef2", "all"], default="all")
    ap.add_argument("--data", default=str(DATA_ROOT))
    ap.add_argument("--worlds", default="", help="Comma-separated world IDs for --mode world-cards")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()

    data_root = Path(args.data)
    if args.mode in ("dffx", "all"):
        st = run_dffx_upgrade(data_root, args.game, args.dry_run, args.force)
        print(f"FX-02 dffx: {st}")
        if st["failed"] > 0:
            return 1
    if args.mode in ("world-cards", "all"):
        wc = run_world_cards_upgrade(data_root, args.game, args.worlds, args.dry_run, args.force)
        print(f"FX-02 world-cards: {wc}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
