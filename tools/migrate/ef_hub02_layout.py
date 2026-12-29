#!/usr/bin/env python3
"""HUB-02: Canonical MSD 3D layout, sky/prop stripper, 3-layer connected network,
outer hull, zoned lightgrid/annex tagging, and HUB-03/HOLO-01 rebind generator
for uss_voyager (EF1 @ 1.45x) and uss_enterprise_e (EF2 @ 1.0x).
"""

from __future__ import annotations

import argparse
import json
import math
import re
import struct
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path("/home/ivan/eliteforce/repo")
GROUPS_JSON = REPO_ROOT / "tools/migrate/ef_stitch_groups.json"
METRES_PER_UNIT = 0.0254
SURF_SKY = 0x2000
SURF_NODRAW = 0x200000
CONTENTS_SOLID = 0x1
CONTENTS_TRIGGER = 0x400
CONTENTS_LADDER = 0x2000

SKY_MAT_TOKENS = (
    "skyportal",
    "/sky/",
    "skies/",
    "stars_bk",
    "junk_sky",
    "sky_plainwash",
    "sky_ozproton",
    "sky_red",
    "blue_sky_sunlight",
    "sf_acadamy/sky_shuttle1",
    "models/sky/",
)

EXTERIOR_PROP_MODEL_TOKENS = (
    "vehicle/voyager",
    "vehicle/enterprise-e",
    "vehicle/dallas",
)

# Canonical MSD specifications for both ship hubs (EF2 ~50 u/m scale).
DEFAULT_MSD_SPECS = {
    "uss_voyager": {
        "shipClass": "intrepid",
        "hullDimensions": (17200.0, 6650.0, 3200.0),
        "deckSpacing": 216.0,
        "deckCount": 15,
        "hullModel": "vehicle/voyager",
        "scale": 1.45,
        "parts": {
            "tour/deck01": {"deck": 1, "zone": "saucer_crown", "annex": False},
            "tour/deck02": {"deck": 2, "zone": "saucer_fwd", "annex": False},
            "tour/deck03": {"deck": 3, "zone": "saucer_mid", "annex": False},
            "tour/deck04": {"deck": 4, "zone": "saucer_port", "annex": False},
            "tour/deck05": {"deck": 5, "zone": "saucer_starboard", "annex": False},
            "tour/deck08": {"deck": 8, "zone": "saucer_aft_lower", "annex": False},
            "tour/deck09": {"deck": 9, "zone": "saucer_aft_lower", "annex": False},
            "tour/deck10": {"deck": 10, "zone": "shuttlebay_neck", "annex": False},
            "tour/deck11": {"deck": 11, "zone": "engineering_aft", "annex": False},
            "tour/deck15": {"deck": 15, "zone": "secondary_ventral", "annex": False},
            "_brig": {"deck": 9, "zone": "security_bay", "annex": False},
            "_holodeck_proton": {"deck": 4, "zone": "holodeck_annex", "annex": True},
            "_holodeck_proton2": {"deck": 4, "zone": "holodeck_annex", "annex": True},
            "_holodeck_firingrange": {"deck": 4, "zone": "holodeck_annex", "annex": True},
            "_holodeck_camelot": {"deck": 4, "zone": "holodeck_annex", "annex": True},
            "_holodeck_highnoon": {"deck": 4, "zone": "holodeck_annex", "annex": True},
            "_holodeck_garden": {"deck": 4, "zone": "holodeck_annex", "annex": True},
            "_holodeck_temple": {"deck": 4, "zone": "holodeck_annex", "annex": True},
            "_holodeck_warlord": {"deck": 4, "zone": "holodeck_annex", "annex": True},
            "_holodeck_minigame": {"deck": 4, "zone": "holodeck_annex", "annex": True},
        },
    },
    "uss_enterprise_e": {
        "shipClass": "sovereign",
        "hullDimensions": (34250.0, 12500.0, 4400.0),
        "deckSpacing": 192.0,
        "deckCount": 24,
        "hullModel": "vehicle/enterprise-e-01",
        "scale": 1.0,
        "parts": {
            "ent-deck1_bridge": {"deck": 1, "zone": "saucer_crown", "annex": False},
            "ent-deck7a": {"deck": 7, "zone": "saucer_bow", "annex": False},
            "ent-deck7b": {"deck": 7, "zone": "saucer_port", "annex": False},
            "ent-deck7c": {"deck": 7, "zone": "saucer_starboard", "annex": False},
            "ent-deck8": {"deck": 8, "zone": "saucer_mid_aft", "annex": False},
            "ent-deck11": {"deck": 11, "zone": "aft_neck", "annex": False},
            "ent-deck16_engineering": {"deck": 16, "zone": "engineering_aft", "annex": False},
            "ent-training1": {"deck": 8, "zone": "holodeck_annex", "annex": True},
            "ent-training2": {"deck": 8, "zone": "holodeck_annex", "annex": True},
            "ent-training3": {"deck": 8, "zone": "holodeck_annex", "annex": True},
            "ent-training4": {"deck": 8, "zone": "holodeck_annex", "annex": True},
        },
    },
}


def load_msd_spec(world_id: str, groups_json: Path = GROUPS_JSON) -> dict:
    if groups_json.is_file():
        data = json.loads(groups_json.read_text(encoding="utf-8"))
        for g in ("ef1", "ef2"):
            for grp in data.get(g, []):
                if grp.get("id") == world_id and "msd" in grp:
                    return grp["msd"]
    if world_id not in DEFAULT_MSD_SPECS:
        raise KeyError(f"No MSD spec for world '{world_id}'")
    return DEFAULT_MSD_SPECS[world_id]


def is_sky_material(mat_name: str, surface_flags: int = 0) -> bool:
    if (surface_flags & SURF_SKY) != 0:
        return True
    low = mat_name.replace("\\", "/").lower()
    return any(tok in low for tok in SKY_MAT_TOKENS)


def aabbs_overlap(
    a_min: tuple[float, float, float],
    a_max: tuple[float, float, float],
    b_min: tuple[float, float, float],
    b_max: tuple[float, float, float],
    pad: float = 0.0,
) -> bool:
    return (
        a_min[0] < (b_max[0] + pad)
        and (a_max[0] + pad) > b_min[0]
        and a_min[1] < (b_max[1] + pad)
        and (a_max[1] + pad) > b_min[1]
        and a_min[2] < (b_max[2] + pad)
        and (a_max[2] + pad) > b_min[2]
    )


def _zone_target_xy(
    zone: str,
    anchor_x: float,
    anchor_y: float,
    hull_len: float,
    hull_width: float,
) -> tuple[float, float, float, float]:
    """Return (target_cx, target_cy, nudge_dx, nudge_dy) in canonical ship frame (+X bow, +Y port)."""
    saucer_r = hull_width * 0.44
    if zone == "saucer_crown":
        return anchor_x, anchor_y, 0.0, 0.0
    if zone == "saucer_bow":
        return anchor_x + saucer_r * 0.42, anchor_y, 1.0, 0.0
    if zone == "saucer_fwd":
        return anchor_x + saucer_r * 0.18, anchor_y, 0.8, 0.35
    if zone == "saucer_mid":
        return anchor_x - saucer_r * 0.08, anchor_y, -0.4, 0.85
    if zone == "saucer_port":
        return anchor_x - saucer_r * 0.05, anchor_y + saucer_r * 0.56, 0.0, 1.0
    if zone == "saucer_starboard":
        return anchor_x - saucer_r * 0.05, anchor_y - saucer_r * 0.56, 0.0, -1.0
    if zone == "saucer_mid_aft":
        return anchor_x - saucer_r * 0.35, anchor_y, -0.8, -0.5
    if zone == "saucer_aft_lower":
        return anchor_x - saucer_r * 0.48, anchor_y, -0.9, 0.4
    if zone == "security_bay":
        return anchor_x - saucer_r * 0.45, anchor_y - saucer_r * 0.42, -0.5, -1.0
    if zone == "shuttlebay_neck":
        return anchor_x - hull_len * 0.24, anchor_y, -1.0, 0.2
    if zone == "aft_neck":
        return anchor_x - hull_len * 0.26, anchor_y, -1.0, 0.0
    if zone == "engineering_aft":
        return anchor_x - hull_len * 0.38, anchor_y, -1.0, 0.0
    if zone == "secondary_ventral":
        return anchor_x - hull_len * 0.34, anchor_y, -1.0, -0.4
    return anchor_x, anchor_y, 0.0, 1.0


