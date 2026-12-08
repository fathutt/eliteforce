#!/usr/bin/env python3
"""Generate minimal valid .dfo 2.0 ("DF3" rev 1) test models, clips, and ROFFs
for the headless verification suite (replaces make_test_{md3,glm,gla,seam,roff}.py
and glm_strip_shaders.py).

Subcommands:
    make_test_dfo.py prop <out.dfo> [options]
    make_test_dfo.py character <out.dfo> [options]
    make_test_dfo.py clips <out_clips_dir> [--skeleton NAME] [--turn-deg DEG]
    make_test_dfo.py roff <out.dfo> [--frames N] [--frame-ms MS]
                          [--move dx,dy,dz] [--rotate dp,dy,dr] [--note f:text]
    make_test_dfo.py --check
"""

from __future__ import annotations

import math
import os
import struct
import sys
from pathlib import Path

DF2DFO_MAJOR = 2
DF2DFO_MINOR = 0
DF3_PROFILE = b"DF3"
DF3_PROFILE_REV = 1

DF3_METRES_PER_UNIT = 0.0254  # 1 inch per Quake unit
DF3_AXIS_Z = 2
DF3_AXIS_X = 0
DF3_AXIS_Y = 1

kSkinVersion = 1
kTangVersion = 1
kSubtVersion = 1
kSkelVersion = 1
kVarsVersion = 1
kClipVersion = 1

kClipRoff = 1 << 2
kTrackTranslations = 1 << 0

# Minimal 15-bone humanoid skeleton matching smoke fixture bone names
# (includes both retail names and Mixamo aliases resolved by tr_dfo.cpp).
DEFAULT_SKELETON = [
    ("model_root",   -1, (0.0, 0.0,  0.0)),
    ("Motion",        0, (0.0, 0.0,  0.0)),
    ("pelvis",        1, (0.0, 0.0, 24.0)),
    ("lower_lumbar",  2, (0.0, 0.0,  8.0)),
    ("upper_lumbar",  3, (0.0, 0.0,  8.0)),
    ("thoracic",      4, (0.0, 0.0,  8.0)),
    ("cervical",      5, (0.0, 0.0,  8.0)),
    ("cranium",       6, (0.0, 0.0,  6.0)),
    ("face",          7, (0.0, 4.0,  0.0)),
    ("rhumerus",      5, (0.0, -8.0, 4.0)),
    ("lhumerus",      5, (0.0,  8.0, 4.0)),
    ("rhand",         9, (0.0, -8.0, 0.0)),
    ("lhand",        10, (0.0,  8.0, 0.0)),
    ("rtalus",        2, (0.0, -4.0, -24.0)),
    ("ltalus",        2, (0.0,  4.0, -24.0)),
]

# Standard smoke animation names matching tools/verify/fixtures animation.cfg:
# (name, frames, loop_frame, is_turn). BOTH_FLIP_F is deliberately absent.
SMOKE_ANIM_CLIPS = [
    ("BOTH_STAND1", 1, -1, False),
    ("BOTH_STAND1_RANDOM1", 1, -1, False),
    ("BOTH_STAND2", 1, -1, False),
    ("BOTH_STAND3", 1, -1, False),
    ("BOTH_STAND4", 1, -1, False),
    ("BOTH_STAND5", 1, -1, False),
    ("BOTH_WALK1", 1, -1, False),
    ("BOTH_WALK2", 1, -1, False),
    ("BOTH_RUN1", 1, -1, False),
    ("BOTH_RUN2", 1, -1, False),
    ("BOTH_TURN_LEFT1", 2, -1, True),
    ("BOTH_TURN_RIGHT1", 2, -1, True),
    ("BOTH_TURNSTAND1", 2, -1, True),
    ("BOTH_TURNSTAND2", 2, -1, True),
    ("BOTH_TURNSTAND3", 2, -1, True),
    ("BOTH_TURNSTAND4", 2, -1, True),
    ("BOTH_TURNSTAND5", 2, -1, True),
    ("BOTH_TURNCROUCH1", 2, -1, True),
    ("BOTH_JUMP1", 1, -1, False),
    ("BOTH_LAND1", 1, -1, False),
    ("BOTH_INAIR1", 1, -1, False),
    ("BOTH_CROUCH1IDLE", 1, -1, False),
    ("BOTH_CROUCH1WALK", 1, -1, False),
    ("BOTH_DEATH1", 1, -1, False),
    ("BOTH_DEAD1", 1, -1, False),
    ("BOTH_PAIN1", 1, -1, False),
    ("BOTH_ATTACK1", 1, -1, False),
    ("BOTH_ATTACK2", 1, -1, False),
    ("BOTH_ATTACK3", 1, -1, False),
    ("BOTH_ATTACK4", 1, -1, False),
    ("TORSO_WEAPONREADY1", 1, -1, False),
    ("TORSO_WEAPONREADY2", 1, -1, False),
    ("TORSO_WEAPONREADY3", 1, -1, False),
    ("TORSO_WEAPONREADY4", 1, -1, False),
    ("TORSO_DROPWEAP1", 1, -1, False),
    ("TORSO_RAISEWEAP1", 1, -1, False),
    ("LEGS_IDLE", 1, -1, False),
    ("LEGS_WALK1", 1, -1, False),
    ("LEGS_RUN1", 1, -1, False),
    ("BOTH_FORCEJUMP1", 2, -1, True),
    ("BOTH_ROLL_F", 2, 0, True),
]


