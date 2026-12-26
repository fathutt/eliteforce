#!/usr/bin/env python3
"""Extract deterministic ground-truth reference baselines from retail EF2 and EF1 PK3s.

Outputs JSON manifests under tools/verify/baselines/ covering:
- Single-player map inventories and level-to-level transition graphs
- UI menu screens and button/flow inventories
- EF2 TIKI client FX verb/keyword vocabulary and cutscene (.cin) inventory
- EF1 ICARUS (.ibi) script inventory and animation/camera/sound references
"""

from __future__ import annotations

import argparse
import glob
import json
import os
import re
import struct
import sys
import zipfile
from collections import Counter


def iter_pk3_files(retail_dir: str, skip_names: set[str] | None = None):
    skip = {s.lower() for s in (skip_names or set())}
    seen: dict[str, tuple[str, str]] = {}
    for pk3 in sorted(glob.glob(os.path.join(retail_dir, "*.pk3"))):
        if os.path.basename(pk3).lower() in skip:
            continue
        with zipfile.ZipFile(pk3) as z:
            for name in z.namelist():
                if not name.endswith("/"):
                    seen[name.lower()] = (pk3, name)
    return seen


def read_bsp_entities(data: bytes) -> str:
    if len(data) < 20:
        return ""
    magic = data[:4]
    if magic == b"EF2!":
        # EF2 BSP v20: magic(4) ver(4) checksum(4) lumps[29] of (len, off) or (off, len)
        # Lump 0 is shaders or entities; check lump 14 (entities in EF2) or scan for classname.
        for lump_idx in (14, 0, 13, 15):
            if 12 + (lump_idx + 1) * 8 <= len(data):
                a, b = struct.unpack_from("<II", data, 12 + lump_idx * 8)
                for off, ln in ((a, b), (b, a)):
                    if 0 < ln < 4_000_000 and off + ln <= len(data):
                        chunk = data[off : off + ln]
                        if b'"classname"' in chunk:
                            return chunk.decode("latin-1", errors="replace")
    elif magic == b"IBSP":
        # Q3/EF1 IBSP v46: magic(4) ver(4) lumps[17] of (off, len), lump 0 = entities
        off, ln = struct.unpack_from("<II", data, 8)
        if 0 < ln < 4_000_000 and off + ln <= len(data):
            return data[off : off + ln].decode("latin-1", errors="replace")
    return ""


def parse_entity_blocks(ent_text: str) -> list[dict[str, str]]:
    blocks: list[dict[str, str]] = []
    for m in re.finditer(r"\{([^{}]*)\}", ent_text):
        kv: dict[str, str] = {}
        for km in re.finditer(r'"([^"]+)"\s+"([^"]*)"', m.group(1)):
            kv[km.group(1).lower()] = km.group(2)
        if kv:
            blocks.append(kv)
    return blocks