def compute_canonical_msd_layout(
    world_id: str,
    parts_local: list[dict],
    groups_json: Path = GROUPS_JSON,
    pad: float = 96.0,
) -> dict:
    """Compute canonical EF2-scale MSD transforms, AABBs, outer hull bounds, and lightgrid bounds.

    Each item in parts_local must provide:
      index: int
      map: str
      localMins: [x, y, z]  (stripped interior bounds already at target scale)
      localMaxs: [x, y, z]
      localEntry: [x, y, z] (entry floor position already at target scale)
    """
    spec = load_msd_spec(world_id, groups_json)
    hull_len, hull_width, hull_height = [float(v) for v in spec["hullDimensions"]]
    dz = float(spec["deckSpacing"])
    deck_count = int(spec["deckCount"])
    part_specs = spec["parts"]

    if not parts_local:
        raise ValueError("compute_canonical_msd_layout: empty parts list")

    p0 = parts_local[0]
    p0_min = tuple(float(v) for v in p0["localMins"])
    p0_max = tuple(float(v) for v in p0["localMaxs"])
    p0_entry = tuple(float(v) for v in p0["localEntry"])

    # Anchor Deck 1 (part 0) at offset (0, 0, 0) so Bridge coordinates & HUB-03 spawns stay intact.
    anchor_x = 0.5 * (p0_min[0] + p0_max[0])
    anchor_y = 0.5 * (p0_min[1] + p0_max[1])
    z_deck1 = p0_entry[2]

    # Ship hull envelope centered around Bridge dorsal saucer crown (Bridge sits slightly fwd of saucer center).
    ship_center_x = anchor_x - hull_len * 0.14
    ship_center_y = anchor_y
    hull_min = (
        ship_center_x - hull_len * 0.5,
        ship_center_y - hull_width * 0.5,
        z_deck1 - (deck_count - 1) * dz - 384.0,
    )
    hull_max = (
        ship_center_x + hull_len * 0.5,
        ship_center_y + hull_width * 0.5,
        z_deck1 + 320.0,
    )

    placed_decks: list[dict] = []
    placed_boxes: list[tuple[tuple[float, float, float], tuple[float, float, float]]] = []
    annex_parts: list[dict] = []

    def deck_z(deck_num: int) -> float:
        return z_deck1 - float(deck_num - 1) * dz

    # Place Deck 1 first at (0,0,0), then remaining interior decks sorted by deck number.
    interior_inputs = []
    annex_inputs = []
    for p in parts_local:
        pspec = part_specs.get(p["map"], {"deck": 1, "zone": "saucer_mid", "annex": False})
        item = dict(p)
        item["deck"] = int(pspec["deck"])
        item["zone"] = str(pspec["zone"])
        item["annex"] = bool(pspec.get("annex", False))
        if item["annex"]:
            annex_inputs.append(item)
        else:
            interior_inputs.append(item)

    interior_inputs.sort(key=lambda x: (0 if int(x["index"]) == 0 else 1, x["deck"], int(x["index"])))

    for item in interior_inputs:
        idx = int(item["index"])
        lmin = tuple(float(v) for v in item["localMins"])
        lmax = tuple(float(v) for v in item["localMaxs"])
        lent = tuple(float(v) for v in item["localEntry"])
        lcx = 0.5 * (lmin[0] + lmax[0])
        lcy = 0.5 * (lmin[1] + lmax[1])

        if idx == 0:
            off = (0.0, 0.0, 0.0)
            wmin = lmin
            wmax = lmax
        else:
            target_z = deck_z(item["deck"])
            off_z = target_z - lent[2]
            tcx, tcy, ndx, ndy = _zone_target_xy(item["zone"], anchor_x, anchor_y, hull_len, hull_width)
            base_ox = tcx - lcx
            base_oy = tcy - lcy

            # Search outward along zone direction and spiral rings to guarantee 0 3D AABB overlaps
            # while keeping interior decks inside the ship hull footprint.
            chosen = None
            nudge_len = math.hypot(ndx, ndy)
            ux = ndx / nudge_len if nudge_len > 1e-6 else 1.0
            uy = ndy / nudge_len if nudge_len > 1e-6 else 0.0
            px, py = -uy, ux

            candidates: list[tuple[float, float]] = [(0.0, 0.0)]
            for step in range(1, 48):
                d = step * 320.0
                candidates.append((ux * d, uy * d))
                for lat in (-1, 1, -2, 2, -3, 3):
                    candidates.append((ux * d + px * (lat * 480.0), uy * d + py * (lat * 480.0)))
                    candidates.append((px * (lat * 480.0) + ux * (d * 0.5), py * (lat * 480.0) + uy * (d * 0.5)))

            best_dist = float("inf")
            for dx_c, dy_c in candidates:
                ox = base_ox + dx_c
                oy = base_oy + dy_c
                cmin = (lmin[0] + ox, lmin[1] + oy, lmin[2] + off_z)
                cmax = (lmax[0] + ox, lmax[1] + oy, lmax[2] + off_z)
                if any(aabbs_overlap(cmin, cmax, bmin, bmax, pad) for bmin, bmax in placed_boxes):
                    continue
                dist = dx_c * dx_c + dy_c * dy_c
                if dist < best_dist:
                    best_dist = dist
                    chosen = (ox, oy, off_z)
                    break

            if chosen is None:
                raise RuntimeError(f"Failed to place hub deck '{item['map']}' without 3D overlap")

            off = chosen
            wmin = (lmin[0] + off[0], lmin[1] + off[1], lmin[2] + off[2])
            wmax = (lmax[0] + off[0], lmax[1] + off[1], lmax[2] + off[2])

        placed_boxes.append((wmin, wmax))
        w_entry = (lentry_x := lent[0] + off[0], lent[1] + off[1], lent[2] + off[2])
        placed_decks.append({
            "index": idx,
            "map": item["map"],
            "deck": item["deck"],
            "zone": item["zone"],
            "is_holodeck_annex": 0,
            "offset": [round(off[0], 3), round(off[1], 3), round(off[2], 3)],
            "worldMins": [round(wmin[0], 3), round(wmin[1], 3), round(wmin[2], 3)],
            "worldMaxs": [round(wmax[0], 3), round(wmax[1], 3), round(wmax[2], 3)],
            "entryOrigin": [round(w_entry[0], 3), round(w_entry[1], 3), round(w_entry[2], 3)],
        })

    # Compute ship-interior union bounds + canonical hull bounds (tight lightgrid envelope).
    int_min = [
        min(d["worldMins"][a] for d in placed_decks)
        for a in range(3)
    ]
    int_max = [
        max(d["worldMaxs"][a] for d in placed_decks)
        for a in range(3)
    ]
    lg_min = [round(min(hull_min[a], int_min[a] - 128.0), 2) for a in range(3)]
    lg_max = [round(max(hull_max[a], int_max[a] + 128.0), 2) for a in range(3)]

    # Place isolated holodeck annexes cleanly outside exterior ship sightlines (far starboard/below).
    annex_inputs.sort(key=lambda x: int(x["index"]))
    cols = max(1, math.ceil(math.sqrt(len(annex_inputs)))) if annex_inputs else 1
    annex_start_x = lg_min[0]
    annex_cur_x = annex_start_x
    annex_cur_y = lg_min[1] - 4096.0
    annex_row_min_y = annex_cur_y
    annex_z = deck_z(4 if world_id == "uss_voyager" else 8)
    annex_pad = 512.0

    for k, item in enumerate(annex_inputs):
        idx = int(item["index"])
        lmin = tuple(float(v) for v in item["localMins"])
        lmax = tuple(float(v) for v in item["localMaxs"])
        lent = tuple(float(v) for v in item["localEntry"])
        w = lmax[0] - lmin[0]
        d = lmax[1] - lmin[1]
        if k > 0 and (k % cols) == 0:
            annex_cur_x = annex_start_x
            annex_cur_y = annex_row_min_y - annex_pad
            annex_row_min_y = annex_cur_y
        ox = annex_cur_x - lmin[0]
        oy = annex_cur_y - d - lmin[1]
        oz = annex_z - lent[2]
        wmin = (lmin[0] + ox, lmin[1] + oy, lmin[2] + oz)
        wmax = (lmax[0] + ox, lmax[1] + oy, lmax[2] + oz)
        annex_cur_x += w + annex_pad
        annex_row_min_y = min(annex_row_min_y, wmin[1])
        placed_boxes.append((wmin, wmax))
        w_entry = (lent[0] + ox, lent[1] + oy, lent[2] + oz)
        annex_parts.append({
            "index": idx,
            "map": item["map"],
            "deck": item["deck"],
            "zone": "holodeck_annex",
            "is_holodeck_annex": 1,
            "offset": [round(ox, 3), round(oy, 3), round(oz, 3)],
            "worldMins": [round(wmin[0], 3), round(wmin[1], 3), round(wmin[2], 3)],
            "worldMaxs": [round(wmax[0], 3), round(wmax[1], 3), round(wmax[2], 3)],
            "entryOrigin": [round(w_entry[0], 3), round(w_entry[1], 3), round(w_entry[2], 3)],
        })

    all_placed = sorted(placed_decks + annex_parts, key=lambda x: x["index"])

    # Compute unobstructed vertical turbolift shaft column (XY) clearing interior rooms.
    # Place it near the saucer hub spine just beside Deck 1 entry so spurs connect cleanly.
    shaft_x = round(p0_max[0] + 192.0, 2)
    shaft_y = round(p0_entry[1], 2)
    for step in range(32):
        cand_x = p0_max[0] + 192.0 + step * 160.0
        cand_min = (cand_x - 80.0, shaft_y - 80.0, int_min[2])
        cand_max = (cand_x + 80.0, shaft_y + 80.0, int_max[2])
        if not any(
            aabbs_overlap(cand_min, cand_max, tuple(d["worldMins"]), tuple(d["worldMaxs"]), 16.0)
            for d in placed_decks
        ):
            shaft_x = round(cand_x, 2)
            break

    # Jefferies vertical ladder/service shaft column on opposite side of Bridge spine.
    jeff_x = round(p0_min[0] - 192.0, 2)
    jeff_y = round(p0_entry[1], 2)
    for step in range(32):
        cand_x = p0_min[0] - 192.0 - step * 160.0
        cand_min = (cand_x - 64.0, jeff_y - 64.0, int_min[2])
        cand_max = (cand_x + 64.0, jeff_y + 64.0, int_max[2])
        if not any(
            aabbs_overlap(cand_min, cand_max, tuple(d["worldMins"]), tuple(d["worldMaxs"]), 16.0)
            for d in placed_decks
        ):
            jeff_x = round(cand_x, 2)
            break

    return {
        "world": world_id,
        "shipClass": spec["shipClass"],
        "hullDimensions": list(spec["hullDimensions"]),
        "deckSpacing": dz,
        "deckCount": deck_count,
        "hullModel": spec["hullModel"],
        "hullBoundsMin": [round(hull_min[0], 2), round(hull_min[1], 2), round(hull_min[2], 2)],
        "hullBoundsMax": [round(hull_max[0], 2), round(hull_max[1], 2), round(hull_max[2], 2)],
        "lightgridBoundsMin": lg_min,
        "lightgridBoundsMax": lg_max,
        "turboliftShaft": {"x": shaft_x, "y": shaft_y, "zMin": int_min[2], "zMax": int_max[2]},
        "jefferiesShaft": {"x": jeff_x, "y": jeff_y, "zMin": int_min[2], "zMax": int_max[2]},
        "parts": all_placed,
    }


def _parse_entities(text: str) -> list[list[tuple[str, str]]]:
    ents: list[list[tuple[str, str]]] = []
    i = 0
    n = len(text)

    def read_tok() -> str | None:
        nonlocal i
        while i < n and text[i] in " \t\r\n":
            i += 1
        if i >= n:
            return None
        if text[i] == '"':
            i += 1
            s = i
            while i < n and text[i] != '"':
                i += 1
            tok = text[s:i]
            if i < n:
                i += 1
            return tok
        s = i
        while i < n and text[i] not in " \t\r\n":
            i += 1
        return text[s:i]

    while True:
        tok = read_tok()
        if tok is None:
            break
        if tok != "{":
            continue
        pairs: list[tuple[str, str]] = []
        while True:
            k = read_tok()
            if k is None or k == "}":
                break
            v = read_tok()
            if v is None:
                break
            pairs.append((k, v))
        ents.append(pairs)
    return ents


def _ent_get(pairs: list[tuple[str, str]], key: str, default: str = "") -> str:
    kl = key.lower()
    for k, v in pairs:
        if k.lower() == kl:
            return v
    return default


def _ent_set(pairs: list[tuple[str, str]], key: str, val: str) -> None:
    kl = key.lower()
    for i, (k, _) in enumerate(pairs):
        if k.lower() == kl:
            pairs[i] = (k, val)
            return
    pairs.append((key, val))


def _format_entities(ents: list[list[tuple[str, str]]]) -> str:
    out: list[str] = []
    for pairs in ents:
        out.append("{")
        for k, v in pairs:
            out.append(f'"{k}" "{v}"')
        out.append("}")
    return "\n".join(out) + "\n"


def _read_glb(path: Path) -> tuple[dict, bytearray]:
    raw = path.read_bytes()
    if len(raw) < 20 or raw[:4] != b"glTF":
        raise ValueError(f"Not a GLB file: {path}")
    jlen = struct.unpack_from("<I", raw, 12)[0]
    gltf = json.loads(raw[20 : 20 + jlen].decode("utf-8"))
    rest = raw[20 + jlen :]
    bin_bytes = bytearray()
    if len(rest) >= 8 and rest[4:8] == b"BIN\x00":
        blen = struct.unpack_from("<I", rest, 0)[0]
        bin_bytes = bytearray(rest[8 : 8 + blen])
    return gltf, bin_bytes


def _write_glb(path: Path, gltf: dict, bin_bytes: bytearray) -> None:
    while len(bin_bytes) % 4 != 0:
        bin_bytes.append(0)
    jbytes = bytearray(json.dumps(gltf, separators=(",", ":"), ensure_ascii=True).encode("utf-8"))
    while len(jbytes) % 4 != 0:
        jbytes.append(0x20)
    if "buffers" in gltf and gltf["buffers"]:
        gltf["buffers"][0]["byteLength"] = len(bin_bytes)
        jbytes = bytearray(json.dumps(gltf, separators=(",", ":"), ensure_ascii=True).encode("utf-8"))
        while len(jbytes) % 4 != 0:
            jbytes.append(0x20)
    total_len = 12 + 8 + len(jbytes) + (8 + len(bin_bytes) if bin_bytes else 0)
    hdr = struct.pack("<4sII", b"glTF", 2, total_len)
    jhdr = struct.pack("<I4s", len(jbytes), b"JSON")
    bhdr = struct.pack("<I4s", len(bin_bytes), b"BIN\x00") if bin_bytes else b""
    tmp = path.with_suffix(".glb.tmp")
    tmp.write_bytes(hdr + jhdr + jbytes + bhdr + bin_bytes)
    tmp.replace(path)