def fourcc(s: str) -> int:
    b = s.encode("ascii")
    assert len(b) == 4
    return b[0] | (b[1] << 8) | (b[2] << 16) | (b[3] << 24)


def pad4(buf: bytearray) -> None:
    while len(buf) & 3:
        buf.append(0)


def pack_str(s: str) -> bytes:
    raw = s.encode("utf-8")
    out = bytearray(struct.pack("<H", len(raw)))
    out += raw
    pad4(out)
    return bytes(out)


def pack_container(chunks: list[tuple[str, bytes]]) -> bytes:
    out = bytearray()
    out += b"DFO\x00"
    out += struct.pack("<HHI", DF2DFO_MAJOR, DF2DFO_MINOR, len(chunks))
    out += DF3_PROFILE + bytes([DF3_PROFILE_REV])
    at = 16 + 12 * len(chunks)
    for cid, payload in chunks:
        out += struct.pack("<III", fourcc(cid), at, len(payload))
        at += (len(payload) + 3) & ~3
    for _, payload in chunks:
        out += payload
        pad4(out)
    return bytes(out)


def encode_info(bmin: tuple[float, float, float], bmax: tuple[float, float, float],
                radius: float) -> bytes:
    return struct.pack(
        "<fBBBBIQf3f3f3f",
        DF3_METRES_PER_UNIT,
        DF3_AXIS_Z, DF3_AXIS_X, DF3_AXIS_Y, 0,
        1,          # compilerVersion
        0,          # sourceHash
        radius,
        0.0, 0.0, 0.0,  # insertOffset
        bmin[0], bmin[1], bmin[2],
        bmax[0], bmax[1], bmax[2],
    )


def encode_mats(materials: list[str]) -> bytes:
    out = bytearray(struct.pack("<I", len(materials)))
    for m in materials:
        out += pack_str(m)
    return bytes(out)


def encode_nodes(nodes: list[tuple[str, int, tuple[float, float, float], tuple[float, float, float, float]]]) -> bytes:
    out = bytearray(struct.pack("<I", len(nodes)))
    for name, parent, t, q in nodes:
        out += pack_str(name)
        out += struct.pack("<iII3f4f", parent, 0, 0, t[0], t[1], t[2], q[0], q[1], q[2], q[3])
    return bytes(out)


