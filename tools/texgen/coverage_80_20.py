#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================
"""Measure 80/20 texture/material coverage across compiled .dfw maps (AST-10).

Reads DFW v1/v2 MATS + CLST + GEOM chunks directly and computes exact visible
world surface area, triangle count, map frequency, and current PBR coverage
across data/{shared,ja,jo}/ so PBR authoring prioritizes the highest-impact
textures first.

Usage:
    python3 tools/texgen/coverage_80_20.py --data-root data --game both --top 30
    python3 tools/texgen/coverage_80_20.py --data-root data --game ja --tsv /tmp/ja_cov.tsv
    python3 tools/texgen/coverage_80_20.py --selftest
"""

from __future__ import annotations

import argparse
import dataclasses
import json
import math
import os
import struct
import sys
import tempfile
from pathlib import Path

import numpy as np

DFW_MAGIC = b"DFW\x00"
SURF_SKY = 0x00002000
SURF_NODRAW = 0x00200000
ATTR_UV1 = 1 << 0
ATTR_UV2 = 1 << 1
ATTR_COLOR = 1 << 2
ATTR_TANGENT = 1 << 3

IMAGE_EXTS = (".ktx2", ".png", ".tga", ".jpg", ".jpeg")


@dataclasses.dataclass
class MaterialStats:
    name: str
    area: float = 0.0
    triangles: int = 0
    clusters: int = 0
    maps: set[str] = dataclasses.field(default_factory=set)
    pbr_status: str = "missing"


def _read_u16(buf: memoryview, pos: int) -> tuple[int, int]:
    return struct.unpack_from("<H", buf, pos)[0], pos + 2


def _read_u32(buf: memoryview, pos: int) -> tuple[int, int]:
    return struct.unpack_from("<I", buf, pos)[0], pos + 4


def _read_dfw_string(buf: memoryview, pos: int) -> tuple[str, int]:
    slen, pos = _read_u16(buf, pos)
    s = bytes(buf[pos : pos + slen]).decode("utf-8", errors="replace")
    pos += slen
    pos = (pos + 3) & ~3
    return s, pos


def _tri_area(p0: tuple[float, float, float], p1: tuple[float, float, float], p2: tuple[float, float, float]) -> float:
    ax, ay, az = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
    bx, by, bz = p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]
    cx = ay * bz - az * by
    cy = az * bx - ax * bz
    cz = ax * by - ay * bx
    return 0.5 * math.sqrt(cx * cx + cy * cy + cz * cz)