def _append_box_mesh_to_glb(
    gltf: dict,
    bin_bytes: bytearray,
    name: str,
    mat_name: str,
    bmin: tuple[float, float, float],
    bmax: tuple[float, float, float],
    model_idx: int = 0,
    surface_flags: int = 0,
    inward: bool = False,
) -> None:
    """Append an axis-aligned textured box mesh in Q3 Z-up units to glTF JSON+BIN."""
    mats = gltf.setdefault("materials", [])
    mat_idx = None
    for i, m in enumerate(mats):
        if m.get("name", "").lower() == mat_name.lower():
            mat_idx = i
            break
    if mat_idx is None:
        mat_idx = len(mats)
        mats.append({"name": mat_name})

    x0, y0, z0 = bmin
    x1, y1, z1 = bmax
    # 6 faces (4 verts, 2 tris each) in Q3 Z-up coordinates
    faces = [
        ((-1, 0, 0), ((x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0))),
        ((1, 0, 0), ((x1, y1, z0), (x1, y1, z1), (x1, y0, z1), (x1, y0, z0))),
        ((0, -1, 0), ((x1, y0, z0), (x1, y0, z1), (x0, y0, z1), (x0, y0, z0))),
        ((0, 1, 0), ((x0, y1, z0), (x0, y1, z1), (x1, y1, z1), (x1, y1, z0))),
        ((0, 0, -1), ((x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (x1, y0, z0))),
        ((0, 0, 1), ((x0, y1, z1), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1))),
    ]

    pos_g: list[float] = []
    nrm_g: list[float] = []
    uv0: list[float] = []
    inds: list[int] = []
    g_min = [1e30, 1e30, 1e30]
    g_max = [-1e30, -1e30, -1e30]

    for n, quad in faces:
        base = len(pos_g) // 3
        nx, ny, nz = (-n[0], -n[1], -n[2]) if inward else n
        gn = (ny, nz, nx)
        for vi, (qx, qy, qz) in enumerate(quad):
            gx, gy, gz = qy * METRES_PER_UNIT, qz * METRES_PER_UNIT, qx * METRES_PER_UNIT
            pos_g.extend((gx, gy, gz))
            nrm_g.extend(gn)
            u = 1.0 if vi in (1, 2) else 0.0
            v = 1.0 if vi in (2, 3) else 0.0
            uv0.extend((u, v))
            g_min[0] = min(g_min[0], gx)
            g_min[1] = min(g_min[1], gy)
            g_min[2] = min(g_min[2], gz)
            g_max[0] = max(g_max[0], gx)
            g_max[1] = max(g_max[1], gy)
            g_max[2] = max(g_max[2], gz)
        if inward:
            inds.extend((base + 0, base + 2, base + 1, base + 0, base + 3, base + 2))
        else:
            inds.extend((base + 0, base + 1, base + 2, base + 0, base + 2, base + 3))

    bvs = gltf.setdefault("bufferViews", [])
    accs = gltf.setdefault("accessors", [])

    def push_f32(vals: list[float], acc_type: str, count: int, minmax: bool = False) -> int:
        while len(bin_bytes) % 4 != 0:
            bin_bytes.append(0)
        off = len(bin_bytes)
        raw = struct.pack(f"<{len(vals)}f", *vals)
        bin_bytes.extend(raw)
        bv_idx = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(raw), "target": 34962})
        acc = {"bufferView": bv_idx, "componentType": 5126, "count": count, "type": acc_type}
        if minmax:
            acc["min"] = g_min
            acc["max"] = g_max
        idx = len(accs)
        accs.append(acc)
        return idx

    def push_u32(vals: list[int]) -> int:
        while len(bin_bytes) % 4 != 0:
            bin_bytes.append(0)
        off = len(bin_bytes)
        raw = struct.pack(f"<{len(vals)}I", *vals)
        bin_bytes.extend(raw)
        bv_idx = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(raw), "target": 34963})
        idx = len(accs)
        accs.append({"bufferView": bv_idx, "componentType": 5125, "count": len(vals), "type": "SCALAR"})
        return idx

    vc = len(pos_g) // 3
    a_pos = push_f32(pos_g, "VEC3", vc, True)
    a_nrm = push_f32(nrm_g, "VEC3", vc, False)
    a_uv0 = push_f32(uv0, "VEC2", vc, False)
    a_ind = push_u32(inds)

    meshes = gltf.setdefault("meshes", [])
    mesh_idx = len(meshes)
    meshes.append({
        "name": name,
        "primitives": [{
            "attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "TEXCOORD_0": a_uv0},
            "indices": a_ind,
            "material": mat_idx,
        }],
    })
    nodes = gltf.setdefault("nodes", [])
    node_idx = len(nodes)
    nodes.append({
        "name": name,
        "mesh": mesh_idx,
        "extras": {
            "df3_model": int(model_idx),
            "df3_region": 0,
            "df3_fog": -1,
            "df3_sflags": int(surface_flags),
            "df3_lm": -3,
        },
    })
    scenes = gltf.setdefault("scenes", [{"nodes": []}])
    scenes[0].setdefault("nodes", []).append(node_idx)


def _append_box_brush(
    planes: list[tuple[float, float, float, float]],
    sides: list[tuple[int, int, int]],
    brushes: list[tuple[int, int, int, tuple[float, float, float], tuple[float, float, float]]],
    bmin: tuple[float, float, float],
    bmax: tuple[float, float, float],
    cflags: int = CONTENTS_SOLID,
    sflags: int = 0,
    mat_idx: int = 0,
) -> None:
    x0, y0, z0 = bmin
    x1, y1, z1 = bmax
    first_side = len(sides)
    for nx, ny, nz, dist in (
        (-1.0, 0.0, 0.0, -x0),
        (1.0, 0.0, 0.0, x1),
        (0.0, -1.0, 0.0, -y0),
        (0.0, 1.0, 0.0, y1),
        (0.0, 0.0, -1.0, -z0),
        (0.0, 0.0, 1.0, z1),
    ):
        p_idx = len(planes)
        planes.append((nx, ny, nz, dist))
        sides.append((p_idx, sflags, mat_idx))
    brushes.append((first_side, 6, cflags, bmin, bmax))


def _emit_hollow_tube(
    gltf: dict,
    bin_bytes: bytearray,
    planes: list,
    sides: list,
    brushes: list,
    tag: str,
    mat_wall: str,
    mat_floor: str,
    p0: tuple[float, float, float],
    p1: tuple[float, float, float],
    width: float,
    clear_height: float,
    wall_thick: float = 16.0,
    skip_near_start: bool = False,
) -> None:
    """Emit an axis-aligned orthogonal L-corridor or Jefferies tube from p0 to p1."""
    x0, y0, z0 = p0
    x1, y1, z1 = p1
    hw = width * 0.5
    segs: list[tuple[tuple[float, float, float], tuple[float, float, float]]] = []
    if abs(x1 - x0) > 1.0:
        segs.append(((x0, y0, z0), (x1, y0, z0)))
    if abs(y1 - y0) > 1.0:
        segs.append(((x1, y0, z0), (x1, y1, z0)))
    if not segs:
        return

    for si, (sa, sb) in enumerate(segs):
        mn_x = min(sa[0], sb[0]) - hw
        mx_x = max(sa[0], sb[0]) + hw
        mn_y = min(sa[1], sb[1]) - hw
        mx_y = max(sa[1], sb[1]) + hw
        fz = sa[2]
        # Floor, ceiling, and side walls around the tube
        parts = [
            ("floor", mat_floor, (mn_x, mn_y, fz - wall_thick), (mx_x, mx_y, fz)),
            ("ceil", mat_wall, (mn_x, mn_y, fz + clear_height), (mx_x, mx_y, fz + clear_height + wall_thick)),
        ]
        along_x = abs(sb[0] - sa[0]) >= abs(sb[1] - sa[1])
        if along_x:
            parts.append(("wall_s", mat_wall, (mn_x, mn_y - wall_thick, fz), (mx_x, mn_y, fz + clear_height)))
            parts.append(("wall_n", mat_wall, (mn_x, mx_y, fz), (mx_x, mx_y + wall_thick, fz + clear_height)))
        else:
            parts.append(("wall_w", mat_wall, (mn_x - wall_thick, mn_y, fz), (mn_x, mx_y, fz + clear_height)))
            parts.append(("wall_e", mat_wall, (mx_x, mn_y, fz), (mx_x + wall_thick, mx_y, fz + clear_height)))
        for pname, pmat, b0, b1 in parts:
            _append_box_mesh_to_glb(gltf, bin_bytes, f"{tag}_{si}_{pname}", pmat, b0, b1, 0, 0, False)
            _append_box_brush(planes, sides, brushes, b0, b1, CONTENTS_SOLID, 0, 0)


def group_unique_deck_landings(deck_parts: list[dict]) -> list[dict]:
    """Group non-annex hub parts by unique deck / landing Z (sorted descending by Z)."""
    by_deck: dict[int, list[dict]] = {}
    for dp in deck_parts:
        by_deck.setdefault(int(dp["deck"]), []).append(dp)
    landings: list[dict] = []
    for deck_num, parts in by_deck.items():
        ordered = sorted(parts, key=lambda x: int(x["index"]))
        primary = ordered[0]
        landings.append({
            "deck": deck_num,
            "z": float(primary["entryOrigin"][2]),
            "primary": primary,
            "parts": ordered,
        })
    landings.sort(key=lambda l: (-l["z"], l["deck"]))
    return landings