def encode_geos(meshes: list[dict]) -> bytes:
    # 1 geoset (LOD 0) containing len(meshes) meshes.
    # Field order from dfo.cpp:
    # name, node(i32), geom(i32), light(i32), tex(i32), radius(f32), nv(u32), ns(u32), attrs(u32)
    out = bytearray(struct.pack("<II", 1, len(meshes)))
    for m in meshes:
        verts = m["positions"]
        norms = m["normals"]
        uvs = m["uvs"]
        nv = len(verts)
        surfs = m["surfaces"]
        out += pack_str(m["name"])
        out += struct.pack("<iiiifIII", m.get("node", 0), 0, 0, 0, float(m.get("radius", 16.0)), nv, len(surfs), 0)
        for p in verts:
            out += struct.pack("<3f", p[0], p[1], p[2])
        for n in norms:
            out += struct.pack("<3f", n[0], n[1], n[2])
        for uv in uvs:
            out += struct.pack("<2f", uv[0], uv[1])
        for s in surfs:
            idx = s["indices"]
            out += struct.pack("<iIiiifI", s["material"], 0, 0, 0, 0, 0.0, len(idx) // 3)
            for i in idx:
                out += struct.pack("<I", i)
    return bytes(out)


def compute_node_world_positions(nodes: list[tuple[str, int, tuple[float, float, float], tuple[float, float, float, float]]]) -> list[tuple[float, float, float]]:
    world = [(0.0, 0.0, 0.0)] * len(nodes)
    for i, (_, parent, t, _) in enumerate(nodes):
        if parent >= 0:
            px, py, pz = world[parent]
            world[i] = (px + t[0], py + t[1], pz + t[2])
        else:
            world[i] = t
    return world


def encode_skin(nodes: list[tuple], meshes: list[dict], bone_index: int) -> bytes:
    world_pos = compute_node_world_positions(nodes)
    out = bytearray(struct.pack("<II", kSkinVersion, len(nodes)))
    # Column-major 4x4 inverse bind matrices (translation = -world_pos).
    for wx, wy, wz in world_pos:
        out += struct.pack(
            "<16f",
            1.0, 0.0, 0.0, 0.0,
            0.0, 1.0, 0.0, 0.0,
            0.0, 0.0, 1.0, 0.0,
            -wx, -wy, -wz, 1.0,
        )
    out += struct.pack("<II", 1, len(meshes))
    for m in meshes:
        nv = len(m["positions"])
        out += struct.pack("<II", 1, nv)  # weightCount = 1, nv
        for _ in range(nv):
            out += struct.pack("<H", bone_index)
        pad4(out)
        for _ in range(nv):
            out += struct.pack("<f", 1.0)
    return bytes(out)


def encode_tang(meshes: list[dict]) -> bytes:
    out = bytearray(struct.pack("<III", kTangVersion, 1, len(meshes)))
    for m in meshes:
        nv = len(m["positions"])
        out += struct.pack("<I", nv)
        for n in m["normals"]:
            # Pick a tangent orthogonal to normal
            nx, ny, nz = n
            if abs(nz) < 0.9:
                tx, ty, tz = -ny, nx, 0.0
            else:
                tx, ty, tz = 1.0, 0.0, 0.0
            l = math.sqrt(tx * tx + ty * ty + tz * tz) or 1.0
            out += struct.pack("<4f", tx / l, ty / l, tz / l, 1.0)
    return bytes(out)


def encode_subt(meshes: list[dict], bone_index: int) -> bytes:
    out = bytearray(struct.pack("<II", kSubtVersion, len(meshes)))
    for m in meshes:
        out += pack_str(m["name"])
        out += struct.pack("<iIi", -1, 0, bone_index)
    return bytes(out)


def encode_skel(skel_name: str, num_nodes: int) -> bytes:
    out = bytearray(struct.pack("<I", kSkelVersion))
    out += pack_str(skel_name)
    out += struct.pack("<fII", 1.0, 0, num_nodes)
    for _ in range(num_nodes):
        out += struct.pack("<f", 1.0)
    return bytes(out)


def encode_vars(variants: list[tuple[str, int | None]]) -> bytes:
    out = bytearray(struct.pack("<II", kVarsVersion, len(variants)))
    for vname, mat_idx in variants:
        out += pack_str(vname)
        if mat_idx is None:
            out += struct.pack("<I", 0)
        else:
            out += struct.pack("<I", 1)  # 1 material override (mesh 0, surface 0)
            out += struct.pack("<IIi", 0, 0, mat_idx)
        out += struct.pack("<I", 0)  # 0 hidden subtrees
    return bytes(out)


def encode_pnts(tags: list[str], node_idx: int = 0) -> bytes:
    out = bytearray(struct.pack("<I", len(tags)))
    for tag in tags:
        out += pack_str(tag)
        if tag == "*flash":
            # -90 deg about Z maps +X (bladeDir = axis[0]) to -Y (horizontal,
            # matching legacy make_test_glm.py tag_vertices), keeping the blade
            # perpendicular to the menu camera and inside the raised-hand box.
            q = (0.0, 0.0, -0.70710678, 0.70710678)
        else:
            q = (0.0, 0.0, 0.0, 1.0)
        out += struct.pack("<i3f4f", node_idx, 0.0, 0.0, 0.0, q[0], q[1], q[2], q[3])
    return bytes(out)


def encode_clip_chunk(name: str, fps: float, frames: int, joints: int,
                      tracks: list[tuple[int, list[float], list[tuple[float, float, float]], list[tuple[float, float, float, float]]]]) -> bytes:
    out = bytearray()
    out += pack_str(name)
    out += struct.pack("<IIfIIII", 0, 0, float(fps), int(frames), int(joints), 0, len(tracks))
    for node_idx, times, trans, quats in tracks:
        flags = kTrackTranslations if trans else 0
        out += struct.pack("<iII", node_idx, flags, len(times))
        for tm in times:
            out += struct.pack("<f", tm)
        for t in trans:
            out += struct.pack("<3f", t[0], t[1], t[2])
        for q in quats:
            out += struct.pack("<4f", q[0], q[1], q[2], q[3])
    return bytes(out)


def encode_df3c(loop_frame: int, flags: int, notes: list[tuple[float, str]]) -> bytes:
    out = bytearray(struct.pack("<IiII", kClipVersion, loop_frame, flags, len(notes)))
    for tm, txt in notes:
        out += struct.pack("<f", tm)
        out += pack_str(txt)
    return bytes(out)


def compute_bounds(meshes: list[dict]) -> tuple[tuple[float, float, float], tuple[float, float, float], float]:
    xs, ys, zs = [], [], []
    r2 = 0.0
    for m in meshes:
        for x, y, z in m["positions"]:
            xs.append(x); ys.append(y); zs.append(z)
            r2 = max(r2, x * x + y * y + z * z)
    if not xs:
        return ((-1.0, -1.0, -1.0), (1.0, 1.0, 1.0), 1.0)
    return ((min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs)), math.sqrt(r2))


