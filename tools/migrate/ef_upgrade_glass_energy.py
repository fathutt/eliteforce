#!/usr/bin/env python3
"""SHD-01: Upgrade EF2 + EF1 glass materials to native DF3 PBR-60 glass and
replace legacy scrolling forcefield, shield, and transporter sprites with
procedural GPU energy shaders (energy: forcefield | shield | transporter).

Preserves gameplay surface flags (nonsolid, weaponclip, nomarks, forcefield, etc.)
and strictly touches only verified translucent glass/energy .dfm materials so
opaque walls and frames are never altered.
"""

from __future__ import annotations

import argparse
import glob
import os
import re
import sys
from pathlib import Path

DATA_ROOT = Path("/home/ivan/eliteforce/data")

# Explicit non-glass / non-energy exclusions (opaque fixtures, UI overlays, skyboxes, debris).
EXCLUDE_SUBSTRINGS = (
    "icon", "sysimg", "menu/", "lcars/", "sprites/", "crosshair",
    "frame", "trim", "sill", "windowtext", "broken", "crack", "shard", "chunk", "glchunk",
    "opaque", "panel", "door_transporter", "pickup", "display", "brace", "rune",
    "atmosphere", "clouds", "screen", "armor", "emitter", "_off", "_env", "shorted", "skybox",
    "tanktread", "_light", "light_", "button", "switch",
)

TRANSPORTER_EXACT = {
    "transport.dfm": ((0.52, 0.80, 1.00), (1.00, 0.88, 0.56)),          # Federation gold-blue
    "transport-borg.dfm": ((0.14, 1.00, 0.34), (0.76, 1.00, 0.82)),     # Borg emerald
    "transport-romulan.dfm": ((0.16, 0.92, 0.48), (0.78, 1.00, 0.86)),  # Romulan viridian
    "transport-idryll.dfm": ((0.96, 0.68, 0.20), (0.82, 0.54, 1.00)),   # Idryll gold-violet
}

FORCEFIELD_KEYS = (
    "forcefield", "borgfield", "energybarrier", "energy_barrier",
    "purpff", "ffwhite", "ffblue", "ffred", "ffgreen", "ffyellow", "ffglow",
    "static2", "static_yellow", "portshieldstatic",
)

SHIELD_KEYS = ("shield", "buckler")

GLASS_KEYS = (
    "glass", "window", "viewport", "visor", "windshield", "canopy",
    "capsul_glass", "capsule_glas", "flesh_glass",
)


def extract_surface_parms(txt: str) -> list[str]:
    parms: list[str] = []
    for m in re.finditer(r"^\s*surface\s*:\s*(.+)$", txt, re.M | re.I):
        for tok in re.split(r"[,\s]+", m.group(1).strip()):
            t = tok.strip().lower()
            if t and t not in parms:
                parms.append(t)
    if "trans" not in parms:
        parms.insert(0, "trans")
    if "nolightmap" not in parms:
        parms.append("nolightmap")
    return parms


def extract_normal_map(txt: str) -> str | None:
    m = re.search(r"^\s*normal\s*:\s*(\S+)", txt, re.M | re.I)
    return m.group(1).strip() if m else None


def is_translucent_dfm(txt: str) -> bool:
    tlow = txt.lower()
    if "glass: yes" in tlow or "energy:" in tlow:
        return True
    st0 = tlow.split("stage1")[0]
    if "blend:" in st0 or "translucent: yes" in tlow:
        return True
    if re.search(r"\btrans\b", tlow) and ("surface:" in tlow or "surfaceparm" in tlow):
        return True
    return False


def format_vec3(v: tuple[float, float, float]) -> str:
    return f"({v[0]:.2f}, {v[1]:.2f}, {v[2]:.2f})"


def build_glass_dfm(rel: str, txt: str) -> str:
    low = rel.lower()
    surf = extract_surface_parms(txt)
    norm = extract_normal_map(txt)

    # Biome / role presets tuned for PBR-60 glass.
    if "visor" in low or "monocle" in low or "spacesuit" in low:
        ior, thick, rough, fres, opac, spec = 1.54, 1.6, 0.05, 1.20, 0.26, 1.40
        if "blue" in low:
            tint = (0.72, 0.88, 1.00)
        elif "red" in low:
            tint = (1.00, 0.72, 0.70)
        elif "rebel" in low or "drull" in low:
            tint = (1.00, 0.86, 0.62)
        else:
            tint = (0.88, 0.94, 0.98)
    elif "teal-glass" in low or "green-glass" in low:
        ior, thick, rough, fres, opac, spec = 1.52, 2.6, 0.045, 1.10, 0.24, 1.25
        tint = (0.68, 0.95, 0.90)
    elif any(k in low for k in ("forge/", "flesh_glass", "capsul")):
        ior, thick, rough, fres, opac, spec = 1.53, 3.2, 0.14, 1.05, 0.24, 1.10
        tint = (0.94, 0.84, 0.74)
    elif any(k in low for k in ("attrexian", "drull", "scavenger", "bar-", "hypospray", "health", "tetryon")):
        ior, thick, rough, fres, opac, spec = 1.52, 2.8, 0.10, 1.08, 0.20, 1.18
        tint = (0.86, 0.93, 0.96)
    else:
        # Federation / Enterprise-E / Voyager / Starfleet clear architectural glass.
        ior, thick, rough, fres, opac, spec = 1.50, 2.2, 0.035, 1.05, 0.14, 1.25
        tint = (0.88, 0.96, 1.00)

    lines = [
        "@version 2",
        "@kind dfm",
        f"# SHD-01: DF3 PBR-60 physical glass ({rel})",
        "material {",
        f"  surface: {', '.join(surf)}",
        "  cull: none",
        "  glass: yes",
        f"  glass_ior: {ior:.2f}",
        f"  glass_thickness: {thick:.2f}",
        f"  glass_roughness: {rough:.3f}",
        f"  glass_fresnel: {fres:.2f}",
        f"  glass_opacity: {opac:.2f}",
        f"  glass_specular: {spec:.2f}",
        f"  glass_tint: {format_vec3(tint)}",
    ]
    if norm:
        lines.append(f"  normal: {norm}")
    lines.append("}")
    return "\n".join(lines) + "\n"