def generate_hub_rebind_script(world_id: str, layout: dict) -> str:
    """Generate deterministic Morpheus HUB-03 + HOLO-01 + 3D Turbolift cab rebind script."""
    by_map = {p["map"]: p for p in layout["parts"]}
    shaft = layout["turboliftShaft"]
    sx, sy = shaft["x"], shaft["y"]

    deck_parts = sorted([p for p in layout["parts"] if not p["is_holodeck_annex"]], key=lambda x: x["deck"])
    unique_landings = group_unique_deck_landings(deck_parts)

    lines = [
        "@version 1",
        "@kind script",
        "",
        f"# HUB-02 canonical MSD rebind & 3D turbolift controller for {world_id}",
        "void turbolift_travel_to( float targetDeck );",
    ]
    for ld in unique_landings:
        lines.append(f"void turbolift_call_d{ld['deck']}();")
    lines.append("void hz_tl_cab_cycle();")
    if world_id == "uss_voyager":
        lines.append("void setupVoyagerHubAndHolodeck();")
    else:
        lines.append("void setupHubAndHolodeck();")
    lines.append("")

    # Generate turbolift_travel_to(float targetDeck) driving physical script_object cab + unique landing doors.
    lines.extend([
        "void turbolift_travel_to( float targetDeck )",
        "{",
        "    vector destPos;",
        "    float destIdx;",
        f"    destPos = '{sx:.2f} {sy:.2f} {unique_landings[0]['z']:.2f}';",
        f"    destIdx = {unique_landings[0]['primary']['index']};",
    ])
    for ld in unique_landings:
        lines.extend([
            f"    if ( targetDeck == {ld['deck']} )",
            "    {",
            f"        destPos = '{sx:.2f} {sy:.2f} {ld['z']:.2f}';",
            f"        destIdx = {ld['primary']['index']};",
            "    }",
        ])

    for ld in unique_landings:
        pidx = ld["primary"]["index"]
        lines.append(f"    if ( doesEntityExist( $tl_door_s{pidx} ) ) {{ $tl_door_s{pidx}.close(); $tl_door_s{pidx}.lock(); }}")

    lines.extend([
        "    if ( doesEntityExist( $hz_turbolift_cab ) )",
        "    {",
        "        $hz_turbolift_cab.time( 1.2 );",
        "        $hz_turbolift_cab.movetopos( destPos );",
        "        waitfor( $hz_turbolift_cab );",
        "    }",
    ])
    for ld in unique_landings:
        pidx = ld["primary"]["index"]
        lines.append(
            f"    if ( destIdx == {pidx} && doesEntityExist( $tl_door_s{pidx} ) ) "
            f"{{ $tl_door_s{pidx}.unlock(); $tl_door_s{pidx}.open( $player ); }}"
        )
    lines.extend([
        '    $world.setFloatVar( "hub02_active_deck", targetDeck );',
        '    stuffcmd( "setactivesection " + destIdx + "\\n" );',
        "}",
        "",
    ])

    for ld in unique_landings:
        dk = ld["deck"]
        lines.extend([
            f"void turbolift_call_d{dk}()",
            "{",
            f"    thread turbolift_travel_to( {dk} );",
            "}",
            "",
        ])

    next_deck = unique_landings[1]["deck"] if len(unique_landings) > 1 else unique_landings[0]["deck"]
    lines.extend([
        "void hz_tl_cab_cycle()",
        "{",
        "    float curDeck;",
        "    float nextDeck;",
        '    curDeck = $world.getFloatVar( "hub02_active_deck" );',
        f"    nextDeck = {next_deck};",
    ])
    for li, ld in enumerate(unique_landings):
        nxt = unique_landings[(li + 1) % len(unique_landings)]["deck"]
        lines.append(f"    if ( curDeck == {ld['deck']} ) {{ nextDeck = {nxt}; }}")
    lines.extend([
        "    thread turbolift_travel_to( nextDeck );",
        "}",
        "",
    ])

    def entry_for(key: str) -> list[float]:
        if key in by_map:
            return by_map[key]["entryOrigin"]
        return deck_parts[0]["entryOrigin"]

    door_init_lines = []
    for li, ld in enumerate(unique_landings):
        pidx = ld["primary"]["index"]
        if li == 0:
            door_init_lines.append(
                f"    if ( doesEntityExist( $tl_door_s{pidx} ) ) {{ $tl_door_s{pidx}.unlock(); $tl_door_s{pidx}.open( $player ); }}"
            )
        else:
            door_init_lines.append(
                f"    if ( doesEntityExist( $tl_door_s{pidx} ) ) {{ $tl_door_s{pidx}.lock(); }}"
            )

    if world_id == "uss_voyager":
        d1 = entry_for("tour/deck01")
        d4 = entry_for("tour/deck04")
        h_range = entry_for("_holodeck_firingrange")
        lines.extend([
            "void setupVoyagerHubAndHolodeck()",
            "{",
            f'    $world.setFloatVar( "hub02_active_deck", {unique_landings[0]["deck"]} );',
            *door_init_lines,
            f'    spawn( "AmbientCrew", "targetname", "hz_voy_crew_ops", "origin", "{d1[0]+34:.2f} {d1[1]-97:.2f} {d1[2]:.2f}", "model", "ef1_char/chell.tik" );',
            f'    spawn( "AmbientCrew", "targetname", "hz_voy_crew_sci", "origin", "{d1[0]-46:.2f} {d1[1]-217:.2f} {d1[2]:.2f}", "model", "ef1_char/jurot.tik" );',
            f'    spawn( "func_holodeck_terminal", "targetname", "hz_voy_holo_terminal", "origin", "{d4[0]+48:.2f} {d4[1]-64:.2f} {d4[2]:.2f}" );',
            f'    spawn( "func_holodeck_terminal", "targetname", "hz_voy_range_terminal", "origin", "{h_range[0]+36:.2f} {h_range[1]+33:.2f} {h_range[2]:.2f}" );',
            "    wait( 0.05 );",
            "    if ( doesEntityExist( $hz_voy_crew_ops ) )",
            "    {",
            '        $hz_voy_crew_ops.division( "operations" );',
            '        $hz_voy_crew_ops.species( "bolian" );',
            "        $hz_voy_crew_ops.facialpreset( 1 );",
            '        $hz_voy_crew_ops.scheduleid( "hz_voy_crew_ops" );',
            "        $hz_voy_crew_ops.notsolid();",
            "    }",
            "    if ( doesEntityExist( $hz_voy_crew_sci ) )",
            "    {",
            '        $hz_voy_crew_sci.division( "science" );',
            '        $hz_voy_crew_sci.species( "bajoran" );',
            "        $hz_voy_crew_sci.facialpreset( 2 );",
            '        $hz_voy_crew_sci.scheduleid( "hz_voy_crew_sci" );',
            "        $hz_voy_crew_sci.notsolid();",
            "    }",
            "}",
        ])
    else:
        d1 = entry_for("ent-deck1_bridge")
        d8 = entry_for("ent-deck8")
        d16 = entry_for("ent-deck16_engineering")
        t1 = entry_for("ent-training1")
        lines.extend([
            "void setupHubAndHolodeck()",
            "{",
            f'    $world.setFloatVar( "hub02_active_deck", {unique_landings[0]["deck"]} );',
            *door_init_lines,
            # Deck 1 Bridge crew (keeps hz_ent_crew_ops at canonical 1620 -4820 0 on Bridge)
            f'    spawn( "AmbientCrew", "targetname", "hz_ent_crew_ops", "origin", "{d1[0]+108:.2f} {d1[1]-67:.2f} {d1[2]:.2f}", "model", "char/starfleet_crew-male.tik" );',
            f'    spawn( "AmbientCrew", "targetname", "hz_ent_crew_sci", "origin", "{d1[0]+248:.2f} {d1[1]-187:.2f} {d1[2]:.2f}", "model", "char/starfleet_crew-female.tik" );',
            f'    spawn( "func_eps_terminal", "targetname", "hz_ent_eps_terminal", "origin", "{d16[0]+64:.2f} {d16[1]-64:.2f} {d16[2]:.2f}", "model", "enviro/enterprise_electronic_datapad-s.tik" );',
            f'    spawn( "func_holodeck_terminal", "targetname", "hz_ent_holo_terminal", "origin", "{d8[0]-96:.2f} {d8[1]+96:.2f} {d8[2]:.2f}", "model", "enviro/enterprise_electronic_datapad-s.tik" );',
            f'    spawn( "func_holodeck_terminal", "targetname", "hz_ent_train_holo", "origin", "{t1[0]+41:.2f} {t1[1]+22:.2f} {t1[2]:.2f}", "model", "enviro/enterprise_electronic_datapad-s.tik" );',
            "    wait( 0.05 );",
            "    if ( doesEntityExist( $hz_ent_crew_ops ) )",
            "    {",
            '        $hz_ent_crew_ops.division( "operations" );',
            '        $hz_ent_crew_ops.species( "human" );',
            "        $hz_ent_crew_ops.facialpreset( 1 );",
            '        $hz_ent_crew_ops.scheduleid( "hz_ent_crew_ops" );',
            "        $hz_ent_crew_ops.notsolid();",
            "    }",
            "    if ( doesEntityExist( $hz_ent_crew_sci ) )",
            "    {",
            '        $hz_ent_crew_sci.division( "science" );',
            '        $hz_ent_crew_sci.species( "vulcan" );',
            "        $hz_ent_crew_sci.facialpreset( 2 );",
            '        $hz_ent_crew_sci.scheduleid( "hz_ent_crew_sci" );',
            "        $hz_ent_crew_sci.notsolid();",
            "    }",
            "    if ( doesEntityExist( $hz_ent_eps_terminal ) )",
            "    {",
            "        $hz_ent_eps_terminal.setsize( '-16 -16 0', '16 16 32' );",
            "    }",
            "}",
        ])

    return "\n".join(lines) + "\n"


def update_world_script_rebind_block(script_path: Path, world_id: str, rebind_rel_path: str) -> bool:
    if not script_path.is_file():
        return False
    text = script_path.read_text(encoding="utf-8", errors="replace")
    setup_fn = "setupVoyagerHubAndHolodeck" if world_id == "uss_voyager" else "setupHubAndHolodeck"

    # Remove any stale inline setup function definition so @include does not clash
    stale_pat = re.compile(rf"\n?void\s+{setup_fn}\s*\(\s*\)\s*\{{.*?\n\}}\s*", re.DOTALL)
    text = stale_pat.sub("\n", text)

    # Ensure forward declarations exist before main()
    protos_needed = []
    if f"void {setup_fn}();" not in text:
        protos_needed.append(f"void {setup_fn}();")
    if "void turbolift_travel_to(" not in text:
        protos_needed.append("void turbolift_travel_to( float targetDeck );")
    if protos_needed:
        m_main = re.search(r"^(void\s+main\s*\()", text, re.MULTILINE)
        proto_str = "\n".join(protos_needed) + "\n"
        if m_main:
            text = text[: m_main.start()] + proto_str + text[m_main.start() :]
        else:
            text = proto_str + text

    # Ensure main() spawns the hub setup thread once if not already wired
    if f"thread {setup_fn}(" not in text:
        m_wait = re.search(r"(wait[Ff]or[Pp]layer\s*\(\s*\)\s*;)", text)
        if m_wait:
            text = text[: m_wait.end()] + f"\n\tthread {setup_fn}();" + text[m_wait.end() :]

    begin_tag = "# === HUB02_REBIND_BEGIN ==="
    end_tag = "# === HUB02_REBIND_END ==="
    bpos = text.find(begin_tag)
    epos = text.find(end_tag)
    block = "\n".join([
        begin_tag,
        f'@include "{rebind_rel_path}"',
        end_tag,
    ])
    if bpos >= 0 and epos > bpos:
        updated = text[:bpos] + block + text[epos + len(end_tag) :]
    else:
        updated = text.rstrip() + "\n\n" + block + "\n"
    script_path.write_text(updated, encoding="utf-8")
    return True