def make_quad_yz(size: float, seam: bool = False,
                 normal: tuple[float, float, float] = (1.0, 0.0, 0.0)) -> dict:
    # Upright quad in YZ plane facing +X (CW winding matching make_test_md3.py).
    s = float(size)
    if seam:
        # 8 vertices (two quads sharing a split middle edge, 45 deg normal turn).
        ang = math.radians(45.0)
        n0 = normal
        n1 = (math.cos(ang), math.sin(ang), 0.0)
        pos = [
            (0.0, -s, -s), (0.0, 0.0, -s), (0.0, 0.0, s), (0.0, -s, s),
            (0.0, 0.0, -s), (0.0, s, -s), (0.0, s, s), (0.0, 0.0, s),
        ]
        nrm = [n0, n0, n0, n0, n1, n1, n1, n1]
        uvs = [
            (0.0, 1.0), (0.5, 1.0), (0.5, 0.0), (0.0, 0.0),
            (0.5, 1.0), (1.0, 1.0), (1.0, 0.0), (0.5, 0.0),
        ]
        idx = [0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6]
    else:
        pos = [(0.0, -s, -s), (0.0, s, -s), (0.0, s, s), (0.0, -s, s)]
        nrm = [normal] * 4
        uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
        idx = [0, 2, 1, 0, 3, 2]
    return {
        "name": "body",
        "node": 0,
        "radius": s * 1.5,
        "positions": pos,
        "normals": nrm,
        "uvs": uvs,
        "surfaces": [{"material": 0, "indices": idx}],
    }


def make_lit_strip(size: float = 24.0, seam: bool = True) -> dict:
    """Reproduces make_test_seam.py's 6-pair gapped lit strip in the YZ plane."""
    s = float(size)
    pos, nrm, uvs, idx = [], [], [], []
    num_pairs = 6
    base_step = 30.0
    half_split = 20.0 if seam else 0.0
    width = 2.0 * s
    pair_width = width / num_pairs
    for pair in range(num_pairs):
        base = pair * base_step
        left = base - half_split
        right = base + half_split

        def norm_deg(deg: float) -> tuple[float, float, float]:
            # Match legacy make_test_seam.py MD3 decoded normals (lat=64, lng=deg
            # decoded to (0, sin(deg), cos(deg)) in the YZ plane so +Z catches
            # overhead sun and light-grid directed light).
            rad = math.radians(deg)
            return (0.0, math.sin(rad), math.cos(rad))

        n_base = norm_deg(base)
        n_left = norm_deg(left)
        n_right = norm_deg(right)

        # Leave 40% gap between pairs so MSAA never blends adjacent pairs.
        y0 = -s + pair * pair_width
        y1 = y0 + pair_width * 0.3
        y2 = y0 + pair_width * 0.6

        b = len(pos)
        pos.extend([
            (0.0, y0,  s),  # a
            (0.0, y0, -s),  # b
            (0.0, y1,  s),  # c
            (0.0, y1, -s),  # d
            (0.0, y1,  s),  # e
            (0.0, y1, -s),  # f
            (0.0, y2,  s),  # g
            (0.0, y2, -s),  # h
        ])
        nrm.extend([n_base, n_base, n_left, n_left, n_right, n_right, n_base, n_base])
        uvs.extend([
            (0.0, 0.0), (0.0, 1.0), (0.5, 0.0), (0.5, 1.0),
            (0.5, 0.0), (0.5, 1.0), (1.0, 0.0), (1.0, 1.0),
        ])
        # Front-facing (+X) triangles matching make_test_seam.py winding.
        idx.extend([
            b + 0, b + 2, b + 1,
            b + 1, b + 2, b + 3,
            b + 4, b + 6, b + 5,
            b + 5, b + 6, b + 7,
        ])
    return {
        "name": "body",
        "node": 0,
        "radius": s * 1.5,
        "positions": pos,
        "normals": nrm,
        "uvs": uvs,
        "surfaces": [{"material": 0, "indices": idx}],
    }