def parse_dfw_material_usage(path: Path, include_system: bool = False) -> dict[str, tuple[float, int, int]]:
    """Return {material_name: (area, triangles, clusters)} from a .dfw file."""
    raw = path.read_bytes()
    if len(raw) < 16 or raw[:4] != DFW_MAGIC:
        raise ValueError(f"{path}: not a DFW file")

    buf = memoryview(raw)
    _major, _minor, chunk_count = struct.unpack_from("<HHI", buf, 4)
    chunks: dict[bytes, tuple[int, int]] = {}
    tpos = 16
    for _ in range(chunk_count):
        fourcc = bytes(buf[tpos : tpos + 4])
        offset, size = struct.unpack_from("<II", buf, tpos + 4)
        chunks[fourcc] = (offset, size)
        tpos += 12

    if b"MATS" not in chunks or b"CLST" not in chunks or b"GEOM" not in chunks:
        return {}

    # Parse MATS
    m_off, m_sz = chunks[b"MATS"]
    mbuf = buf[m_off : m_off + m_sz]
    m_count, mp = _read_u32(mbuf, 0)
    materials: list[tuple[str, int]] = []
    for _ in range(m_count):
        name, mp = _read_dfw_string(mbuf, mp)
        sflags, _cflags = struct.unpack_from("<II", mbuf, mp)
        mp += 8
        materials.append((name.lower(), sflags))

    # Parse CLST + GEOM in lockstep
    c_off, c_sz = chunks[b"CLST"]
    g_off, g_sz = chunks[b"GEOM"]
    cbuf = buf[c_off : c_off + c_sz]
    gbuf = buf[g_off : g_off + g_sz]

    c_count, cp = _read_u32(cbuf, 0)
    g_count, gp = _read_u32(gbuf, 0)
    if c_count != g_count:
        raise ValueError(f"{path}: CLST count {c_count} != GEOM count {g_count}")

    usage: dict[str, list[float]] = {}

    for _ in range(c_count):
        (_reg, _mod, mat_idx, attr_bits, sflags, _fog, _lm, _pad) = struct.unpack_from("<IIIIIihH", cbuf, cp)
        cp += 28
        # mins[3], maxs[3]
        cp += 24
        vcount, lod_count = struct.unpack_from("<II", cbuf, cp)
        cp += 8
        lod_indices: list[int] = []
        for _ in range(lod_count):
            _max_err, icount = struct.unpack_from("<fI", cbuf, cp)
            cp += 8
            lod_indices.append(icount)

        pos_off = gp
        gp += vcount * 12  # positions (f32[3])
        gp += vcount * 12  # normals (f32[3])
        gp += vcount * 8   # uv0 (f32[2])
        if attr_bits & ATTR_UV1:
            gp += vcount * 8
        if attr_bits & ATTR_UV2:
            gp += vcount * 8
        if attr_bits & ATTR_COLOR:
            gp += vcount * 4
        if attr_bits & ATTR_TANGENT:
            gp += vcount * 16

        lod0_off = gp
        for icount in lod_indices:
            gp += icount * 4

        if mat_idx >= len(materials):
            continue
        mat_name, mat_sflags = materials[mat_idx]
        all_flags = sflags | mat_sflags
        if not include_system:
            if (all_flags & (SURF_SKY | SURF_NODRAW)) != 0:
                continue
            if (
                mat_name.startswith("textures/system/")
                or mat_name.startswith("texture/system/")
                or mat_name.startswith("system/")
                or mat_name.startswith("textures/fogs/")
                or mat_name.startswith("texture/fogs/")
                or mat_name.startswith("textures/skies/")
                or mat_name.startswith("texture/skies/")
                or mat_name.startswith("textures/common/")
                or mat_name.startswith("texture/common/")
                or mat_name == "noshader"
            ):
                continue

        ic0 = lod_indices[0] if lod_indices else 0
        tris = ic0 // 3
        area = 0.0
        if tris > 0 and vcount > 0:
            # Vectorized LOD0 triangle area sum via numpy (~100x faster across 44 maps).
            pos = np.frombuffer(gbuf, dtype="<f4", count=vcount * 3, offset=pos_off).reshape((vcount, 3))
            idx_arr = np.frombuffer(gbuf, dtype="<u4", count=tris * 3, offset=lod0_off).reshape((tris, 3))
            valid = (idx_arr[:, 0] < vcount) & (idx_arr[:, 1] < vcount) & (idx_arr[:, 2] < vcount)
            if np.any(valid):
                vi = idx_arr[valid]
                p0 = pos[vi[:, 0]]
                p1 = pos[vi[:, 1]]
                p2 = pos[vi[:, 2]]
                cross = np.cross(p1 - p0, p2 - p0)
                area = float(0.5 * np.linalg.norm(cross, axis=1).sum())

        slot = usage.get(mat_name)
        if slot is None:
            usage[mat_name] = [area, tris, 1]
        else:
            slot[0] += area
            slot[1] += tris
            slot[2] += 1

    return {k: (v[0], int(v[1]), int(v[2])) for k, v in usage.items()}


def _strip_textures_prefix(mat_name: str) -> str:
    n = mat_name.replace("\\", "/").lower().lstrip("/")
    if n.startswith("textures/"):
        return n[len("textures/"):]
    if n.startswith("texture/"):
        return n[len("texture/"):]
    return n


def build_asset_index(data_root: Path, layers: tuple[str, ...]) -> tuple[dict[str, Path], set[str]]:
    """Index texture/material trees in a single os.walk pass (avoids slow per-material stat on 9p)."""
    dfms: dict[str, Path] = {}
    images: set[str] = set()
    for layer in layers:
        for sub in ("texture", "textures", "material", "materials"):
            root = data_root / layer / sub
            if not root.is_dir():
                continue
            for base, _dirs, files in os.walk(root):
                rel_dir = os.path.relpath(base, root).replace("\\", "/").lower()
                if rel_dir == ".":
                    rel_dir = ""
                for name in files:
                    low = name.lower()
                    stem, ext = os.path.splitext(low)
                    key = f"{rel_dir}/{stem}" if rel_dir else stem
                    if ext == ".dfm":
                        dfms.setdefault(key, Path(base) / name)
                    elif ext in IMAGE_EXTS:
                        images.add(key)
    return dfms, images


def classify_pbr_status(mat_name: str, dfms: dict[str, Path], images: set[str]) -> str:
    rel = _strip_textures_prefix(mat_name)
    dfm = dfms.get(rel)
    if dfm is not None:
        try:
            txt = dfm.read_text(encoding="utf-8", errors="ignore").lower()
        except OSError:
            txt = ""
        if ("normal " in txt or "normal_height " in txt) and "orm " in txt:
            return "dfm_pbr"
    if (rel + "_n") in images and (rel + "_orm") in images:
        return "suffix_pbr"
    if rel in images:
        return "albedo_only"
    if dfm is not None:
        return "shader_only"
    return "missing"