def apply_hub02_layout(data_root: Path, game: str, world_id: str, groups_json: Path = GROUPS_JSON) -> dict:
    """Apply canonical MSD layout, sky/prop stripping, 3-layer network, outer hull,
    lightgrid bounds, and HUB-03/HOLO-01 rebind to data/<game>/level/src/<world_id>/."""
    groot = data_root / game
    src_dir = groot / "level/src" / world_id
    manifest_path = src_dir / "stitch_manifest.json"
    ent_path = src_dir / "entities.src"
    lvl_path = src_dir / "level.src"
    col_path = src_dir / "collision.src"
    glb_path = src_dir / "scene.glb"

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    parts = manifest["parts"]
    spec = load_msd_spec(world_id, groups_json)
    part_specs = spec["parts"]

    # 1. Read entities and map part full bounds for partitioning un-prefixed entities & origin submodels.
    ents = _parse_entities(ent_path.read_text(encoding="utf-8", errors="replace"))
    # Strip previously injected HUB-02 generated entities so apply_hub02_layout is idempotent.
    ents = [e for e in ents if _ent_get(e, "hub02_generated") != "1"]

    part_full_bounds: dict[int, tuple[tuple[float, float, float], tuple[float, float, float]]] = {}
    for e in ents:
        if _ent_get(e, "classname").lower() == "func_teleportdest" and _ent_get(e, "stitch_part"):
            pi = int(_ent_get(e, "stitch_part"))
            smin = tuple(float(x) for x in _ent_get(e, "stitch_mins").split())
            smax = tuple(float(x) for x in _ent_get(e, "stitch_maxs").split())
            if len(smin) == 3 and len(smax) == 3:
                part_full_bounds[pi] = (smin, smax)

    def find_part_for_point(pt: tuple[float, float, float]) -> int:
        for pi, (bmin, bmax) in part_full_bounds.items():
            if bmin[0] - 1.0 <= pt[0] <= bmax[0] + 1.0 and bmin[1] - 1.0 <= pt[1] <= bmax[1] + 1.0 and bmin[2] - 1.0 <= pt[2] <= bmax[2] + 1.0:
                return pi
        return 0

    origin_submodels: dict[int, int] = {}
    for e in ents:
        mdl = _ent_get(e, "model")
        org_str = _ent_get(e, "origin")
        if mdl.startswith("*") and mdl[1:].isdigit() and org_str:
            pts = org_str.split()
            if len(pts) == 3:
                origin_submodels[int(mdl[1:])] = find_part_for_point((float(pts[0]), float(pts[1]), float(pts[2])))

    # 2. Strip per-deck skyboxes in scene.glb and compute tight stripped local bounds per part.
    gltf, bin_bytes = _read_glb(glb_path)
    mats = gltf.get("materials", [])
    accs = gltf.get("accessors", [])
    bvs = gltf.get("bufferViews", [])
    meshes = gltf.get("meshes", [])
    nodes = gltf.get("nodes", [])

    # Drop previously generated HUB02 meshes/nodes
    keep_nodes = []
    drop_mesh_indices = set()
    for n in nodes:
        nname = n.get("name", "")
        if nname.startswith("hub02_"):
            if "mesh" in n:
                drop_mesh_indices.add(n["mesh"])
            continue
        keep_nodes.append(n)
    gltf["nodes"] = keep_nodes
    nodes = gltf["nodes"]
    for sc in gltf.get("scenes", []):
        if "nodes" in sc:
            sc["nodes"] = [i for i in range(len(nodes)) if "mesh" in nodes[i] or "extensions" in nodes[i]]

    # Strip per-deck sky primitives on non-annex hub decks
    stripped_part_bounds: dict[int, tuple[list[float], list[float]]] = {
        int(p["index"]): ([1e30, 1e30, 1e30], [-1e30, -1e30, -1e30]) for p in parts
    }
    node_part_map: dict[int, int] = {}
    submodel_part_map: dict[int, int] = {}
    inv_mpu = 1.0 / METRES_PER_UNIT

    for n_idx, n in enumerate(nodes):
        m_idx = n.get("mesh")
        if m_idx is None or m_idx >= len(meshes):
            continue
        mesh = meshes[m_idx]
        mname = mesh.get("name", "")
        m_part = re.match(r"^p(\d+)_", mname)
        pi = int(m_part.group(1)) if m_part else 0
        node_part_map[n_idx] = pi
        pinfo = parts[pi] if pi < len(parts) else {"map": ""}
        is_annex = bool(part_specs.get(pinfo["map"], {}).get("annex", False))
        extras = n.get("extras", {})
        df3_sflags = int(extras.get("df3_sflags", 0))
        df3_model = int(extras.get("df3_model", 0))
        if df3_model > 0:
            submodel_part_map.setdefault(df3_model, pi)

        kept_prims = []
        for prim in mesh.get("primitives", []):
            mat_i = prim.get("material", 0)
            mat_nm = mats[mat_i].get("name", "") if mat_i < len(mats) else ""
            if not is_annex and is_sky_material(mat_nm, df3_sflags):
                continue
            kept_prims.append(prim)
            if df3_model == 0 and "POSITION" in prim.get("attributes", {}):
                acc = accs[prim["attributes"]["POSITION"]]
                if "min" in acc and "max" in acc:
                    gmn, gmx = acc["min"], acc["max"]
                    qmn = (gmn[2] * inv_mpu, gmn[0] * inv_mpu, gmn[1] * inv_mpu)
                    qmx = (gmx[2] * inv_mpu, gmx[0] * inv_mpu, gmx[1] * inv_mpu)
                    bmin, bmax = stripped_part_bounds[pi]
                    for a in range(3):
                        bmin[a] = min(bmin[a], qmn[a])
                        bmax[a] = max(bmax[a], qmx[a])
        mesh["primitives"] = kept_prims

    # 3. Compute canonical MSD layout from stripped local bounds
    parts_local: list[dict] = []
    cur_offsets: dict[int, tuple[float, float, float]] = {}
    for p in parts:
        pi = int(p["index"])
        cur_off = tuple(float(v) for v in p["offset"])
        cur_offsets[pi] = cur_off
        sb_min, sb_max = stripped_part_bounds[pi]
        if sb_max[0] < sb_min[0]:
            sb_min = list(p["playableMins"])
            sb_max = list(p["playableMaxs"])
        local_min = [sb_min[a] - cur_off[a] for a in range(3)]
        local_max = [sb_max[a] - cur_off[a] for a in range(3)]
        local_entry = [float(p["entryOrigin"][a]) - cur_off[a] for a in range(3)]
        parts_local.append({
            "index": pi,
            "map": p["map"],
            "localMins": local_min,
            "localMaxs": local_max,
            "localEntry": local_entry,
        })

    layout = compute_canonical_msd_layout(world_id, parts_local, groups_json)
    delta_offsets: dict[int, tuple[float, float, float]] = {}
    for lp in layout["parts"]:
        pi = int(lp["index"])
        cur_off = cur_offsets[pi]
        new_off = tuple(float(v) for v in lp["offset"])
        delta_offsets[pi] = (new_off[0] - cur_off[0], new_off[1] - cur_off[1], new_off[2] - cur_off[2])

    # 4. Shift scene.glb vertices & KHR_lights_punctual nodes by delta_offset[pi]
    shifted_accs: set[int] = set()
    for n_idx, n in enumerate(nodes):
        m_idx = n.get("mesh")
        if m_idx is None or m_idx >= len(meshes):
            continue
        pi = node_part_map.get(n_idx, 0)
        extras = n.get("extras", {})
        df3_model = int(extras.get("df3_model", 0))
        if df3_model > 0 and df3_model in origin_submodels:
            continue
        dx, dy, dz = delta_offsets.get(pi, (0.0, 0.0, 0.0))
        if abs(dx) < 1e-4 and abs(dy) < 1e-4 and abs(dz) < 1e-4:
            continue
        gx_off, gy_off, gz_off = dy * METRES_PER_UNIT, dz * METRES_PER_UNIT, dx * METRES_PER_UNIT
        for prim in meshes[m_idx].get("primitives", []):
            acc_i = prim.get("attributes", {}).get("POSITION")
            if acc_i is None or acc_i in shifted_accs:
                continue
            shifted_accs.add(acc_i)
            acc = accs[acc_i]
            bv = bvs[acc["bufferView"]]
            base = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
            stride = bv.get("byteStride", 12)
            cnt = acc["count"]
            for vi in range(cnt):
                off_b = base + vi * stride
                x, y, z = struct.unpack_from("<3f", bin_bytes, off_b)
                struct.pack_into("<3f", bin_bytes, off_b, x + gx_off, y + gy_off, z + gz_off)
            if "min" in acc and "max" in acc:
                acc["min"] = [acc["min"][0] + gx_off, acc["min"][1] + gy_off, acc["min"][2] + gz_off]
                acc["max"] = [acc["max"][0] + gx_off, acc["max"][1] + gy_off, acc["max"][2] + gz_off]

    for n in nodes:
        if "KHR_lights_punctual" in n.get("extensions", {}) and "translation" in n:
            tx, ty, tz = n["translation"]
            qpt = (tz * inv_mpu, tx * inv_mpu, ty * inv_mpu)
            pi = find_part_for_point(qpt)
            dx, dy, dz = delta_offsets.get(pi, (0.0, 0.0, 0.0))
            n["translation"] = [tx + dy * METRES_PER_UNIT, ty + dz * METRES_PER_UNIT, tz + dx * METRES_PER_UNIT]

    # 5. Shift entities & strip floating miniature exterior props on non-Bridge decks
    layout_by_idx = {int(lp["index"]): lp for lp in layout["parts"]}
    filtered_ents: list[list[tuple[str, str]]] = []
    for e in ents:
        cn = _ent_get(e, "classname").lower()
        if cn == "worldspawn":
            lg_min = layout["lightgridBoundsMin"]
            lg_max = layout["lightgridBoundsMax"]
            _ent_set(
                e,
                "_lightgrid_bounds",
                f"{lg_min[0]:.2f} {lg_min[1]:.2f} {lg_min[2]:.2f} {lg_max[0]:.2f} {lg_max[1]:.2f} {lg_max[2]:.2f}",
            )
            filtered_ents.append(e)
            continue

        org_str = _ent_get(e, "origin")
        if org_str:
            parts_xyz = org_str.split()
            if len(parts_xyz) == 3:
                pt = (float(parts_xyz[0]), float(parts_xyz[1]), float(parts_xyz[2]))
                pi = find_part_for_point(pt)
                mdl_low = _ent_get(e, "model").lower()
                if pi >= 1 and any(tok in mdl_low for tok in EXTERIOR_PROP_MODEL_TOKENS):
                    continue
                dx, dy, dz = delta_offsets.get(pi, (0.0, 0.0, 0.0))
                _ent_set(e, "origin", f"{pt[0]+dx:.6g} {pt[1]+dy:.6g} {pt[2]+dz:.6g}")

        if cn == "func_teleportdest" and _ent_get(e, "stitch_part"):
            pi = int(_ent_get(e, "stitch_part"))
            lp = layout_by_idx[pi]
            _ent_set(e, "is_holodeck_annex", str(lp["is_holodeck_annex"]))
            _ent_set(e, "stitch_mins", f"{lp['worldMins'][0]} {lp['worldMins'][1]} {lp['worldMins'][2]}")
            _ent_set(e, "stitch_maxs", f"{lp['worldMaxs'][0]} {lp['worldMaxs'][1]} {lp['worldMaxs'][2]}")
            _ent_set(e, "origin", f"{lp['entryOrigin'][0]} {lp['entryOrigin'][1]} {lp['entryOrigin'][2]}")

        filtered_ents.append(e)
    ents = filtered_ents

    # 6. Parse & shift collision.src + level.src (areas, fogs, flares, model bounds)
    lvl_lines = lvl_path.read_text(encoding="utf-8", errors="replace").splitlines()
    model_lines: list[tuple[float, float, float, float, float, float, int, int, int]] = []
    other_lvl_lines: list[str] = []
    has_sky_line = False
    for line in lvl_lines:
        toks = line.split()
        if not toks:
            continue
        kw = toks[0]
        if kw == "sky":
            has_sky_line = True
        if kw == "model" and len(toks) >= 10:
            model_lines.append((
                float(toks[1]), float(toks[2]), float(toks[3]),
                float(toks[4]), float(toks[5]), float(toks[6]),
                int(toks[7]), int(toks[8]), int(toks[9]),
            ))
        elif kw == "area_cell" and len(toks) >= 9:
            cmin = (float(toks[1]), float(toks[2]), float(toks[3]))
            cmax = (float(toks[4]), float(toks[5]), float(toks[6]))
            pi = find_part_for_point((0.5 * (cmin[0] + cmax[0]), 0.5 * (cmin[1] + cmax[1]), 0.5 * (cmin[2] + cmax[2])))
            dx, dy, dz = delta_offsets.get(pi, (0.0, 0.0, 0.0))
            other_lvl_lines.append(
                f"area_cell {cmin[0]+dx:.6g} {cmin[1]+dy:.6g} {cmin[2]+dz:.6g} "
                f"{cmax[0]+dx:.6g} {cmax[1]+dy:.6g} {cmax[2]+dz:.6g} {toks[7]} {toks[8]}"
            )
        elif kw == "fog" and len(toks) >= 17:
            fmin = (float(toks[2]), float(toks[3]), float(toks[4]))
            fmax = (float(toks[5]), float(toks[6]), float(toks[7]))
            pi = find_part_for_point((0.5 * (fmin[0] + fmax[0]), 0.5 * (fmin[1] + fmax[1]), 0.5 * (fmin[2] + fmax[2])))
            dx, dy, dz = delta_offsets.get(pi, (0.0, 0.0, 0.0))
            has_surf = int(toks[8])
            nx, ny, nz, nd = float(toks[9]), float(toks[10]), float(toks[11]), float(toks[12])
            if has_surf:
                nd += nx * dx + ny * dy + nz * dz
            other_lvl_lines.append(
                f"fog {toks[1]} {fmin[0]+dx:.6g} {fmin[1]+dy:.6g} {fmin[2]+dz:.6g} "
                f"{fmax[0]+dx:.6g} {fmax[1]+dy:.6g} {fmax[2]+dz:.6g} {has_surf} "
                f"{nx:.6g} {ny:.6g} {nz:.6g} {nd:.6g} " + " ".join(toks[13:])
            )
        else:
            other_lvl_lines.append(line)

    sky_mat = "texture/common/stars_bk" if world_id == "uss_voyager" else "texture/common/skyportal"
    if not has_sky_line:
        other_lvl_lines.append(f'sky 0 "{sky_mat}" "" 0 0 1 1 1 1 0.02 0.03 0.06 0.03 0.04 0.08 512 0 0 0 0')

    planes: list[tuple[float, float, float, float]] = []
    sides: list[tuple[int, int, int]] = []
    brushes: list[tuple[int, int, int, tuple[float, float, float], tuple[float, float, float]]] = []
    colmeshes: list[tuple[int, int, int, int, list[tuple[float, float, float]], list[tuple[int, int, int]]]] = []
    col_tail_lines: list[str] = []
    if col_path.is_file():
        cur_cm = None
        for line in col_path.read_text(encoding="utf-8", errors="replace").splitlines():
            toks = line.split()
            if not toks:
                continue
            if toks[0] == "colmesh" and len(toks) >= 4:
                cm_model = int(toks[4]) if len(toks) >= 5 else 0
                cur_cm = [int(toks[1]), int(toks[2]), int(toks[3]), cm_model, [], []]
            elif cur_cm is not None and toks[0] == "cv" and len(toks) >= 4:
                cur_cm[4].append((float(toks[1]), float(toks[2]), float(toks[3])))
            elif cur_cm is not None and toks[0] == "ct" and len(toks) >= 4:
                cur_cm[5].append((int(toks[1]), int(toks[2]), int(toks[3])))
            elif cur_cm is not None and toks[0] == "end":
                colmeshes.append(tuple(cur_cm))
                cur_cm = None
            elif toks[0] == "plane" and len(toks) >= 5:
                planes.append((float(toks[1]), float(toks[2]), float(toks[3]), float(toks[4])))
            elif toks[0] == "side" and len(toks) >= 4:
                sides.append((int(toks[1]), int(toks[2]), int(toks[3])))
            elif toks[0] == "brush" and len(toks) >= 10:
                brushes.append((
                    int(toks[1]), int(toks[2]), int(toks[3]),
                    (float(toks[4]), float(toks[5]), float(toks[6])),
                    (float(toks[7]), float(toks[8]), float(toks[9])),
                ))
            elif toks[0] != "df3_collision":
                col_tail_lines.append(line)

    # Shift model 0 world brushes & non-origin submodels by delta_offset[pi], stripping SURF_SKY on hub decks.
    world_brushes: list[tuple[int, int, int, tuple[float, float, float], tuple[float, float, float]]] = []
    sub_brushes: list[tuple[int, int, int, tuple[float, float, float], tuple[float, float, float]]] = []
    orig_w0_end = model_lines[0][6] + model_lines[0][7] if model_lines else len(brushes)
    brush_to_model: dict[int, int] = {}
    for mi in range(1, len(model_lines)):
        m_fb, m_bc = model_lines[mi][6], model_lines[mi][7]
        for bi in range(m_fb, m_fb + m_bc):
            brush_to_model[bi] = mi

    if model_lines:
        w0_first = model_lines[0][6]
        w0_count = model_lines[0][7]
        shifted_planes: dict[tuple[int, int], int] = {}

        def shift_brush(fs: int, sc: int, bmin: tuple[float, float, float], bmax: tuple[float, float, float], pi: int):
            dx, dy, dz = delta_offsets.get(pi, (0.0, 0.0, 0.0))
            if abs(dx) > 1e-4 or abs(dy) > 1e-4 or abs(dz) > 1e-4:
                for si in range(sc):
                    if fs + si >= len(sides):
                        continue
                    pidx, sfl, mid = sides[fs + si]
                    key = (pidx, pi)
                    if key not in shifted_planes:
                        nx, ny, nz, d = planes[pidx]
                        np_idx = len(planes)
                        planes.append((nx, ny, nz, d + nx * dx + ny * dy + nz * dz))
                        shifted_planes[key] = np_idx
                    sides[fs + si] = (shifted_planes[key], sfl, mid)
                bmin = (bmin[0] + dx, bmin[1] + dy, bmin[2] + dz)
                bmax = (bmax[0] + dx, bmax[1] + dy, bmax[2] + dz)
            return bmin, bmax

        for bi, (fs, sc, cf, bmin, bmax) in enumerate(brushes):
            is_world = (w0_first <= bi < w0_first + w0_count)
            if is_world:
                center = (0.5 * (bmin[0] + bmax[0]), 0.5 * (bmin[1] + bmax[1]), 0.5 * (bmin[2] + bmax[2]))
                pi = find_part_for_point(center)
                is_annex = layout_by_idx[pi]["is_holodeck_annex"] == 1
                all_sky = sc > 0 and all((sides[fs + si][1] & SURF_SKY) != 0 for si in range(sc) if fs + si < len(sides))
                if all_sky and not is_annex:
                    continue
                bmin, bmax = shift_brush(fs, sc, bmin, bmax, pi)
                world_brushes.append((fs, sc, cf, bmin, bmax))
            else:
                mi = brush_to_model.get(bi, 0)
                if mi > 0 and mi not in origin_submodels:
                    pi = submodel_part_map.get(mi)
                    if pi is None:
                        center = (0.5 * (bmin[0] + bmax[0]), 0.5 * (bmin[1] + bmax[1]), 0.5 * (bmin[2] + bmax[2]))
                        pi = find_part_for_point(center)
                        submodel_part_map[mi] = pi
                    bmin, bmax = shift_brush(fs, sc, bmin, bmax, pi)
                sub_brushes.append((fs, sc, cf, bmin, bmax))

        for cm_idx, (cf, sf, midx, c_mi, cverts, ctris) in enumerate(colmeshes):
            if c_mi > 0 and c_mi in origin_submodels:
                continue
            if not cverts:
                continue
            if c_mi > 0 and c_mi in submodel_part_map:
                pi = submodel_part_map[c_mi]
            else:
                n_v = float(len(cverts))
                cx = sum(v[0] for v in cverts) / n_v
                cy = sum(v[1] for v in cverts) / n_v
                cz = sum(v[2] for v in cverts) / n_v
                pi = find_part_for_point((cx, cy, cz))
            dx, dy, dz = delta_offsets.get(pi, (0.0, 0.0, 0.0))
            if abs(dx) > 1e-4 or abs(dy) > 1e-4 or abs(dz) > 1e-4:
                colmeshes[cm_idx] = (cf, sf, midx, c_mi, [(vx + dx, vy + dy, vz + dz) for vx, vy, vz in cverts], ctris)
    else:
        world_brushes = list(brushes)

    # 7. Wrap ship in ONE outer starfield skybox (visual SURF_SKY shell outside hull bounds)
    hb0 = tuple(layout["hullBoundsMin"])
    hb1 = tuple(layout["hullBoundsMax"])
    sky_min = (hb0[0] - 2048.0, hb0[1] - 2048.0, hb0[2] - 1024.0)
    sky_max = (hb1[0] + 2048.0, hb1[1] + 2048.0, hb1[2] + 1024.0)
    _append_box_mesh_to_glb(
        gltf, bin_bytes, "hub02_outer_skybox", sky_mat,
        sky_min, sky_max, model_idx=0, surface_flags=SURF_SKY, inward=True,
    )

    # 8. Build canonical outer hull shell outside interior AABBs (visible from windows, 0 clipping)
    # Place port/starboard nacelles, aft engineering spine, and saucer rim outside interior deck AABBs.
    hull_len, hull_w, hull_h = [float(v) for v in layout["hullDimensions"]]
    hull_cx = 0.5 * (hb0[0] + hb1[0])
    hull_cy = 0.5 * (hb0[1] + hb1[1])
    nac_z0 = hb1[2] - 160.0
    nac_z1 = hb1[2] + 128.0
    nac_x0 = hb0[0] + 128.0
    nac_x1 = hb0[0] + hull_len * 0.42
    _append_box_mesh_to_glb(
        gltf, bin_bytes, "hub02_hull_nacelle_port", "texture/voyager/basic" if world_id == "uss_voyager" else "texture/enterprise/base3",
        (nac_x0, hull_cy + hull_w * 0.38, nac_z0),
        (nac_x1, hull_cy + hull_w * 0.46, nac_z1),
        model_idx=0, surface_flags=0, inward=False,
    )
    _append_box_mesh_to_glb(
        gltf, bin_bytes, "hub02_hull_nacelle_stbd", "texture/voyager/basic" if world_id == "uss_voyager" else "texture/enterprise/base3",
        (nac_x0, hull_cy - hull_w * 0.46, nac_z0),
        (nac_x1, hull_cy - hull_w * 0.38, nac_z1),
        model_idx=0, surface_flags=0, inward=False,
    )
    _append_box_mesh_to_glb(
        gltf, bin_bytes, "hub02_hull_rim_fwd", "texture/voyager/basicdark" if world_id == "uss_voyager" else "texture/enterprise/base2",
        (hb1[0] - 192.0, hull_cy - hull_w * 0.25, hb1[2] - 320.0),
        (hb1[0], hull_cy + hull_w * 0.25, hb1[2] - 192.0),
        model_idx=0, surface_flags=0, inward=False,
    )
    ents.append([
        ("classname", "script_model"),
        ("targetname", "hz_outer_hull"),
        ("model", f"{layout['hullModel']}.tik"),
        ("origin", f"{hull_cx:.2f} {hull_cy:.2f} {hb0[2] - 64.0:.2f}"),
        ("angle", "0"),
        ("spawnflags", "1"),
        ("notsolid", "1"),
        ("hub02_generated", "1"),
        ("hub02_hull_length", f"{hull_len:.1f}"),
    ])

    # 9. Build 3-Layer Connected Network into scene.glb + collision.src + entities.src
    deck_parts = sorted([lp for lp in layout["parts"] if lp["is_holodeck_annex"] == 0], key=lambda x: x["deck"])
    mat_wall = "texture/hall/border1" if world_id == "uss_voyager" else "texture/enterprise/base3_wall1"
    mat_floor = "texture/hall/hallfloor3" if world_id == "uss_voyager" else "texture/enterprise/bcarpet2hall"
    mat_jeff = "texture/engineering/enggrey" if world_id == "uss_voyager" else "texture/enterprise/base_engine-panel"

    # Layer 1: Coplanar deck ring corridors + sealed docking bulkheads
    for i in range(len(deck_parts)):
        for j in range(i + 1, len(deck_parts)):
            if deck_parts[i]["deck"] == deck_parts[j]["deck"]:
                a = deck_parts[i]["entryOrigin"]
                b = deck_parts[j]["entryOrigin"]
                _emit_hollow_tube(
                    gltf, bin_bytes, planes, sides, world_brushes,
                    f"hub02_ring_d{deck_parts[i]['deck']}_{i}_{j}",
                    mat_wall, mat_floor,
                    (a[0], a[1], a[2]), (b[0], b[1], b[2]),
                    width=112.0, clear_height=128.0,
                )
    ents.append([
        ("classname", "info_notnull"),
        ("targetname", "hz_docking_port_1"),
        ("origin", f"{hb1[0] - 64.0:.2f} {hull_cy:.2f} {deck_parts[0]['entryOrigin'][2]:.2f}"),
        ("hub02_generated", "1"),
        ("hub02_role", "bulkhead_docking_port"),
    ])

    # Layer 2: Continuous vertical 3D turbolift shaft + landing func_door pairs + physical script_object cab
    shaft = layout["turboliftShaft"]
    sx, sy = shaft["x"], shaft["y"]
    for dp in deck_parts:
        eorg = dp["entryOrigin"]
        _emit_hollow_tube(
            gltf, bin_bytes, planes, sides, world_brushes,
            f"hub02_tl_spur_s{dp['index']}", mat_wall, mat_floor,
            (eorg[0], eorg[1], eorg[2]), (sx, sy, eorg[2]),
            width=112.0, clear_height=128.0,
        )

    # Layer 3: Crawl-height (52u collision clearance, crouch-passable crouchMaxZ=49) Jefferies tubes + ladder shafts
    jeff = layout["jefferiesShaft"]
    jx, jy = jeff["x"], jeff["y"]
    for dp in deck_parts:
        eorg = dp["entryOrigin"]
        jz = eorg[2]
        _emit_hollow_tube(
            gltf, bin_bytes, planes, sides, world_brushes,
            f"hub02_jeff_s{dp['index']}", mat_jeff, mat_jeff,
            (eorg[0], eorg[1], jz), (jx, jy, jz),
            width=64.0, clear_height=52.0, wall_thick=12.0,
        )
        # 96x96x52 Jefferies junction landing floor & ceiling so ladder endpoints sit well clear of walls
        jfloor_b0 = (jx - 48.0, jy - 48.0, jz - 12.0)
        jfloor_b1 = (jx + 48.0, jy + 48.0, jz)
        _append_box_mesh_to_glb(gltf, bin_bytes, f"hub02_jeff_pad_s{dp['index']}", mat_jeff, jfloor_b0, jfloor_b1, 0, 0, False)
        _append_box_brush(planes, sides, world_brushes, jfloor_b0, jfloor_b1, CONTENTS_SOLID, 0, 0)
        jceil_b0 = (jx - 48.0, jy - 48.0, jz + 52.0)
        jceil_b1 = (jx + 48.0, jy + 48.0, jz + 64.0)
        _append_box_mesh_to_glb(gltf, bin_bytes, f"hub02_jeff_ceil_s{dp['index']}", mat_jeff, jceil_b0, jceil_b1, 0, 0, False)
        _append_box_brush(planes, sides, world_brushes, jceil_b0, jceil_b1, CONTENTS_SOLID, 0, 0)

    # Finalize world model 0 brush range and shift existing submodel firstBrush offsets cleanly.
    w0_total = len(world_brushes)
    if model_lines:
        m0 = model_lines[0]
        sub_delta = w0_total - orig_w0_end
        model_lines[0] = (
            min(layout["lightgridBoundsMin"][0], sky_min[0]),
            min(layout["lightgridBoundsMin"][1], sky_min[1]),
            min(layout["lightgridBoundsMin"][2], sky_min[2]),
            max(layout["lightgridBoundsMax"][0], sky_max[0]),
            max(layout["lightgridBoundsMax"][1], sky_max[1]),
            max(layout["lightgridBoundsMax"][2], sky_max[2]),
            0, w0_total, m0[8],
        )
        for mi in range(1, len(model_lines)):
            ml = model_lines[mi]
            if mi not in origin_submodels:
                pi = submodel_part_map.get(mi)
                if pi is None:
                    pi = find_part_for_point((0.5 * (ml[0] + ml[3]), 0.5 * (ml[1] + ml[4]), 0.5 * (ml[2] + ml[5])))
                dx, dy, dz = delta_offsets.get(pi, (0.0, 0.0, 0.0))
                model_lines[mi] = (ml[0] + dx, ml[1] + dy, ml[2] + dz, ml[3] + dx, ml[4] + dy, ml[5] + dz, ml[6] + sub_delta, ml[7], ml[8])
            else:
                model_lines[mi] = (ml[0], ml[1], ml[2], ml[3], ml[4], ml[5], ml[6] + sub_delta, ml[7], ml[8])
    else:
        model_lines.append((
            min(layout["lightgridBoundsMin"][0], sky_min[0]),
            min(layout["lightgridBoundsMin"][1], sky_min[1]),
            min(layout["lightgridBoundsMin"][2], sky_min[2]),
            max(layout["lightgridBoundsMax"][0], sky_max[0]),
            max(layout["lightgridBoundsMax"][1], sky_max[1]),
            max(layout["lightgridBoundsMax"][2], sky_max[2]),
            0, w0_total, CONTENTS_SOLID,
        ))

    # Append dynamic submodels (one unique landing door + call trigger per deck Z, turbolift cab, vertical ladders).
    unique_landings = group_unique_deck_landings(deck_parts)
    for ld in unique_landings:
        pidx = ld["primary"]["index"]
        lz = ld["z"]
        door_model_idx = len(model_lines)
        dmin = (sx - 48.0, sy - 48.0, lz)
        dmax = (sx + 48.0, sy - 32.0, lz + 104.0)
        d_first = w0_total + len(sub_brushes)
        _append_box_mesh_to_glb(gltf, bin_bytes, f"hub02_tl_door_s{pidx}", mat_wall, dmin, dmax, model_idx=door_model_idx)
        _append_box_brush(planes, sides, sub_brushes, dmin, dmax, CONTENTS_SOLID, 0, 0)
        model_lines.append((dmin[0], dmin[1], dmin[2], dmax[0], dmax[1], dmax[2], d_first, 1, CONTENTS_SOLID))
        ents.append([
            ("classname", "func_door"),
            ("targetname", f"tl_door_s{pidx}"),
            ("model", f"*{door_model_idx}"),
            ("angle", "0"),
            ("wait", "-1"),
            ("hub02_generated", "1"),
        ])

        # Live turbolift landing call panel trigger_use calling turbolift_call_d<deck>
        call_model_idx = len(model_lines)
        cmin = (sx - 64.0, sy - 80.0, lz + 16.0)
        cmax = (sx - 32.0, sy - 48.0, lz + 88.0)
        c_first = w0_total + len(sub_brushes)
        _append_box_brush(planes, sides, sub_brushes, cmin, cmax, CONTENTS_TRIGGER, 0, 0)
        model_lines.append((cmin[0], cmin[1], cmin[2], cmax[0], cmax[1], cmax[2], c_first, 1, CONTENTS_TRIGGER))
        ents.append([
            ("classname", "trigger_use"),
            ("targetname", f"hz_tl_call_d{ld['deck']}"),
            ("model", f"*{call_model_idx}"),
            ("thread", f"turbolift_call_d{ld['deck']}"),
            ("hub02_generated", "1"),
        ])

    # Turbolift cab script_object uses origin-relative local geometry so ent.origin + local == world position.
    cab_model_idx = len(model_lines)
    d1_z = unique_landings[0]["z"]
    cab_min = (-64.0, -64.0, -16.0)
    cab_max = (64.0, 64.0, 0.0)
    cab_first = w0_total + len(sub_brushes)
    _append_box_mesh_to_glb(gltf, bin_bytes, "hub02_tl_cab", mat_floor, cab_min, cab_max, model_idx=cab_model_idx)
    _append_box_brush(planes, sides, sub_brushes, cab_min, cab_max, CONTENTS_SOLID, 0, 0)
    model_lines.append((cab_min[0], cab_min[1], cab_min[2], cab_max[0], cab_max[1], cab_max[2], cab_first, 1, CONTENTS_SOLID))
    ents.append([
        ("classname", "script_object"),
        ("targetname", "hz_turbolift_cab"),
        ("model", f"*{cab_model_idx}"),
        ("origin", f"{sx:.2f} {sy:.2f} {d1_z:.2f}"),
        ("hub02_generated", "1"),
    ])

    # Cab interior cycle trigger_use bound to hz_tl_cab_cycle -> turbolift_travel_to(nextDeck)
    cab_trig_idx = len(model_lines)
    ct_min = (sx + 32.0, sy - 16.0, d1_z + 16.0)
    ct_max = (sx + 64.0, sy + 16.0, d1_z + 88.0)
    ct_first = w0_total + len(sub_brushes)
    _append_box_brush(planes, sides, sub_brushes, ct_min, ct_max, CONTENTS_TRIGGER, 0, 0)
    model_lines.append((ct_min[0], ct_min[1], ct_min[2], ct_max[0], ct_max[1], ct_max[2], ct_first, 1, CONTENTS_TRIGGER))
    ents.append([
        ("classname", "trigger_use"),
        ("targetname", "hz_tl_call_cab"),
        ("model", f"*{cab_trig_idx}"),
        ("thread", "hz_tl_cab_cycle"),
        ("hub02_generated", "1"),
    ])

    # Vertical Jefferies ladders ONLY between adjacent unique deck Z landings (>= 64u vertical span).
    lad_out_idx = 0
    for li in range(len(unique_landings) - 1):
        upper_z = unique_landings[li]["z"]
        lower_z = unique_landings[li + 1]["z"]
        top_z = max(upper_z, lower_z)
        bot_z = min(upper_z, lower_z)
        if (top_z - bot_z) < 64.0:
            continue
        lad_idx = len(model_lines)
        lmin = (jx - 16.0, jy - 16.0, bot_z)
        lmax = (jx + 16.0, jy + 16.0, top_z + 48.0)
        l_first = w0_total + len(sub_brushes)
        _append_box_brush(planes, sides, sub_brushes, lmin, lmax, CONTENTS_LADDER, 0, 0)
        model_lines.append((lmin[0], lmin[1], lmin[2], lmax[0], lmax[1], lmax[2], l_first, 1, CONTENTS_LADDER))
        ents.append([
            ("classname", "trigger_ladder"),
            ("targetname", f"hz_jeff_ladder_{lad_out_idx}"),
            ("model", f"*{lad_idx}"),
            ("angle", "0"),
            ("ladder_bottom", f"{jx:.2f} {jy:.2f} {bot_z + 4.0:.2f}"),
            ("ladder_top", f"{jx:.2f} {jy:.2f} {top_z + 4.0:.2f}"),
            ("hub02_generated", "1"),
        ])
        lad_out_idx += 1

    brushes = world_brushes + sub_brushes

    # 10. Write updated scene.glb, entities.src, collision.src, level.src, stitch_manifest.json
    _write_glb(glb_path, gltf, bin_bytes)
    ent_path.write_text(_format_entities(ents), encoding="utf-8")

    # Write level.src
    rebuilt_lvl = []
    inserted_models = False
    for line in other_lvl_lines:
        if not inserted_models and line.startswith(("region ", "area_cell ", "vis_header ", "sky ", "fog ", "flare ")):
            for m in model_lines:
                rebuilt_lvl.append(
                    f"model {m[0]:.7g} {m[1]:.7g} {m[2]:.7g} {m[3]:.7g} {m[4]:.7g} {m[5]:.7g} {m[6]} {m[7]} {m[8]}"
                )
            inserted_models = True
        rebuilt_lvl.append(line)
    if not inserted_models:
        for m in model_lines:
            rebuilt_lvl.append(
                f"model {m[0]:.7g} {m[1]:.7g} {m[2]:.7g} {m[3]:.7g} {m[4]:.7g} {m[5]:.7g} {m[6]} {m[7]} {m[8]}"
            )
    lvl_path.write_text("\n".join(rebuilt_lvl) + "\n", encoding="utf-8")

    # Write collision.src
    col_out = ["df3_collision 1"]
    for nx, ny, nz, dist in planes:
        col_out.append(f"plane {nx:.7g} {ny:.7g} {nz:.7g} {dist:.7g}")
    for pnum, sfl, mid in sides:
        col_out.append(f"side {pnum} {sfl} {mid}")
    for fs, sc, cf, bmin, bmax in brushes:
        col_out.append(
            f"brush {fs} {sc} {cf} {bmin[0]:.7g} {bmin[1]:.7g} {bmin[2]:.7g} {bmax[0]:.7g} {bmax[1]:.7g} {bmax[2]:.7g}"
        )
    for cf, sf, midx, c_mi, cverts, ctris in colmeshes:
        hdr = f"colmesh {cf} {sf} {midx}" + (f" {c_mi}" if c_mi != 0 else "")
        col_out.append(hdr)
        for vx, vy, vz in cverts:
            col_out.append(f"cv {vx:.7g} {vy:.7g} {vz:.7g}")
        for t0, t1, t2 in ctris:
            col_out.append(f"ct {t0} {t1} {t2}")
        col_out.append("end")
    col_out.extend(col_tail_lines)
    col_path.write_text("\n".join(col_out) + "\n", encoding="utf-8")

    # Update stitch_manifest.json
    for p in parts:
        lp = layout_by_idx[int(p["index"])]
        p["offset"] = lp["offset"]
        p["playableMins"] = lp["worldMins"]
        p["playableMaxs"] = lp["worldMaxs"]
        p["entryOrigin"] = lp["entryOrigin"]
        p["deck"] = lp["deck"]
        p["is_holodeck_annex"] = lp["is_holodeck_annex"]
    manifest["msd"] = {
        "shipClass": layout["shipClass"],
        "hullDimensions": layout["hullDimensions"],
        "deckSpacing": layout["deckSpacing"],
        "deckCount": layout["deckCount"],
        "lightgridBoundsMin": layout["lightgridBoundsMin"],
        "lightgridBoundsMax": layout["lightgridBoundsMax"],
    }
    manifest_path.write_text(json.dumps(manifest, indent=2, ensure_ascii=True) + "\n", encoding="utf-8")

    # 11. Generate HUB-03 + HOLO-01 rebind script & patch HUB02_REBIND block
    rebind_rel = f"maps/generated/{world_id}_hub_rebind.dfscript"
    rebind_path = groot / rebind_rel
    rebind_path.parent.mkdir(parents=True, exist_ok=True)
    rebind_path.write_text(generate_hub_rebind_script(world_id, layout), encoding="utf-8")
    update_world_script_rebind_block(groot / "maps" / f"{world_id}.dfscript", world_id, rebind_rel)

    return layout