def make_char_mesh(surface: str, half: float = 12.0, upright: bool = False, cross: bool = False) -> dict:
    h = float(half)
    if cross:
        # Asymmetric L-shape (matching make_test_glm.py --cross) so yaw rotation
        # visibly shifts the centroid on screen from every angle.
        pos = [
            (-h, 0.0, -h), (h, 0.0, -h), (h, 0.0, h), (-h, 0.0, h),
            (0.0, 0.0, -h), (0.0, 2.0 * h, -h), (0.0, 2.0 * h, h), (0.0, 0.0, h),
        ]
        nrm = [(0.0, -1.0, 0.0)] * 4 + [(-1.0, 0.0, 0.0)] * 4
        uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)] * 2
        idx = [
            0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2,
            4, 5, 6, 4, 6, 7, 4, 6, 5, 4, 7, 6,
        ]
    elif upright:
        # Upright quad in YZ plane facing +X (matches migrated .dfo characters:
        # at yaw=180 in menu preview, +X turns to -X directly toward the camera
        # and camera fill light).
        pos = [(0.0, -h, -h), (0.0, h, -h), (0.0, h, h), (0.0, -h, h)]
        nrm = [(1.0, 0.0, 0.0)] * 4
        uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
        idx = [0, 2, 1, 0, 3, 2]
    else:
        # Flat in XY plane facing +Z (matches default make_test_glm.py)
        pos = [(-h, -h, 0.0), (h, -h, 0.0), (h, h, 0.0), (-h, h, 0.0)]
        nrm = [(0.0, 0.0, 1.0)] * 4
        uvs = [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)]
        idx = [0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2]
    return {
        "name": surface,
        "node": 0,
        "radius": h * 2.5,
        "positions": pos,
        "normals": nrm,
        "uvs": uvs,
        "surfaces": [{"material": 0, "indices": idx}],
    }


def build_prop_dfo(shader: str, size: float = 16.0, seam: bool = False, lit_strip: bool = False,
                   frames: int = 1, shift: float = 0.0,
                   normal: tuple[float, float, float] = (1.0, 0.0, 0.0)) -> tuple[bytes, bytes | None]:
    mesh = make_lit_strip(size, seam=seam) if lit_strip else make_quad_yz(size, seam=seam, normal=normal)
    meshes = [mesh]
    nodes = [("root", -1, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))]
    bmin, bmax, rad = compute_bounds(meshes)
    chunks = [
        ("INFO", encode_info(bmin, bmax, rad)),
        ("MATS", encode_mats([shader])),
        ("NODE", encode_nodes(nodes)),
        ("GEOS", encode_geos(meshes)),
        ("TANG", encode_tang(meshes)),
        ("SUBT", encode_subt(meshes, 0)),
    ]
    clip_bytes = None
    if frames > 1:
        chunks.append(("SKIN", encode_skin(nodes, meshes, 0)))
        fps = 10.0
        times = [i / fps for i in range(frames)]
        trans = [(0.0, float(i) * shift, 0.0) for i in range(frames)]
        quats = [(0.0, 0.0, 0.0, 1.0)] * frames
        clip_chunks = [
            ("INFO", encode_info((0.0, 0.0, 0.0), (0.0, 0.0, 0.0), 0.0)),
            ("MATS", encode_mats([])),
            ("NODE", encode_nodes(nodes)),
            ("CLIP", encode_clip_chunk("anim", fps, frames, 1, [(0, times, trans, quats)])),
            ("DF3C", encode_df3c(-1, 0, [])),
        ]
        clip_bytes = pack_container(clip_chunks)
    return pack_container(chunks), clip_bytes