def build_energy_dfm(rel: str, txt: str, kind: str) -> str:
    low = rel.lower()
    surf = extract_surface_parms(txt)

    if kind == "transporter":
        color, accent = TRANSPORTER_EXACT.get(low, ((0.52, 0.80, 1.00), (1.00, 0.88, 0.56)))
        scale, speed, fres, inten, edge, dist, opac = 22.0, 2.4, 1.8, 3.2, 14.0, 1.4, 0.42
    elif kind == "forcefield":
        scale, speed, fres, inten, edge, dist, opac = 10.0, 1.15, 2.2, 2.2, 20.0, 1.1, 0.22
        if any(k in low for k in ("borgfield", "ffgreen", "static2")):
            color, accent = (0.14, 1.00, 0.34), (0.72, 1.00, 0.78)
            scale, speed, inten = 12.0, 1.35, 2.5
        elif any(k in low for k in ("ffred", "forcefield-red")):
            color, accent = (1.00, 0.18, 0.14), (1.00, 0.72, 0.50)
        elif any(k in low for k in ("ffyellow", "static_yellow")):
            color, accent = (1.00, 0.74, 0.14), (1.00, 0.94, 0.64)
        elif "purpff" in low:
            color, accent = (0.68, 0.24, 1.00), (0.92, 0.74, 1.00)
        elif "ffwhite" in low or "ffglow" in low:
            color, accent = (0.82, 0.90, 1.00), (1.00, 0.98, 0.90)
        else:
            # Federation / Dreadnought / Captain Proton blue containment forcefield.
            color, accent = (0.16, 0.65, 1.00), (0.72, 0.94, 1.00)
    else:
        # kind == "shield"
        scale, speed, fres, inten, edge, dist, opac = 16.0, 1.6, 2.6, 2.6, 10.0, 0.8, 0.14
        if "borg" in low:
            color, accent = (0.14, 1.00, 0.34), (0.76, 1.00, 0.82)
            inten = 2.9
        elif any(k in low for k in ("red", "pain", "hirogen", "strength")):
            color, accent = (1.00, 0.24, 0.16), (1.00, 0.76, 0.52)
        elif any(k in low for k in ("drull", "buckler", "staff", "speed")):
            color, accent = (1.00, 0.72, 0.18), (1.00, 0.94, 0.68)
        elif "regen" in low:
            color, accent = (0.20, 0.96, 0.48), (0.78, 1.00, 0.86)
        elif "invisible" in low:
            color, accent = (0.64, 0.74, 0.96), (0.90, 0.96, 1.00)
            opac, inten = 0.08, 1.4
        else:
            color, accent = (0.22, 0.78, 1.00), (0.82, 0.96, 1.00)

    lines = [
        "@version 2",
        "@kind dfm",
        f"# SHD-01: GPU procedural {kind} shader ({rel})",
        "material {",
        f"  surface: {', '.join(surf)}",
        "  cull: none",
        f"  energy: {kind}",
        f"  energy_color: {format_vec3(color)}",
        f"  energy_accent: {format_vec3(accent)}",
        f"  energy_scale: {scale:.2f}",
        f"  energy_speed: {speed:.2f}",
        f"  energy_fresnel: {fres:.2f}",
        f"  energy_intensity: {inten:.2f}",
        f"  energy_edge: {edge:.2f}",
        f"  energy_distortion: {dist:.2f}",
        f"  energy_opacity: {opac:.2f}",
        "}",
    ]
    return "\n".join(lines) + "\n"


def classify(rel: str, txt: str) -> str | None:
    low = rel.lower()
    if low in TRANSPORTER_EXACT:
        return "transporter"
    if any(b in low for b in EXCLUDE_SUBSTRINGS):
        return None
    if not is_translucent_dfm(txt):
        return None
    if any(k in low for k in FORCEFIELD_KEYS):
        return "forcefield"
    if any(k in low for k in SHIELD_KEYS):
        return "shield"
    if any(k in low for k in GLASS_KEYS):
        return "glass"
    return None


def main() -> int:
    ap = argparse.ArgumentParser(description="SHD-01: Upgrade glass and energy materials for EF2 + EF1.")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    for game in ("ef2", "ef1"):
        root = DATA_ROOT / game
        counts = {"glass": 0, "forcefield": 0, "shield": 0, "transporter": 0}
        for p_str in sorted(glob.glob(str(root / "**" / "*.dfm"), recursive=True)):
            p = Path(p_str)
            rel = p.relative_to(root).as_posix()
            txt = p.read_text(encoding="utf-8", errors="replace")
            kind = classify(rel, txt)
            if not kind:
                continue
            new_txt = build_glass_dfm(rel, txt) if kind == "glass" else build_energy_dfm(rel, txt, kind)
            if not args.dry_run:
                p.write_text(new_txt, encoding="utf-8")
            counts[kind] += 1
        print(f"SHD-01 [{game}]: glass={counts['glass']} forcefield={counts['forcefield']} "
              f"shield={counts['shield']} transporter={counts['transporter']} "
              f"(total={sum(counts.values())})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