def analyze_data_root(data_root: Path, game: str, include_system: bool = False) -> tuple[list[MaterialStats], int]:
    games = ("jo", "ja") if game == "both" else (game,)
    combined: dict[str, MaterialStats] = {}
    map_count = 0

    for g in games:
        lvl_dir = data_root / g / "level"
        if not lvl_dir.is_dir():
            continue
        for dfw in sorted(lvl_dir.glob("*.dfw")):
            map_count += 1
            map_label = f"{g}/{dfw.stem}"
            usage = parse_dfw_material_usage(dfw, include_system=include_system)
            for mat, (area, tris, clst) in usage.items():
                st = combined.get(mat)
                if st is None:
                    st = MaterialStats(name=mat)
                    combined[mat] = st
                st.area += area
                st.triangles += tris
                st.clusters += clst
                st.maps.add(map_label)

    layers = tuple(games) + ("shared",)
    dfms, images = build_asset_index(data_root, layers)
    ranked = sorted(combined.values(), key=lambda s: (-s.area, -s.triangles, s.name))
    for st in ranked:
        st.pbr_status = classify_pbr_status(st.name, dfms, images)
    return ranked, map_count


def pareto_counts(ranked: list[MaterialStats], thresholds=(0.50, 0.80, 0.90)) -> dict[float, int]:
    total = sum(s.area for s in ranked)
    out: dict[float, int] = {}
    if total <= 0.0:
        for t in thresholds:
            out[t] = 0
        return out
    acc = 0.0
    for idx, st in enumerate(ranked, 1):
        acc += st.area
        frac = acc / total
        for t in thresholds:
            if t not in out and frac >= t:
                out[t] = idx
    for t in thresholds:
        out.setdefault(t, len(ranked))
    return out


def _write_synthetic_dfw(path: Path, mats: list[tuple[str, int, float]]) -> None:
    """Write a minimal valid DFW v2 file with 1 quad (2 tris) per material of area `area`."""
    def pack_str(s: str) -> bytes:
        b = s.encode("utf-8")
        pad = (-len(b) - 2) & 3
        return struct.pack("<H", len(b)) + b + (b"\x00" * pad)

    mats_buf = bytearray(struct.pack("<I", len(mats)))
    for name, sflags, _area in mats:
        mats_buf += pack_str(name)
        mats_buf += struct.pack("<II", sflags, 0)

    clst_buf = bytearray(struct.pack("<I", len(mats)))
    geom_buf = bytearray(struct.pack("<I", len(mats)))
    for idx, (_name, sflags, area) in enumerate(mats):
        side = math.sqrt(max(area, 0.0))
        clst_buf += struct.pack("<IIIIIihH", 0, 0, idx, 0, sflags, -1, -3, 0)
        clst_buf += struct.pack("<6f", 0.0, 0.0, 0.0, side, side, 0.0)
        clst_buf += struct.pack("<II", 4, 1)
        clst_buf += struct.pack("<fI", 0.0, 6)
        # 4 verts of a square side x side -> area = side * side
        verts = [(0.0, 0.0, 0.0), (side, 0.0, 0.0), (side, side, 0.0), (0.0, side, 0.0)]
        for v in verts:
            geom_buf += struct.pack("<fff", *v)
        for _ in range(4):
            geom_buf += struct.pack("<fff", 0.0, 0.0, 1.0)
        for _ in range(4):
            geom_buf += struct.pack("<ff", 0.0, 0.0)
        geom_buf += struct.pack("<6I", 0, 1, 2, 0, 2, 3)

    chunks = [(b"MATS", bytes(mats_buf)), (b"CLST", bytes(clst_buf)), (b"GEOM", bytes(geom_buf))]
    header_size = 16 + 12 * len(chunks)
    out = bytearray(struct.pack("<4sHHI3sB", DFW_MAGIC, 2, 0, len(chunks), b"DF3", 1))
    offset = (header_size + 3) & ~3
    payloads = bytearray()
    for fourcc, data in chunks:
        out += struct.pack("<4sII", fourcc, offset, len(data))
        payloads += data
        pad = (-len(data)) & 3
        payloads += b"\x00" * pad
        offset += len(data) + pad
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(out) + bytes(payloads))