def run_self_test() -> int:
    """Self-test canonical MSD layout math and synthetic level/src apply without touching repo/data."""
    voy_parts = [
        {"index": 0, "map": "tour/deck01", "localMins": [-5846.4, -5324.4, -5858.0], "localMaxs": [-4236.9, -4558.8, -5607.15], "localEntry": [-5298.3, -4644.35, -5805.8]},
        {"index": 1, "map": "tour/deck02", "localMins": [-5904.4, -5892.8, -5811.6], "localMaxs": [-2760.8, -510.4, -5475.2], "localEntry": [-3578.6, -2302.6, -5753.6]},
        {"index": 2, "map": "tour/deck03", "localMins": [-5765.2, -5817.4, -5846.4], "localMaxs": [-2981.2, -3259.6, -5657.9], "localEntry": [-4373.2, -4976.4, -5846.4]},
        {"index": 3, "map": "tour/deck04", "localMins": [-5816.0, -5855.1, -5834.8], "localMaxs": [-2705.7, -1577.6, -5457.8], "localEntry": [-5707.2, -4028.1, -5742.0]},
        {"index": 4, "map": "tour/deck05", "localMins": [-5872.5, -5875.4, -5846.4], "localMaxs": [-3262.5, -4222.4, -5657.9], "localEntry": [-5463.6, -5747.8, -5846.4]},
        {"index": 5, "map": "tour/deck08", "localMins": [-5881.2, -5904.4, -5475.2], "localMaxs": [-1078.8, -2702.8, -4872.0], "localEntry": [-3288.6, -4442.8, -5463.6]},
        {"index": 6, "map": "tour/deck09", "localMins": [-5892.8, -5875.4, -5898.6], "localMaxs": [-3920.8, -1832.8, -3712.0], "localEntry": [-4657.4, -5222.9, -4222.4]},
        {"index": 7, "map": "tour/deck10", "localMins": [-5885.5, -5881.2, -5846.4], "localMaxs": [-1925.6, -4292.0, -5196.8], "localEntry": [-5817.4, -5347.6, -5521.6]},
        {"index": 8, "map": "tour/deck11", "localMins": [-5910.2, -5891.3, -5866.7], "localMaxs": [-3952.7, -4074.5, -5301.2], "localEntry": [-5518.7, -5794.2, -5788.4]},
        {"index": 9, "map": "tour/deck15", "localMins": [-5869.6, -5921.8, -5765.2], "localMaxs": [-4222.4, -4615.3, -5328.7], "localEntry": [-5568.0, -5106.9, -5765.2]},
        {"index": 10, "map": "_brig", "localMins": [-458.2, -472.7, 0.0], "localMaxs": [391.5, 452.4, 185.6], "localEntry": [-232.0, 330.6, 0.0]},
        {"index": 11, "map": "_holodeck_firingrange", "localMins": [-1484.8, -1484.8, -742.4], "localMaxs": [1484.8, 1484.8, 661.2], "localEntry": [46.4, 11.6, 0.0]},
    ]
    ent_parts = [
        {"index": 0, "map": "ent-deck1_bridge", "localMins": [1386.0, -5996.0, -48.0], "localMaxs": [2480.0, -4394.0, 299.0], "localEntry": [1512.0, -4753.0, 0.0]},
        {"index": 1, "map": "ent-deck7a", "localMins": [-11768.0, -2440.0, -112.0], "localMaxs": [-9704.0, 1272.0, 296.0], "localEntry": [-9928.0, 768.0, 0.0]},
        {"index": 2, "map": "ent-deck7b", "localMins": [-13760.0, -8296.0, -640.0], "localMaxs": [-8384.0, -3050.0, 416.0], "localEntry": [-9696.0, -3560.0, 4.0]},
        {"index": 3, "map": "ent-deck7c", "localMins": [-11700.0, -2532.0, -8.0], "localMaxs": [-9176.0, 1996.0, 192.0], "localEntry": [-9928.0, 768.0, 4.0]},
        {"index": 4, "map": "ent-deck8", "localMins": [-12840.0, -2741.0, -8.0], "localMaxs": [-9252.0, 200.0, 232.0], "localEntry": [-12216.0, -2241.0, 0.0]},
        {"index": 5, "map": "ent-deck11", "localMins": [-11716.0, -1508.0, -256.0], "localMaxs": [-9208.0, 2060.0, 320.0], "localEntry": [-9928.0, 1.0, 0.0]},
        {"index": 6, "map": "ent-deck16_engineering", "localMins": [-3848.0, -1664.0, -208.0], "localMaxs": [-755.0, 1024.0, 800.0], "localEntry": [-1242.0, -447.0, 0.0]},
        {"index": 7, "map": "ent-training1", "localMins": [420.0, -1090.0, -322.0], "localMaxs": [6096.0, 2592.0, 638.0], "localEntry": [1952.0, 1728.0, 174.0]},
    ]

    for wid, pdata in (("uss_voyager", voy_parts), ("uss_enterprise_e", ent_parts)):
        lay = compute_canonical_msd_layout(wid, pdata)
        parts = lay["parts"]
        # Verify 0 3D AABB overlaps across all parts
        for i in range(len(parts)):
            for j in range(i + 1, len(parts)):
                if aabbs_overlap(
                    tuple(parts[i]["worldMins"]),
                    tuple(parts[i]["worldMaxs"]),
                    tuple(parts[j]["worldMins"]),
                    tuple(parts[j]["worldMaxs"]),
                    1.0,
                ):
                    raise AssertionError(f"{wid}: 3D overlap between {parts[i]['map']} and {parts[j]['map']}")
        # Verify descending deck Z order across interior decks
        decks = [p for p in parts if p["is_holodeck_annex"] == 0]
        for i in range(len(decks)):
            for j in range(i + 1, len(decks)):
                if decks[i]["deck"] < decks[j]["deck"]:
                    if decks[i]["entryOrigin"][2] <= decks[j]["entryOrigin"][2]:
                        raise AssertionError(f"{wid}: deck {decks[i]['deck']} not above deck {decks[j]['deck']}")
        # Verify annex isolation outside lightgrid bounds
        lg0, lg1 = lay["lightgridBoundsMin"], lay["lightgridBoundsMax"]
        for p in parts:
            if p["is_holodeck_annex"] == 1:
                if aabbs_overlap(tuple(p["worldMins"]), tuple(p["worldMaxs"]), tuple(lg0), tuple(lg1), 0.0):
                    raise AssertionError(f"{wid}: annex {p['map']} overlaps ship lightgrid bounds")

        rebind = generate_hub_rebind_script(wid, lay)
        assert "turbolift_travel_to" in rebind and "$hz_turbolift_cab.movetopos" in rebind

    # Synthetic disk apply round-trip in temp dir
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        src_dir = root / "ef2/level/src/uss_enterprise_e"
        src_dir.mkdir(parents=True)
        gltf = {"asset": {"version": "2.0"}, "buffers": [{"byteLength": 0}], "bufferViews": [], "accessors": [], "materials": [], "meshes": [], "nodes": [], "scenes": [{"nodes": []}]}
        bdata = bytearray()
        _append_box_mesh_to_glb(gltf, bdata, "p0_m0_0", "texture/common/skyportal", (-100, -100, -10), (100, 100, 100), 0, SURF_SKY)
        _append_box_mesh_to_glb(gltf, bdata, "p0_m0_1", "texture/enterprise/floor", (1400, -5000, -16), (1800, -4500, 0), 0, 0)
        _append_box_mesh_to_glb(gltf, bdata, "p1_m0_0", "texture/enterprise/floor", (-10000, -1000, -5392), (-9600, 1000, -5376), 0, 0)
        _write_glb(src_dir / "scene.glb", gltf, bdata)
        (src_dir / "level.src").write_text(
            "df3_level 1\ngrid_size 64 64 128\nglobal_fog -1\narea_count 1\n"
            "material \"texture/enterprise/floor\" 0 1\n"
            "model -12000 -6000 -6000 2500 500 500 0 1 1\n",
            encoding="utf-8",
        )
        (src_dir / "collision.src").write_text(
            "df3_collision 1\nplane 1 0 0 100\nplane -1 0 0 100\nplane 0 1 0 100\nplane 0 -1 0 100\nplane 0 0 1 100\nplane 0 0 -1 100\n"
            "side 0 8192 0\nside 1 8192 0\nside 2 8192 0\nside 3 8192 0\nside 4 8192 0\nside 5 8192 0\n"
            "brush 0 6 1 -100 -100 -10 -10 10 100\n",
            encoding="utf-8",
        )
        (src_dir / "entities.src").write_text(
            '{\n"classname" "worldspawn"\n}\n'
            '{\n"classname" "func_teleportdest"\n"targetname" "stitch_map_ent_deck1_bridge"\n"origin" "1512 -4753 0"\n"stitch_part" "0"\n"stitch_mins" "1386 -5996 -48"\n"stitch_maxs" "2480 -4394 299"\n}\n'
            '{\n"classname" "func_teleportdest"\n"targetname" "stitch_map_ent_deck7a"\n"origin" "-9928 768 -5376"\n"stitch_part" "1"\n"stitch_mins" "-10000 -1000 -5400"\n"stitch_maxs" "-9600 1000 -5000"\n}\n',
            encoding="utf-8",
        )
        (src_dir / "stitch_manifest.json").write_text(json.dumps({
            "world": "uss_enterprise_e",
            "game": "ef2",
            "hub": True,
            "parts": [
                {"index": 0, "map": "ent-deck1_bridge", "id": "ent_deck1_bridge", "prefix": "", "offset": [0, 0, 0], "playableMins": [1386, -5996, -48], "playableMaxs": [2480, -4394, 299], "entryOrigin": [1512, -4753, 0], "entryAngle": 315},
                {"index": 1, "map": "ent-deck7a", "id": "ent_deck7a", "prefix": "s1_", "offset": [0, 0, -5376], "playableMins": [-10000, -1000, -5392], "playableMaxs": [-9600, 1000, -5376], "entryOrigin": [-9928, 768, -5376], "entryAngle": 135},
                {"index": 2, "map": "ent-deck7b", "id": "ent_deck7b", "prefix": "s2_", "offset": [0, 0, 16032], "playableMins": [-11000, -6000, 15392], "playableMaxs": [-8500, -3500, 16448], "entryOrigin": [-9696, -3560, 16036], "entryAngle": 45},
                {"index": 3, "map": "ent-deck7c", "id": "ent_deck7c", "prefix": "s3_", "offset": [0, 0, -7496], "playableMins": [-11000, -2500, -7504], "playableMaxs": [-9100, 1900, -7304], "entryOrigin": [-9928, 768, -7492], "entryAngle": 135},
                {"index": 4, "map": "ent-deck8", "id": "ent_deck8", "prefix": "s4_", "offset": [0, 0, -12872], "playableMins": [-12840, -2741, -12880], "playableMaxs": [-9252, 200, -12640], "entryOrigin": [-12216, -2241, -12872], "entryAngle": 315},
                {"index": 5, "map": "ent-deck11", "id": "ent_deck11", "prefix": "s5_", "offset": [0, 0, -19016], "playableMins": [-11716, -1508, -19272], "playableMaxs": [-9208, 2060, -18696], "entryOrigin": [-9928, 1, -19016], "entryAngle": 135},
                {"index": 6, "map": "ent-deck16_engineering", "id": "ent_deck16_engineering", "prefix": "s6_", "offset": [40000, 0, -192], "playableMins": [36152, -1664, -400], "playableMaxs": [39245, 1024, 608], "entryOrigin": [38758, -447, -192], "entryAngle": 225},
                {"index": 7, "map": "ent-training1", "id": "ent_training1", "prefix": "s7_", "offset": [47000, -64000, -2230], "playableMins": [47420, -65090, -2552], "playableMaxs": [53096, -61408, -1592], "entryOrigin": [48952, -62272, -2056], "entryAngle": 270},
            ],
        }), encoding="utf-8")
        (root / "ef2/maps").mkdir(parents=True)
        (root / "ef2/maps/uss_enterprise_e.dfscript").write_text(
            "@version 1\n@kind script\n# === HUB02_REBIND_BEGIN ===\n# placeholder\n# === HUB02_REBIND_END ===\n",
            encoding="utf-8",
        )
        res = apply_hub02_layout(root, "ef2", "uss_enterprise_e")
        rebind_txt = (root / "ef2/maps/generated/uss_enterprise_e_hub_rebind.dfscript").read_text(encoding="utf-8")
        assert rebind_txt.count("if ( targetDeck == 7 )") == 1
        assert "turbolift_call_d7" in rebind_txt and "thread turbolift_travel_to(" in rebind_txt
        ent_txt = (src_dir / "entities.src").read_text(encoding="utf-8")
        assert '"_lightgrid_bounds"' in ent_txt
        assert '"hz_turbolift_cab"' in ent_txt
        assert '"trigger_ladder"' in ent_txt
        assert '"hz_outer_hull"' in ent_txt
        assert '"hz_tl_call_d7"' in ent_txt
        assert ent_txt.count('"tl_door_s') == 5
        assert ent_txt.count('"hz_jeff_ladder_') == 4
        scr_txt = (root / "ef2/maps/uss_enterprise_e.dfscript").read_text(encoding="utf-8")
        assert '@include "maps/generated/uss_enterprise_e_hub_rebind.dfscript"' in scr_txt
        # Verify p0_m0_0 skyportal was stripped while hub02_outer_skybox was added
        g_out, _ = _read_glb(src_dir / "scene.glb")
        assert g_out["meshes"][0]["primitives"] == []
        assert any(m.get("name") == "hub02_outer_skybox" for m in g_out["meshes"])
        assert len(res["parts"]) == 8

    print("ef_hub02_layout: self-test OK")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="HUB-02 canonical MSD hub layout & network builder.")
    ap.add_argument("--data-root", type=Path, default=Path("/home/ivan/eliteforce/data"))
    ap.add_argument("--world", choices=["uss_voyager", "uss_enterprise_e", "all"], default="all")
    ap.add_argument("--groups-json", type=Path, default=GROUPS_JSON)
    ap.add_argument("--rebind-only", action="store_true",
                    help="Only re-wire maps/<world>.dfscript HUB02_REBIND block without touching level/src geometry")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    if args.self_test:
        return run_self_test()

    targets = [("ef1", "uss_voyager"), ("ef2", "uss_enterprise_e")]
    if args.world != "all":
        targets = [t for t in targets if t[1] == args.world]

    for game, wid in targets:
        if args.rebind_only:
            rebind_rel = f"maps/generated/{wid}_hub_rebind.dfscript"
            scr_path = args.data_root / game / "maps" / f"{wid}.dfscript"
            ok = update_world_script_rebind_block(scr_path, wid, rebind_rel)
            print(f"ef_hub02_layout: {game}/{wid} rebind-only ok={ok}")
        else:
            lay = apply_hub02_layout(args.data_root, game, wid, args.groups_json)
            print(f"ef_hub02_layout: {game}/{wid} ok (parts={len(lay['parts'])} shipClass={lay['shipClass']})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