def build_character_dfo(shader: str = "df3/smoke", surface: str = "body",
                        upright: bool = False, cross: bool = False,
                        skeleton: str = "players/_humanoid/_humanoid", bone_index: int = 2,
                        tags: list[str] | None = None,
                        variants: list[tuple[str, str | None]] | None = None,
                        strip_base: bool = False,
                        single_bone: bool = False) -> bytes:
    if single_bone:
        nodes = [("model_root", -1, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))]
        bone_index = 0
    else:
        nodes = [(name, parent, off, (0.0, 0.0, 0.0, 1.0)) for name, parent, off in DEFAULT_SKELETON]
    mesh = make_char_mesh(surface, 12.0, upright=upright, cross=cross)
    meshes = [mesh]
    materials = ["" if strip_base else shader]
    var_entries: list[tuple[str, int | None]] = []
    if variants:
        for vname, vshader in variants:
            if vshader is None:
                var_entries.append((vname, None))
            else:
                if vshader not in materials:
                    materials.append(vshader)
                var_entries.append((vname, materials.index(vshader)))
    bmin, bmax, rad = compute_bounds(meshes)
    chunks = [
        ("INFO", encode_info(bmin, bmax, rad)),
        ("MATS", encode_mats(materials)),
        ("NODE", encode_nodes(nodes)),
        ("GEOS", encode_geos(meshes)),
        ("SKIN", encode_skin(nodes, meshes, bone_index)),
        ("TANG", encode_tang(meshes)),
        ("SUBT", encode_subt(meshes, bone_index)),
        ("SKEL", encode_skel(skeleton, len(nodes))),
    ]
    if tags:
        chunks.append(("PNTS", encode_pnts(tags, bone_index)))
    if var_entries:
        chunks.append(("VARS", encode_vars(var_entries)))
    return pack_container(chunks)


def build_anim_clip_dfo(clip_name: str, skeleton: str, frames: int = 1,
                        turn_deg: float = 0.0, fps: float = 20.0,
                        loop_frame: int = -1) -> bytes:
    nodes = [(name, parent, off, (0.0, 0.0, 0.0, 1.0)) for name, parent, off in DEFAULT_SKELETON]
    tracks = []
    times = [i / fps for i in range(max(1, frames))]
    for idx, (name, _, off) in enumerate(DEFAULT_SKELETON):
        trans = [off] * len(times)
        quats = []
        for fi in range(len(times)):
            if name == "pelvis" and turn_deg != 0.0 and fi > 0:
                a = math.radians(turn_deg * 0.5)
                quats.append((0.0, 0.0, math.sin(a), math.cos(a)))
            else:
                quats.append((0.0, 0.0, 0.0, 1.0))
        tracks.append((idx, times, trans, quats))
    chunks = [
        ("INFO", encode_info((0.0, 0.0, 0.0), (0.0, 0.0, 0.0), 0.0)),
        ("MATS", encode_mats([])),
        ("NODE", encode_nodes(nodes)),
        ("CLIP", encode_clip_chunk(clip_name, fps, frames, len(nodes), tracks)),
        ("SKEL", encode_skel(skeleton, len(nodes))),
        ("DF3C", encode_df3c(loop_frame, 0, [])),
    ]
    return pack_container(chunks)


def euler_deg_to_quat(pitch: float, yaw: float, roll: float) -> tuple[float, float, float, float]:
    # Rz(yaw) * Ry(pitch) * Rx(roll) matching Quake AnglesToAxis & RofToGlb.
    p = math.radians(pitch)
    y = math.radians(yaw)
    r = math.radians(roll)
    sp, cp = math.sin(p), math.cos(p)
    sy, cy = math.sin(y), math.cos(y)
    sr, cr = math.sin(r), math.cos(r)
    m00 = cy * cp; m01 = cy * sp * sr - sy * cr; m02 = cy * sp * cr + sy * sr
    m10 = sy * cp; m11 = sy * sp * sr + cy * cr; m12 = sy * sp * cr - cy * sr
    m20 = -sp;     m21 = cp * sr;                m22 = cp * cr
    tr = m00 + m11 + m22
    if tr > 0.0:
        s = math.sqrt(tr + 1.0) * 2.0
        w = 0.25 * s
        qx = (m21 - m12) / s
        qy = (m02 - m20) / s
        qz = (m10 - m01) / s
    elif m00 > m11 and m00 > m22:
        s = math.sqrt(1.0 + m00 - m11 - m22) * 2.0
        w = (m21 - m12) / s
        qx = 0.25 * s
        qy = (m01 + m10) / s
        qz = (m02 + m20) / s
    elif m11 > m22:
        s = math.sqrt(1.0 + m11 - m00 - m22) * 2.0
        w = (m02 - m20) / s
        qx = (m01 + m10) / s
        qy = 0.25 * s
        qz = (m12 + m21) / s
    else:
        s = math.sqrt(1.0 + m22 - m00 - m11) * 2.0
        w = (m10 - m01) / s
        qx = (m02 + m20) / s
        qy = (m12 + m21) / s
        qz = 0.25 * s
    l = math.sqrt(qx * qx + qy * qy + qz * qz + w * w) or 1.0
    return (qx / l, qy / l, qz / l, w / l)