def selftest() -> int:
    failures: list[str] = []

    def check(cond: bool, msg: str) -> None:
        print(("ok   " if cond else "FAIL ") + msg)
        if not cond:
            failures.append(msg)

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "data"
        _write_synthetic_dfw(
            root / "jo" / "level" / "test_map.dfw",
            [
                ("textures/stone/wall", 0, 8000.0),
                ("textures/metal/trim", 0, 1500.0),
                ("textures/decal/vent", 0, 500.0),
                ("textures/system/caulk", SURF_NODRAW, 99999.0),
            ],
        )
        # Create explicit .dfm PBR for wall
        dfm_p = root / "shared" / "texture" / "stone" / "wall.dfm"
        dfm_p.parent.mkdir(parents=True, exist_ok=True)
        dfm_p.write_text("@version 1\n@kind dfm\nalbedo textures/stone/wall\nnormal textures/stone/wall_n\norm textures/stone/wall_orm\n", encoding="utf-8")

        ranked, nmaps = analyze_data_root(root, "jo")
        check(nmaps == 1, "scanned 1 map")
        check(len(ranked) == 3, f"filtered out SURF_NODRAW system material (got {len(ranked)})")
        check(ranked[0].name == "textures/stone/wall" and abs(ranked[0].area - 8000.0) < 1.0,
              "top material area matches exact triangle math (8000.0)")
        check(ranked[0].pbr_status == "dfm_pbr", "explicit .dfm classified as dfm_pbr")
        check(ranked[1].pbr_status == "missing", "absent material classified as missing")
        p = pareto_counts(ranked)
        check(p[0.80] == 1 and p[0.90] == 2, f"80/20 pareto counts exact ({p})")

    if failures:
        print(f"coverage_80_20: {len(failures)} selftest failure(s)", file=sys.stderr)
        return 1
    print("coverage_80_20: selftest passed")
    return 0


def main(argv: list[str]) -> int:
    p = argparse.ArgumentParser(description="Measure 80/20 texture/material coverage across DFW maps (AST-10).")
    p.add_argument("--data-root", default="data", help="path to DF3 data/ root (default: data)")
    p.add_argument("--game", choices=("jo", "ja", "both"), default="both", help="which game(s) to scan")
    p.add_argument("--top", type=int, default=30, help="how many top materials to print (default: 30)")
    p.add_argument("--include-system", action="store_true", help="include sky/nodraw/system helper materials")
    p.add_argument("--tsv", help="write complete ranked table to TSV")
    p.add_argument("--json", dest="json_out", help="write complete report to JSON")
    p.add_argument("--selftest", action="store_true", help="run built-in self-tests")
    args = p.parse_args(argv[1:])

    if args.selftest:
        return selftest()

    data_root = Path(args.data_root)
    ranked, map_count = analyze_data_root(data_root, args.game, include_system=args.include_system)
    total_area = sum(s.area for s in ranked)
    pbr_area = sum(s.area for s in ranked if s.pbr_status in ("dfm_pbr", "suffix_pbr"))
    pareto = pareto_counts(ranked)

    print(
        f"coverage_80_20 ({args.game}): {map_count} map(s), {len(ranked)} visible material(s), "
        f"total_area={total_area:,.0f} sq.u, PBR_area={(100.0 * pbr_area / total_area if total_area else 0.0):.1f}%"
    )
    print(
        f"  Pareto: 50% area in top {pareto[0.50]}, 80% area in top {pareto[0.80]}, "
        f"90% area in top {pareto[0.90]} materials"
    )

    acc = 0.0
    print(f"  {'#':>4s}  {'cum%':>6s}  {'share%':>6s}  {'maps':>4s}  {'status':11s}  material")
    for idx, st in enumerate(ranked[: args.top], 1):
        share = (100.0 * st.area / total_area) if total_area else 0.0
        acc += share
        print(f"  {idx:4d}  {acc:5.1f}%  {share:5.2f}%  {len(st.maps):4d}  {st.pbr_status:11s}  {st.name}")

    if args.tsv:
        out = Path(args.tsv)
        out.parent.mkdir(parents=True, exist_ok=True)
        acc = 0.0
        with out.open("w", encoding="utf-8", newline="") as f:
            f.write("rank\tmaterial\tarea\tshare_pct\tcum_pct\ttriangles\tclusters\tmap_count\tpbr_status\n")
            for idx, st in enumerate(ranked, 1):
                share = (100.0 * st.area / total_area) if total_area else 0.0
                acc += share
                f.write(
                    f"{idx}\t{st.name}\t{st.area:.1f}\t{share:.4f}\t{acc:.4f}\t"
                    f"{st.triangles}\t{st.clusters}\t{len(st.maps)}\t{st.pbr_status}\n"
                )

    if args.json_out:
        out = Path(args.json_out)
        out.parent.mkdir(parents=True, exist_ok=True)
        payload = {
            "game": args.game,
            "map_count": map_count,
            "material_count": len(ranked),
            "total_area": total_area,
            "pbr_area_pct": (100.0 * pbr_area / total_area) if total_area else 0.0,
            "pareto": {str(int(k * 100)): v for k, v in pareto.items()},
            "materials": [
                {
                    "name": s.name,
                    "area": s.area,
                    "triangles": s.triangles,
                    "clusters": s.clusters,
                    "maps": sorted(s.maps),
                    "pbr_status": s.pbr_status,
                }
                for s in ranked
            ],
        }
        out.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