def extract_ef2_baseline(retail_dir: str) -> dict:
    index = iter_pk3_files(retail_dir)
    zcache: dict[str, zipfile.ZipFile] = {}

    def read_entry(low: str) -> bytes:
        pk3, orig = index[low]
        z = zcache.get(pk3)
        if z is None:
            z = zipfile.ZipFile(pk3)
            zcache[pk3] = z
        return z.read(orig)

    maps: list[str] = []
    transitions: dict[str, list[str]] = {}
    map_class_counts: Counter[str] = Counter()
    scr_map_jumps: dict[str, list[str]] = {}
    cins: list[str] = []
    ui_screens: dict[str, list[str]] = {}
    tiki_client_verbs: Counter[str] = Counter()
    tiki_anim_verbs: Counter[str] = Counter()
    tiki_display_effects: Counter[str] = Counter()
    weapon_tiks: list[str] = []

    try:
        for low in sorted(index.keys()):
            if low.startswith("maps/") and low.endswith(".bsp"):
                rel = low[5:-4]
                if rel.startswith(("dm_", "hm_", "ctf_", "test")):
                    continue
                maps.append(rel)
                ent_text = read_bsp_entities(read_entry(low))
                ents = parse_entity_blocks(ent_text)
                nexts: set[str] = set()
                for e in ents:
                    cn = e.get("classname", "")
                    if cn:
                        map_class_counts[cn] += 1
                    for k in ("map", "nextmap", "targetmap", "changemap"):
                        val = e.get(k, "").strip()
                        if val:
                            val = val.split("$")[0].split()[0].lower()
                            if val.startswith("maps/"):
                                val = val[5:]
                            if val.endswith(".bsp"):
                                val = val[:-4]
                            if val and val != rel:
                                nexts.add(val)
                if nexts:
                    transitions[rel] = sorted(nexts)

            elif low.startswith("maps/") and low.endswith(".scr"):
                rel = low[5:-4]
                txt = read_entry(low).decode("latin-1", errors="replace")
                jumps: set[str] = set()
                for m in re.finditer(r'\b(?:stuffcmd|map)\s*\(\s*"(?:map\s+)?([a-z0-9_\-/]+)', txt, re.I):
                    t = m.group(1).lower()
                    if t != rel:
                        jumps.add(t)
                for m in re.finditer(r'displayeffect\s*\(\s*"([^"]+)"', txt, re.I):
                    tiki_display_effects[m.group(1)] += 1
                if jumps:
                    scr_map_jumps[rel] = sorted(jumps)

            elif low.startswith("cins/") and low.endswith(".cin"):
                cins.append(low)

            elif low.startswith("ui/") and low.endswith(".urc"):
                txt = read_entry(low).decode("latin-1", errors="replace")
                cmds = sorted(set(re.findall(r'stuffcommand\s+"([^"]+)"', txt, re.I)))
                ui_screens[low] = cmds

            elif low.startswith("models/") and low.endswith(".tik"):
                if "weapons/" in low or "viewmodel-" in low:
                    weapon_tiks.append(low)
                txt = read_entry(low).decode("latin-1", errors="replace")
                in_client = False
                in_anim = False
                brace_depth = 0
                block_depth = 0
                for raw_line in txt.splitlines():
                    line = raw_line.split("//", 1)[0].strip()
                    if not line:
                        continue
                    low_l = line.lower()
                    if low_l == "client":
                        in_client = True
                        block_depth = brace_depth
                        continue
                    if low_l == "animations":
                        in_anim = True
                        in_client = False
                        continue
                    opens = line.count("{")
                    closes = line.count("}")
                    brace_depth += opens - closes
                    if in_client and brace_depth <= block_depth and closes > 0:
                        in_client = False
                        continue
                    toks = line.replace("{", " ").replace("}", " ").split()
                    if not toks:
                        continue
                    if in_client:
                        verb = toks[0].lower()
                        if verb in ("entry", "exit", "every", "first", "last") or verb.isdigit():
                            if len(toks) >= 2:
                                verb = toks[1].lower()
                        if verb not in ("{", "}", "(", ")", "client", "server", "init", "cache", "aliascache") and not verb.isdigit():
                            tiki_client_verbs[verb] += 1
                    elif in_anim and len(toks) >= 2 and toks[0].lower() in ("entry", "exit", "every", "first", "last", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9"):
                        verb = toks[1].lower()
                        if verb.isalpha() or "_" in verb:
                            tiki_anim_verbs[verb] += 1
    finally:
        for z in zcache.values():
            z.close()

    for m, j in scr_map_jumps.items():
        merged = set(transitions.get(m, [])) | set(j)
        if merged:
            transitions[m] = sorted(merged)

    return {
        "game": "ef2",
        "sp_map_count": len(maps),
        "sp_maps": maps,
        "transitions": transitions,
        "cin_count": len(cins),
        "cins": cins,
        "ui_screen_count": len(ui_screens),
        "ui_screens": ui_screens,
        "weapon_tik_count": len(weapon_tiks),
        "weapon_tiks": weapon_tiks,
        "top_tiki_client_verbs": tiki_client_verbs.most_common(60),
        "top_tiki_anim_verbs": tiki_anim_verbs.most_common(60),
        "display_effects": tiki_display_effects.most_common(40),
        "top_entity_classes": map_class_counts.most_common(40),
    }


def extract_ef1_baseline(retail_dir: str) -> dict:
    index = iter_pk3_files(retail_dir, skip_names={"rusef.pk3"})
    zcache: dict[str, zipfile.ZipFile] = {}

    def read_entry(low: str) -> bytes:
        pk3, orig = index[low]
        z = zcache.get(pk3)
        if z is None:
            z = zipfile.ZipFile(pk3)
            zcache[pk3] = z
        return z.read(orig)

    maps: list[str] = []
    tour_maps: list[str] = []
    transitions: dict[str, list[str]] = {}
    ibi_files: list[str] = []
    ibi_strings: Counter[str] = Counter()
    video_biks: list[str] = []
    map_class_counts: Counter[str] = Counter()

    try:
        for low in sorted(index.keys()):
            if low.startswith("maps/") and low.endswith(".bsp"):
                rel = low[5:-4]
                if rel.startswith(("hm_", "ctf_", "dm_", "holo_")):
                    continue
                if rel.startswith("tour/"):
                    tour_maps.append(rel)
                else:
                    maps.append(rel)
                ent_text = read_bsp_entities(read_entry(low))
                ents = parse_entity_blocks(ent_text)
                nexts: set[str] = set()
                for e in ents:
                    cn = e.get("classname", "")
                    if cn:
                        map_class_counts[cn] += 1
                    for k in ("map", "nextmap", "targetmap", "changemap"):
                        val = e.get(k, "").strip().lower()
                        if val.startswith("maps/"):
                            val = val[5:]
                        if val.endswith(".bsp"):
                            val = val[:-4]
                        if val and val != rel:
                            nexts.add(val)
                if nexts:
                    transitions[rel] = sorted(nexts)

            elif low.endswith(".ibi"):
                ibi_files.append(low)
                raw = read_entry(low)
                for tok in re.findall(rb"[A-Za-z_][A-Za-z0-9_/\.-]{2,48}", raw):
                    s = tok.decode("ascii", errors="ignore")
                    if s.startswith(("SET_", "BOTH_", "TORSO_", "LEGS_", "FACE_", "Q_", "BS_", "CAMERA_", "PAN", "MOVE", "ZOOM")):
                        ibi_strings[s] += 1

            elif low.startswith("video/") and low.endswith(".bik"):
                video_biks.append(low)
    finally:
        for z in zcache.values():
            z.close()

    return {
        "game": "ef1",
        "sp_map_count": len(maps),
        "sp_maps": maps,
        "tour_map_count": len(tour_maps),
        "tour_maps": tour_maps,
        "transitions": transitions,
        "ibi_script_count": len(ibi_files),
        "video_biks": video_biks,
        "top_ibi_tokens": ibi_strings.most_common(80),
        "top_entity_classes": map_class_counts.most_common(40),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate retail EF2 & EF1 ground-truth reference baselines.")
    ap.add_argument("--ef2-retail", default="/mnt/f/eliteforce/retail/ef2/base")
    ap.add_argument("--ef1-retail", default="/mnt/f/eliteforce/retail/ef1/BaseEF")
    ap.add_argument("--out-dir", default="/home/ivan/eliteforce/repo/tools/verify/baselines")
    args = ap.parse_args()

    os.makedirs(args.out_dir, exist_ok=True)
    ef2 = extract_ef2_baseline(args.ef2_retail)
    ef1 = extract_ef1_baseline(args.ef1_retail)

    p2 = os.path.join(args.out_dir, "ef2_retail_baseline.json")
    p1 = os.path.join(args.out_dir, "ef1_retail_baseline.json")
    with open(p2, "w", encoding="utf-8") as f:
        json.dump(ef2, f, indent=2)
    with open(p1, "w", encoding="utf-8") as f:
        json.dump(ef1, f, indent=2)

    print(
        f"EF2 retail baseline: {ef2['sp_map_count']} SP maps, {ef2['cin_count']} .cin, "
        f"{ef2['ui_screen_count']} .urc screens, {ef2['weapon_tik_count']} weapon tiks -> {p2}"
    )
    print(f"  top EF2 client FX verbs: {ef2['top_tiki_client_verbs'][:18]}")
    print(f"  top EF2 anim FX verbs:   {ef2['top_tiki_anim_verbs'][:18]}")
    print(f"  EF2 displayEffects:      {ef2['display_effects'][:12]}")
    print(
        f"EF1 retail baseline: {ef1['sp_map_count']} SP maps, {ef1['tour_map_count']} tour maps, "
        f"{ef1['ibi_script_count']} .ibi scripts, {len(ef1['video_biks'])} .bik videos -> {p1}"
    )
    print(f"  top EF1 IBI SET_*/ANIM tokens: {ef1['top_ibi_tokens'][:24]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