def build_roff_dfo(name: str, frames: int = 20, frame_ms: int = 50,
                   move: tuple[float, float, float] = (0.0, 0.0, 4.0),
                   rotate: tuple[float, float, float] = (0.0, 0.0, 0.0),
                   notes: list[tuple[int, str]] | None = None) -> bytes:
    fps = 1000.0 / float(frame_ms)
    nodes = [("roff", -1, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))]
    times, trans, quats = [], [], []
    mx, my, mz = 0.0, 0.0, 0.0
    rx, ry, rz = 0.0, 0.0, 0.0
    for k in range(frames + 1):
        if k > 0:
            mx += move[0]; my += move[1]; mz += move[2]
            rx += rotate[0]; ry += rotate[1]; rz += rotate[2]
        times.append(k * (frame_ms / 1000.0))
        trans.append((mx, my, mz))
        q = euler_deg_to_quat(rx, ry, rz)
        if quats:
            pq = quats[-1]
            if pq[0]*q[0] + pq[1]*q[1] + pq[2]*q[2] + pq[3]*q[3] < 0.0:
                q = (-q[0], -q[1], -q[2], -q[3])
        quats.append(q)
    note_list = [(f * (frame_ms / 1000.0), txt) for f, txt in (notes or [])]
    chunks = [
        ("INFO", encode_info((0.0, 0.0, 0.0), (0.0, 0.0, 0.0), 0.0)),
        ("MATS", encode_mats([])),
        ("NODE", encode_nodes(nodes)),
        ("CLIP", encode_clip_chunk(name, fps, frames, 1, [(0, times, trans, quats)])),
        ("DF3C", encode_df3c(-1, kClipRoff, note_list)),
    ]
    return pack_container(chunks)


def check() -> int:
    for label, blob in [
        ("prop", build_prop_dfo("df3/anim", frames=2, shift=12.0)[0]),
        ("prop_clip", build_prop_dfo("df3/anim", frames=2, shift=12.0)[1]),
        ("character", build_character_dfo("df3/smoke", variants=[("default", "df3/skin_body"), ("alt", "df3/skin_body_alt")], tags=["*flash"])),
        ("clip", build_anim_clip_dfo("BOTH_TURN_LEFT1", "_humanoid", frames=2, turn_deg=40.0)),
        ("roff", build_roff_dfo("df3_up", frames=10, move=(0.0, 0.0, 4.0), notes=[(2, "sound sound/test.wav")])),
    ]:
        assert blob is not None and len(blob) >= 16, f"{label}: empty"
        assert blob[:4] == b"DFO\x00", f"{label}: bad magic"
        major, minor, nchunks = struct.unpack_from("<HHI", blob, 4)
        assert major == 2 and minor == 0 and nchunks >= 4, f"{label}: bad header"
        assert blob[12:16] == b"DF3\x01", f"{label}: bad profile"
    print("make_test_dfo.py: self-check OK (prop, prop_clip, character, clip, roff)")
    return 0


def parse_vec3(s: str) -> tuple[float, float, float]:
    parts = [float(x) for x in s.split(",")]
    if len(parts) != 3:
        raise ValueError(f"expected 3 floats: {s}")
    return (parts[0], parts[1], parts[2])


def main(argv: list[str]) -> int:
    args = argv[1:]
    if not args or "--check" in args:
        return check()

    cmd = args[0]
    rest = args[1:]

    if cmd == "prop":
        out_path = Path(rest[0])
        shader = "textures/df3/anim"
        size = 16.0
        seam = False
        lit_strip = False
        frames = 1
        shift = 0.0
        normal = (1.0, 0.0, 0.0)
        i = 1
        while i < len(rest):
            a = rest[i]
            if a == "--shader":
                shader = rest[i + 1]; i += 2
            elif a == "--size":
                size = float(rest[i + 1]); i += 2
            elif a == "--frames":
                frames = int(rest[i + 1]); i += 2
            elif a == "--shift":
                shift = float(rest[i + 1]); i += 2
            elif a == "--normal":
                normal = parse_vec3(rest[i + 1]); i += 2
            elif a == "--seam":
                seam = True; i += 1
            elif a == "--no-seam":
                seam = False; i += 1
            elif a == "--lit-strip":
                lit_strip = True; i += 1
            elif a == "--flat":
                seam = False; shift = 0.0; frames = 1; i += 1
            else:
                raise SystemExit(f"unknown prop arg: {a}")
        model_bytes, clip_bytes = build_prop_dfo(shader, size=size, seam=seam, lit_strip=lit_strip, frames=frames, shift=shift, normal=normal)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_bytes(model_bytes)
        if clip_bytes is not None:
            clip_path = out_path.with_suffix(".clip.dfo")
            clip_path.write_bytes(clip_bytes)
        return 0

    if cmd == "character":
        out_path = Path(rest[0])
        shader = "df3/smoke"
        surface = "body"
        upright = False
        cross = False
        skeleton = "players/_humanoid/_humanoid"
        bone_index = 2
        tags: list[str] = []
        variants: list[tuple[str, str | None]] = []
        strip_base = False
        single_bone = False
        i = 1
        while i < len(rest):
            a = rest[i]
            if a == "--shader":
                shader = rest[i + 1]; i += 2
            elif a == "--surface":
                surface = rest[i + 1]; i += 2
            elif a == "--skeleton":
                skeleton = rest[i + 1]; i += 2
            elif a == "--bone":
                bone_index = int(rest[i + 1]); i += 2
            elif a == "--tag":
                tags.append(rest[i + 1]); i += 2
            elif a == "--variant":
                spec = rest[i + 1]
                if "=" in spec:
                    vn, vs = spec.split("=", 1)
                    variants.append((vn, vs))
                else:
                    variants.append((spec, None))
                i += 2
            elif a == "--upright":
                upright = True; i += 1
            elif a == "--cross":
                cross = True; i += 1
            elif a == "--strip-base":
                strip_base = True; i += 1
            elif a == "--single-bone":
                single_bone = True; i += 1
            else:
                raise SystemExit(f"unknown character arg: {a}")
        blob = build_character_dfo(
            shader=shader, surface=surface, upright=upright, cross=cross,
            skeleton=skeleton, bone_index=bone_index, tags=tags, variants=variants,
            strip_base=strip_base, single_bone=single_bone,
        )
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_bytes(blob)
        return 0

    if cmd == "clips":
        out_dir = Path(rest[0])
        skeleton = "players/_humanoid/_humanoid"
        turn_deg = 40.0
        i = 1
        while i < len(rest):
            a = rest[i]
            if a == "--skeleton":
                skeleton = rest[i + 1]; i += 2
            elif a == "--turn-deg":
                turn_deg = float(rest[i + 1]); i += 2
            else:
                raise SystemExit(f"unknown clips arg: {a}")
        out_dir.mkdir(parents=True, exist_ok=True)
        for clip_name, nframes, loop_frame, is_turn in SMOKE_ANIM_CLIPS:
            blob = build_anim_clip_dfo(
                clip_name, skeleton, frames=nframes,
                turn_deg=(turn_deg if is_turn else 0.0),
                loop_frame=loop_frame,
            )
            (out_dir / f"{clip_name.lower()}.dfo").write_bytes(blob)
        return 0

    if cmd == "roff":
        out_path = Path(rest[0])
        frames = 20
        frame_ms = 50
        move = (0.0, 0.0, 4.0)
        rotate = (0.0, 0.0, 0.0)
        notes: list[tuple[int, str]] = []
        i = 1
        while i < len(rest):
            a = rest[i]
            if a == "--frames":
                frames = int(rest[i + 1]); i += 2
            elif a == "--frame-ms":
                frame_ms = int(rest[i + 1]); i += 2
            elif a == "--move":
                move = parse_vec3(rest[i + 1]); i += 2
            elif a == "--rotate":
                rotate = parse_vec3(rest[i + 1]); i += 2
            elif a == "--note":
                f_str, txt = rest[i + 1].split(":", 1)
                notes.append((int(f_str), txt)); i += 2
            else:
                raise SystemExit(f"unknown roff arg: {a}")
        blob = build_roff_dfo(out_path.stem, frames=frames, frame_ms=frame_ms, move=move, rotate=rotate, notes=notes)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_bytes(blob)
        return 0

    raise SystemExit(f"unknown subcommand: {cmd}")


if __name__ == "__main__":
    sys.exit(main(sys.argv))
