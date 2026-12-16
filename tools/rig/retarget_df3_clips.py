#!/usr/bin/env python3
"""
DF3 Headless Blender 5.2 Batch Clip Retargeter (MDL-16).

Retargets legacy 75-bone `_humanoid` .dfo animation clips (JA + JO, shared and
per-map cutscene libraries) onto the canonical 99-bone `df3_humanoid` skeleton
(MDL-15) inside headless Blender 5.2 LTS.

Key guarantees:
  - Preserves clip names, exact frame counts, exact keyframe timestamps, all
    native FPS values, loopFrame, kClipLoop / kClipBackwards / kClipRoff flags,
    CLIP markers, and DF3C timed notes (zero combat timing drift).
  - Compensates rest-pose differences (legacy T-pose & splayed legs vs canonical
    40-deg A-pose & vertical legs) via per-bone world-space rest alignment.
  - Preserves model_root root motion (-24u Quake origin offset + combat lunges)
    and scales Hips height/stride by leg-length ratio so feet stay grounded.
  - Maps weapon grip bones (rhang_tag_bone/lhang_tag_bone -> WeaponHand_R/L),
    limb twists (lhumerusX/lradiusX/lfemurX -> *Twist), facial bones
    (face/Jaw/LeftEye/RightEye -> FaceRoot/Jaw/Eye_L/Eye_R), and smoothly
    synthesizes missing Middle/Pinky/distal-3 finger curls from Index/Ring.
  - Emits valid DF3/1 .dfo 2.0 clips with SKEL kSkelCanonicalAxes=1, optional
    native Blender .blend with bpy.data.actions for artist polish, and optional
    side-by-side Blender comparison renders (legacy _humanoid vs df3_humanoid).

Usage (from WSL):
  python3 tools/rig/retarget_df3_clips.py \\
      --in data/shared/model/players/_humanoid/_humanoid.clips \\
      --out data/shared/model/players/df3_humanoid/df3_humanoid.clips \\
      [--clips both_stand1,both_run1,both_a1_t__b_] \\
      [--save-blend /path/to/pilot.blend] \\
      [--render-dir /path/to/renders]
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

DEFAULT_BLENDER = "/mnt/f/Program Files/Blender Foundation/Blender 5.2/blender.exe"
DEFAULT_STAGE_ROOT = "/mnt/f/df_remake/temp/df3/blender_work/retarget"
DEFAULT_TARGET_DIR = "/home/ivan/df3/repo/data/shared/model/players/df3_humanoid"
DEFAULT_DATA_DIR = "/home/ivan/df3/repo/data"
SKELETON_NAME = "players/df3_humanoid/df3_humanoid"


def wsl_to_win(path: Path) -> str:
    s = str(path.resolve())
    if len(s) >= 7 and s.startswith("/mnt/") and s[6] == "/":
        drive = s[5].upper()
        rest = s[7:].replace("/", "\\")
        return f"{drive}:\\{rest}"
    raise ValueError(f"Path must live under /mnt/<drive>/ for Windows Blender: {s}")


def is_win_accessible(path: Path) -> bool:
    s = str(path.resolve())
    return len(s) >= 7 and s.startswith("/mnt/") and s[6] == "/"


# ---------------------------------------------------------------------------
# Headless Blender 5.2 worker script (executes inside blender.exe --python)

BLENDER_WORKER_SCRIPT = r'''
import hashlib
import json
import math
import os
import struct
import sys
import time
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector

METRES_PER_UNIT = 0.0254
DF2DFO_MAJOR = 2
DF2DFO_MINOR = 0
DF2DFO_PROFILE_REV = 1
DFO_CLIP_COMPILER_VERSION = 12
K_SKEL_CANONICAL_AXES = 1

# DF3 (+X fwd, +Y left, +Z up, units) <-> Blender (+X left, -Y fwd, +Z up, metres)
# v_blender = R_d2b * v_df3 * METRES_PER_UNIT
# x_b = y_d, y_b = -x_d, z_b = z_d  (pure +90 deg Z rotation, det = +1)
R_DF3_TO_BL = Matrix((
    (0.0, 1.0, 0.0),
    (-1.0, 0.0, 0.0),
    (0.0, 0.0, 1.0),
))
R_BL_TO_DF3 = R_DF3_TO_BL.transposed()


def fast_hash_64(data: bytes) -> int:
    # Fast C-accelerated 64-bit source change-detector hash (avoids per-byte Python loop).
    return int.from_bytes(hashlib.blake2b(data, digest_size=8).digest(), "little")


def read_str(buf: bytes, off: int):
    n = struct.unpack_from("<H", buf, off)[0]
    s = buf[off + 2 : off + 2 + n].decode("utf-8", errors="replace")
    off2 = (off + 2 + n + 3) & ~3
    return s, off2


def write_str(out: bytearray, s: str):
    b = s.encode("utf-8")
    out += struct.pack("<H", len(b))
    out += b
    while len(out) & 3:
        out.append(0)


def quat_df3_to_mu(q_xyzw) -> Quaternion:
    q = Quaternion((q_xyzw[3], q_xyzw[0], q_xyzw[1], q_xyzw[2]))
    if q.magnitude > 1e-8:
        q.normalize()
    else:
        q = Quaternion((1.0, 0.0, 0.0, 0.0))
    return q


def quat_mu_to_df3(q: Quaternion):
    qn = q.normalized()
    return (qn.x, qn.y, qn.z, qn.w)


def make_trs_mat(t, q: Quaternion, s: float) -> Matrix:
    m = q.to_matrix().to_4x4()
    if abs(s - 1.0) > 1e-6:
        for r in range(3):
            m[r][0] *= s
            m[r][1] *= s
            m[r][2] *= s
    m[0][3] = t[0]
    m[1][3] = t[1]
    m[2][3] = t[2]
    return m


def shortest_arc_quat(v_from: Vector, v_to: Vector) -> Quaternion:
    a = v_from.normalized()
    b = v_to.normalized()
    d = max(-1.0, min(1.0, a.dot(b)))
    if d > 0.999999:
        return Quaternion((1.0, 0.0, 0.0, 0.0))
    if d < -0.999999:
        axis = a.cross(Vector((1.0, 0.0, 0.0)))
        if axis.length < 1e-4:
            axis = a.cross(Vector((0.0, 1.0, 0.0)))
        axis.normalize()
        return Quaternion(axis, math.pi)
    axis = a.cross(b)
    q = Quaternion((1.0 + d, axis.x, axis.y, axis.z))
    q.normalize()
    return q


def parse_dfo(path: Path) -> dict:
    data = path.read_bytes()
    magic, maj, minr, nchunks = struct.unpack_from("<4sHHI", data, 0)
    if magic != b"DFO\0" or maj != 2:
        raise ValueError(f"{path}: unsupported DFO header")
    chunks = {}
    for i in range(nchunks):
        cid, coff, csz = struct.unpack_from("<4sII", data, 16 + i * 12)
        chunks[cid.decode("ascii", errors="replace")] = data[coff : coff + csz]

    # NODE
    nodes = []
    if "NODE" in chunks:
        c = chunks["NODE"]
        n = struct.unpack_from("<I", c, 0)[0]
        off = 4
        for _ in range(n):
            name, off = read_str(c, off)
            parent, ntype, nflags = struct.unpack_from("<iII", c, off)
            off += 12
            t = struct.unpack_from("<3f", c, off)
            off += 12
            q = struct.unpack_from("<4f", c, off)
            off += 16
            nodes.append({
                "name": name,
                "parent": parent,
                "type": ntype,
                "flags": nflags,
                "t": Vector(t),
                "q": quat_df3_to_mu(q),
            })

    # SKEL
    skel = {"name": "", "scale": 1.0, "flags": 0, "node_scales": [1.0] * len(nodes)}
    if "SKEL" in chunks:
        c = chunks["SKEL"]
        ver = struct.unpack_from("<I", c, 0)[0]
        sname, off = read_str(c, 4)
        sc, sflags = struct.unpack_from("<fI", c, off)
        off += 8
        nscales = [1.0] * len(nodes)
        if off + 4 <= len(c):
            nsc = struct.unpack_from("<I", c, off)[0]
            off += 4
            if nsc == len(nodes):
                nscales = list(struct.unpack_from(f"<{nsc}f", c, off))
        skel = {"name": sname, "scale": sc, "flags": sflags, "node_scales": nscales}

    # CLIP
    clip = None
    if "CLIP" in chunks:
        c = chunks["CLIP"]
        off = 0
        cname, off = read_str(c, off)
        cflags, tmask, fps, frames, joints, nmark = struct.unpack_from("<IIfIII", c, off)
        off += 24
        markers = []
        for _ in range(nmark):
            tm = struct.unpack_from("<f", c, off)[0]
            off += 4
            ev, off = read_str(c, off)
            markers.append((tm, ev))
        ntracks = struct.unpack_from("<I", c, off)[0]
        off += 4
        tracks = {}
        for _ in range(ntracks):
            node_idx, bits, nkeys = struct.unpack_from("<iII", c, off)
            off += 12
            times = list(struct.unpack_from(f"<{nkeys}f", c, off))
            off += 4 * nkeys
            ts = None
            if bits & 1:
                raw_t = struct.unpack_from(f"<{nkeys * 3}f", c, off)
                ts = [Vector((raw_t[k * 3], raw_t[k * 3 + 1], raw_t[k * 3 + 2])) for k in range(nkeys)]
                off += 12 * nkeys
            raw_q = struct.unpack_from(f"<{nkeys * 4}f", c, off)
            qs = [quat_df3_to_mu((raw_q[k * 4], raw_q[k * 4 + 1], raw_q[k * 4 + 2], raw_q[k * 4 + 3])) for k in range(nkeys)]
            off += 16 * nkeys
            scs = None
            if bits & 2:
                scs = list(struct.unpack_from(f"<{nkeys}f", c, off))
                off += 4 * nkeys
            bname = nodes[node_idx]["name"]
            tracks[bname] = {"node": node_idx, "times": times, "t": ts, "q": qs, "s": scs}
        clip = {
            "name": cname,
            "flags": cflags,
            "type_mask": tmask,
            "fps": fps,
            "frames": frames,
            "joints": joints,
            "markers": markers,
            "tracks": tracks,
        }

    # DF3C
    df3c = {"loop_frame": -1, "flags": 0, "notes": []}
    if "DF3C" in chunks:
        c = chunks["DF3C"]
        ver, loop_f, dflags, nnotes = struct.unpack_from("<IiII", c, 0)
        off = 16
        notes = []
        for _ in range(nnotes):
            tm = struct.unpack_from("<f", c, off)[0]
            off += 4
            txt, off = read_str(c, off)
            notes.append((tm, txt))
        df3c = {"loop_frame": loop_f, "flags": dflags, "notes": notes}

    return {
        "raw_hash": fast_hash_64(data),
        "nodes": nodes,
        "skel": skel,
        "clip": clip,
        "df3c": df3c,
    }


def write_clip_dfo(
    out_path: Path,
    dst_nodes: list,
    skeleton_name: str,
    clip_name: str,
    clip_flags: int,
    type_mask: int,
    fps: float,
    frames: int,
    markers: list,
    tracks_out: list,
    df3c: dict,
    source_hash: int,
):
    chunks = []

    # INFO (60 bytes)
    info = bytearray()
    info += struct.pack("<fBBBB", METRES_PER_UNIT, 2, 0, 1, 0)
    info += struct.pack("<IQ", DFO_CLIP_COMPILER_VERSION, source_hash)
    info += struct.pack("<f", 0.0)  # radius
    info += struct.pack("<3f", 0.0, 0.0, 0.0)  # insertOffset
    info += struct.pack("<3f", 0.0, 0.0, 0.0)  # boundsMin
    info += struct.pack("<3f", 0.0, 0.0, 0.0)  # boundsMax
    chunks.append((b"INFO", bytes(info)))

    # MATS (empty)
    chunks.append((b"MATS", struct.pack("<I", 0)))

    # NODE
    nb = bytearray()
    nb += struct.pack("<I", len(dst_nodes))
    for nd in dst_nodes:
        write_str(nb, nd["name"])
        nb += struct.pack("<iII", nd["parent"], nd["type"], nd["flags"])
        t = nd["t"]
        q = quat_mu_to_df3(nd["q"])
        nb += struct.pack("<3f4f", t.x, t.y, t.z, q[0], q[1], q[2], q[3])
    chunks.append((b"NODE", bytes(nb)))

    # CLIP
    cb = bytearray()
    write_str(cb, clip_name)
    cb += struct.pack("<IIfIII", clip_flags, type_mask, float(fps), int(frames), len(dst_nodes), len(markers))
    for tm, ev in markers:
        cb += struct.pack("<f", float(tm))
        write_str(cb, ev)
    cb += struct.pack("<I", len(tracks_out))
    for tr in tracks_out:
        bits = 0
        if tr["t"] is not None:
            bits |= 1
        if tr["s"] is not None:
            bits |= 2
        nkeys = len(tr["times"])
        cb += struct.pack("<iII", tr["node"], bits, nkeys)
        cb += struct.pack(f"<{nkeys}f", *tr["times"])
        if tr["t"] is not None:
            flat_t = []
            for v in tr["t"]:
                flat_t.extend((v.x, v.y, v.z))
            cb += struct.pack(f"<{nkeys * 3}f", *flat_t)
        flat_q = []
        for q in tr["q"]:
            qx, qy, qz, qw = quat_mu_to_df3(q)
            flat_q.extend((qx, qy, qz, qw))
        cb += struct.pack(f"<{nkeys * 4}f", *flat_q)
        if tr["s"] is not None:
            cb += struct.pack(f"<{nkeys}f", *tr["s"])
    chunks.append((b"CLIP", bytes(cb)))

    # SKEL (with kSkelCanonicalAxes = 1, unit scales omitted cleanly)
    sb = bytearray()
    sb += struct.pack("<I", 1)  # kSkelVersion
    write_str(sb, skeleton_name)
    sb += struct.pack("<fII", 1.0, K_SKEL_CANONICAL_AXES, 0)
    chunks.append((b"SKEL", bytes(sb)))

    # DF3C (only if non-empty, matching dfo_df3::Write)
    if df3c["loop_frame"] != -1 or df3c["flags"] != 0 or df3c["notes"]:
        db = bytearray()
        db += struct.pack("<IiII", 1, int(df3c["loop_frame"]), int(df3c["flags"]), len(df3c["notes"]))
        for tm, txt in df3c["notes"]:
            db += struct.pack("<f", float(tm))
            write_str(db, txt)
        chunks.append((b"DF3C", bytes(db)))

    # Assemble DFO 2.0 file
    nchunks = len(chunks)
    table_end = 16 + nchunks * 12
    cur_off = (table_end + 3) & ~3
    offsets = []
    padded_payloads = []
    for cid, payload in chunks:
        offsets.append((cid, cur_off, len(payload)))
        pad = (4 - (len(payload) & 3)) & 3
        padded_payloads.append(payload + (b"\x00" * pad))
        cur_off += len(payload) + pad

    out = bytearray()
    out += struct.pack("<4sHHI3sB", b"DFO\0", DF2DFO_MAJOR, DF2DFO_MINOR, nchunks, b"DF3", DF2DFO_PROFILE_REV)
    for cid, off, sz in offsets:
        out += struct.pack("<4sII", cid, off, sz)
    while len(out) < offsets[0][1]:
        out.append(0)
    for pp in padded_payloads:
        out += pp

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(bytes(out))


def topo_order(nodes: list) -> list:
    n = len(nodes)
    state = [0] * n
    order = []
    for i in range(n):
        if state[i] == 2:
            continue
        chain = []
        cur = i
        while cur >= 0 and state[cur] != 2:
            state[cur] = 1
            chain.append(cur)
            cur = nodes[cur]["parent"]
        for idx in reversed(chain):
            state[idx] = 2
            order.append(idx)
    return order


def eval_rest_worlds(nodes: list, scales: list):
    n = len(nodes)
    order = topo_order(nodes)
    w_mat = [None] * n
    w_rot = [None] * n
    w_pos = [None] * n
    for i in order:
        nd = nodes[i]
        s = scales[i] if i < len(scales) else 1.0
        loc = make_trs_mat(nd["t"], nd["q"], s)
        p = nd["parent"]
        if p >= 0:
            wm = w_mat[p] @ loc
            wr = (w_rot[p] @ nd["q"]).normalized()
        else:
            wm = loc
            wr = nd["q"].normalized()
        w_mat[i] = wm
        w_rot[i] = wr
        w_pos[i] = Vector((wm[0][3], wm[1][3], wm[2][3]))
    return order, w_mat, w_rot, w_pos


# Primary child used to measure canonical bone segment direction for T-pose <-> A-pose alignment.
SEGMENT_CHILD = {
    "Spine": "Spine1",
    "Spine1": "Spine2",
    "Spine2": "Neck",
    "Neck": "Head",
    "LeftShoulder": "LeftArm",
    "LeftArm": "LeftForeArm",
    "LeftForeArm": "LeftHand",
    "LeftHand": "LeftHandMiddle1",
    "RightShoulder": "RightArm",
    "RightArm": "RightForeArm",
    "RightForeArm": "RightHand",
    "RightHand": "RightHandMiddle1",
    "LeftUpLeg": "LeftLeg",
    "LeftLeg": "LeftFoot",
    "LeftFoot": "LeftToeBase",
    "RightUpLeg": "RightLeg",
    "RightLeg": "RightFoot",
    "RightFoot": "RightToeBase",
    "LeftHandThumb1": "LeftHandThumb2",
    "LeftHandThumb2": "LeftHandThumb3",
    "LeftHandIndex1": "LeftHandIndex2",
    "LeftHandIndex2": "LeftHandIndex3",
    "LeftHandRing1": "LeftHandRing2",
    "LeftHandRing2": "LeftHandRing3",
    "RightHandThumb1": "RightHandThumb2",
    "RightHandThumb2": "RightHandThumb3",
    "RightHandIndex1": "RightHandIndex2",
    "RightHandIndex2": "RightHandIndex3",
    "RightHandRing1": "RightHandRing2",
    "RightHandRing2": "RightHandRing3",
}

INHERIT_ALIGN_FROM = {
    "LeftArmTwist": "LeftArm",
    "RightArmTwist": "RightArm",
    "LeftForeArmTwist": "LeftForeArm",
    "RightForeArmTwist": "RightForeArm",
    "LeftUpLegTwist": "LeftUpLeg",
    "RightUpLegTwist": "RightUpLeg",
    "LeftToeBase": "LeftFoot",
    "RightToeBase": "RightFoot",
    "LeftHandThumb3": "LeftHandThumb2",
    "RightHandThumb3": "RightHandThumb2",
    "LeftHandIndex3": "LeftHandIndex2",
    "RightHandIndex3": "RightHandIndex2",
    "LeftHandRing3": "LeftHandRing2",
    "RightHandRing3": "RightHandRing2",
}


class RetargetContext:
    def __init__(self, dst_model_dfo: dict, spec: dict):
        self.dst_nodes = dst_model_dfo["nodes"]
        self.dst_scales = dst_model_dfo["skel"]["node_scales"]
        self.dst_name_to_idx = {nd["name"]: i for i, nd in enumerate(self.dst_nodes)}
        self.dst_order, self.dst_wmat, self.dst_wrot, self.dst_wpos = eval_rest_worlds(
            self.dst_nodes, self.dst_scales
        )
        # legacy_name -> dst_name
        self.legacy_to_dst = dict(spec.get("legacy_retarget_map", {}))
        self.dst_to_legacy = {v: k for k, v in self.legacy_to_dst.items()}

        # Precompute new leg metrics
        l_hp = self.dst_wpos[self.dst_name_to_idx["Hips"]]
        l_up = self.dst_wpos[self.dst_name_to_idx["LeftUpLeg"]]
        l_kn = self.dst_wpos[self.dst_name_to_idx["LeftLeg"]]
        l_ft = self.dst_wpos[self.dst_name_to_idx["LeftFoot"]]
        self.new_leg_len = (l_kn - l_up).length + (l_ft - l_kn).length
        self.new_ankle_z = l_ft.z  # ~3.54u above Z=0 floor
        self.new_hips_above_upleg = l_hp.z - l_up.z  # ~1.19u

        # Cache per-source-skeleton rest calibration keyed by (tuple(names), hips_t)
        self._src_calib_cache = {}

    def get_source_calibration(self, src_nodes: list, src_scales: list) -> dict:
        key = (len(src_nodes), tuple(nd["name"] for nd in src_nodes), round(src_scales[0], 4))
        if key in self._src_calib_cache:
            return self._src_calib_cache[key]

        src_name_to_idx = {nd["name"]: i for i, nd in enumerate(src_nodes)}
        src_order, src_wmat, src_wrot, src_wpos = eval_rest_worlds(src_nodes, src_scales)

        # Compute per-bone rest alignment A_i: rotates dst bone from its rest (A-pose)
        # into the same anatomical world orientation as src rest (T-pose / splayed legs).
        align_by_dst = {}
        for dst_name, src_name in self.dst_to_legacy.items():
            if src_name not in src_name_to_idx or dst_name not in self.dst_name_to_idx:
                continue
            if dst_name in SEGMENT_CHILD:
                child_dst = SEGMENT_CHILD[dst_name]
                child_src = self.dst_to_legacy.get(child_dst, child_dst)
                if child_dst in self.dst_name_to_idx and child_src in src_name_to_idx:
                    d_dst = self.dst_wpos[self.dst_name_to_idx[child_dst]] - self.dst_wpos[self.dst_name_to_idx[dst_name]]
                    d_src = src_wpos[src_name_to_idx[child_src]] - src_wpos[src_name_to_idx[src_name]]
                    if d_dst.length > 1e-4 and d_src.length > 1e-4:
                        align_by_dst[dst_name] = shortest_arc_quat(d_dst, d_src)
                        continue
            elif dst_name in ("WeaponHand_R", "WeaponHand_L"):
                # Align weapon grip bone's blade/barrel axis (+Z col2 in DF3) directly
                # to legacy rhang_tag_bone / lhang_tag_bone +Z axis (eliminates 10 deg rest pitch diff).
                di = self.dst_name_to_idx[dst_name]
                si = src_name_to_idx[src_name]
                z_dst = Vector((self.dst_wmat[di][0][2], self.dst_wmat[di][1][2], self.dst_wmat[di][2][2]))
                z_src = Vector((src_wmat[si][0][2], src_wmat[si][1][2], src_wmat[si][2][2]))
                if z_dst.length > 1e-4 and z_src.length > 1e-4:
                    align_by_dst[dst_name] = shortest_arc_quat(z_dst, z_src)
                    continue
            align_by_dst[dst_name] = Quaternion((1.0, 0.0, 0.0, 0.0))

        for dst_name, ref_name in INHERIT_ALIGN_FROM.items():
            if ref_name in align_by_dst:
                align_by_dst[dst_name] = align_by_dst[ref_name].copy()

        # Precompute C_i = inv(R_src_rest[src]) * A_i * R_dst_rest[dst]
        # So R_dst_world(k) = R_src_world(k) * C_i
        c_by_dst_idx = {}
        dst_to_src_idx = {}
        for dst_name, src_name in self.dst_to_legacy.items():
            if src_name not in src_name_to_idx or dst_name not in self.dst_name_to_idx:
                continue
            di = self.dst_name_to_idx[dst_name]
            si = src_name_to_idx[src_name]
            dst_to_src_idx[di] = si
            a_q = align_by_dst.get(dst_name, Quaternion((1.0, 0.0, 0.0, 0.0)))
            r_dst_aligned = (a_q @ self.dst_wrot[di]).normalized()
            c_q = (src_wrot[si].inverted() @ r_dst_aligned).normalized()
            c_by_dst_idx[di] = c_q

        # Leg scale ratio from actual source rest skeleton
        if "LeftUpLeg" in src_name_to_idx and "LeftLeg" in src_name_to_idx and "LeftFoot" in src_name_to_idx:
            sh = src_wpos[src_name_to_idx["Hips"]]
            su = src_wpos[src_name_to_idx["LeftUpLeg"]]
            sk = src_wpos[src_name_to_idx["LeftLeg"]]
            sf = src_wpos[src_name_to_idx["LeftFoot"]]
            old_leg_len = (sk - su).length + (sf - sk).length
            leg_scale = self.new_leg_len / old_leg_len if old_leg_len > 1.0 else 1.1545
            old_hips_above_upleg = sh.z - su.z
        else:
            leg_scale = 1.1545
            old_hips_above_upleg = 0.0

        # Legacy ankle height above floor in standing pose (~4.18u in BOTH_STAND1)
        old_ankle_z = 4.18
        hips_pelvis_dz = self.new_hips_above_upleg - old_hips_above_upleg * leg_scale

        calib = {
            "src_name_to_idx": src_name_to_idx,
            "src_order": src_order,
            "src_wrot": src_wrot,
            "src_wpos": src_wpos,
            "dst_to_src_idx": dst_to_src_idx,
            "c_by_dst_idx": c_by_dst_idx,
            "leg_scale": leg_scale,
            "old_ankle_z": old_ankle_z,
            "hips_pelvis_dz": hips_pelvis_dz,
        }
        self._src_calib_cache[key] = calib
        return calib

    def retarget_clip(self, src_dfo: dict) -> dict:
        clip = src_dfo["clip"]
        if clip is None:
            raise ValueError("Input DFO is not a clip")

        src_nodes = src_dfo["nodes"]
        src_scales = src_dfo["skel"]["node_scales"]
        calib = self.get_source_calibration(src_nodes, src_scales)
        src_tracks = clip["tracks"]
        src_order = calib["src_order"]
        src_name_to_idx = calib["src_name_to_idx"]
        dst_to_src_idx = calib["dst_to_src_idx"]
        c_by_dst_idx = calib["c_by_dst_idx"]

        # Build unified strictly increasing keyframe time grid from source tracks.
        # Usually all 53 tracks share the exact same grid; taking the union preserves
        # any clip that has variable-rate tracks without losing a single key.
        time_set = set()
        for tr in src_tracks.values():
            for tv in tr["times"]:
                time_set.add(round(tv, 6))
        if not time_set:
            fps = clip["fps"] if clip["fps"] > 1e-4 else 20.0
            n_f = max(1, clip["frames"])
            times = [k / fps for k in range(n_f)]
        else:
            # Prefer exact floats from the longest track when all tracks match its grid
            longest = max(src_tracks.values(), key=lambda t: len(t["times"]))
            if len(time_set) == len(longest["times"]):
                times = list(longest["times"])
            else:
                times = sorted(time_set)
        nkeys = len(times)

        # Pre-index source track sampling arrays per src node index
        src_n = len(src_nodes)
        src_track_by_idx = [None] * src_n
        for bname, tr in src_tracks.items():
            si = src_name_to_idx.get(bname)
            if si is not None:
                src_track_by_idx[si] = tr

        def sample_src_track(tr, k_idx, tv, rest_nd, rest_s):
            t_arr = tr["times"]
            nk = len(t_arr)
            if nk == 1:
                lo = hi = 0
                f = 0.0
            elif k_idx < nk and abs(t_arr[k_idx] - tv) < 1e-5:
                lo = hi = k_idx
                f = 0.0
            elif tv <= t_arr[0]:
                lo = hi = 0
                f = 0.0
            elif tv >= t_arr[-1]:
                lo = hi = nk - 1
                f = 0.0
            else:
                # binary search
                lo = 0
                hi = nk - 1
                while lo + 1 < hi:
                    mid = (lo + hi) // 2
                    if t_arr[mid] <= tv:
                        lo = mid
                    else:
                        hi = mid
                dt = t_arr[hi] - t_arr[lo]
                f = (tv - t_arr[lo]) / dt if dt > 1e-7 else 0.0

            if tr["t"] is not None:
                t = tr["t"][lo] if lo == hi else tr["t"][lo].lerp(tr["t"][hi], f)
            else:
                t = rest_nd["t"]
            q = tr["q"][lo] if lo == hi else tr["q"][lo].slerp(tr["q"][hi], f)
            if tr["s"] is not None:
                s = tr["s"][lo] if lo == hi else (tr["s"][lo] + (tr["s"][hi] - tr["s"][lo]) * f)
            else:
                s = 1.0
            return t, q, s

        dst_n = len(self.dst_nodes)
        dst_local_t = [None] * dst_n
        dst_local_q = [[None] * nkeys for _ in range(dst_n)]
        # Only root and Hips carry animated local translations
        idx_root = self.dst_name_to_idx["model_root"]
        idx_motion = self.dst_name_to_idx["Motion"]
        idx_hips = self.dst_name_to_idx["Hips"]
        dst_local_t[idx_root] = [None] * nkeys
        dst_local_t[idx_hips] = [None] * nkeys

        src_idx_root = src_name_to_idx.get("model_root", 0)
        src_idx_hips = src_name_to_idx.get("Hips", 1)
        src_idx_motion = src_name_to_idx.get("Motion", -1)

        leg_scale = calib["leg_scale"]
        old_ankle_z = calib["old_ankle_z"]
        new_ankle_z = self.new_ankle_z
        hips_pelvis_dz = calib["hips_pelvis_dz"]

        # Track which source bones are actually animated in this clip
        animated_dst = set()
        for di, si in dst_to_src_idx.items():
            if src_track_by_idx[si] is not None:
                animated_dst.add(di)

        # Finger synthesis helpers (applied whenever Middle/Pinky/*3 lack direct legacy tracks)
        finger_synth_specs = []
        for side in ("Left", "Right"):
            for seg in (1, 2):
                mid_i = self.dst_name_to_idx[f"{side}HandMiddle{seg}"]
                pk_i = self.dst_name_to_idx[f"{side}HandPinky{seg}"]
                ix_i = self.dst_name_to_idx[f"{side}HandIndex{seg}"]
                rg_i = self.dst_name_to_idx[f"{side}HandRing{seg}"]
                if mid_i not in animated_dst and ix_i in animated_dst and rg_i in animated_dst:
                    finger_synth_specs.append(("blend", mid_i, ix_i, rg_i, 0.5))
                if pk_i not in animated_dst and rg_i in animated_dst:
                    finger_synth_specs.append(("copy", pk_i, rg_i, -1, 1.0))
            for fn in ("Thumb", "Index", "Middle", "Ring", "Pinky"):
                f3 = self.dst_name_to_idx[f"{side}Hand{fn}3"]
                f2 = self.dst_name_to_idx[f"{side}Hand{fn}2"]
                if f3 not in animated_dst:
                    finger_synth_specs.append(("scale", f3, f2, -1, 0.65))

        for k in range(nkeys):
            tv = times[k]
            # 1. Evaluate source skeleton world transforms at key k
            sw_mat = [None] * src_n
            sw_rot = [None] * src_n
            sw_pos = [None] * src_n
            for si in src_order:
                snd = src_nodes[si]
                tr = src_track_by_idx[si]
                if tr is not None:
                    lt, lq, ls = sample_src_track(tr, k, tv, snd, src_scales[si])
                else:
                    lt, lq, ls = snd["t"], snd["q"], src_scales[si]
                loc = make_trs_mat(lt, lq, ls)
                p = snd["parent"]
                if p >= 0:
                    wm = sw_mat[p] @ loc
                    wr = (sw_rot[p] @ lq).normalized()
                else:
                    wm = loc
                    wr = lq.normalized()
                sw_mat[si] = wm
                sw_rot[si] = wr
                sw_pos[si] = Vector((wm[0][3], wm[1][3], wm[2][3]))

            # 2. Evaluate target skeleton world & local poses
            dw_rot = [None] * dst_n

            # model_root: exact root translation & rotation from source (keeps -24u & combat lunges)
            root_t = sw_pos[src_idx_root].copy()
            root_q = (sw_rot[src_idx_root] @ c_by_dst_idx[idx_root]).normalized()
            dst_local_t[idx_root][k] = root_t
            dst_local_q[idx_root][k] = root_q
            dw_rot[idx_root] = root_q

            # Motion (child of model_root in df3_humanoid): preserve world orientation of legacy Motion
            if src_idx_motion >= 0 and idx_motion in c_by_dst_idx:
                mot_w = (sw_rot[src_idx_motion] @ c_by_dst_idx[idx_motion]).normalized()
                mot_loc_q = (root_q.inverted() @ mot_w).normalized()
                # Clean near-identity numerical noise from conj(Hips.q) * Hips.q
                if abs(mot_loc_q.w) > 0.999999:
                    mot_loc_q = Quaternion((1.0, 0.0, 0.0, 0.0))
                    mot_w = root_q.copy()
            else:
                mot_loc_q = Quaternion((1.0, 0.0, 0.0, 0.0))
                mot_w = root_q.copy()
            dst_local_q[idx_motion][k] = mot_loc_q
            dw_rot[idx_motion] = mot_w

            # Hips (child of Motion): scale position relative to model_root with ankle floor anchor
            hips_rel_root = root_q.inverted() @ (sw_pos[src_idx_hips] - root_t)
            hips_new_rel_root = Vector((
                hips_rel_root.x * leg_scale,
                hips_rel_root.y * leg_scale,
                (hips_rel_root.z - old_ankle_z) * leg_scale + new_ankle_z + hips_pelvis_dz,
            ))
            hips_loc_t = mot_loc_q.inverted() @ hips_new_rel_root
            hips_w = (sw_rot[src_idx_hips] @ c_by_dst_idx[idx_hips]).normalized()
            hips_loc_q = (mot_w.inverted() @ hips_w).normalized()
            dst_local_t[idx_hips][k] = hips_loc_t
            dst_local_q[idx_hips][k] = hips_loc_q
            dw_rot[idx_hips] = hips_w

            # Remaining bones in topological order
            for di in self.dst_order:
                if di in (idx_root, idx_motion, idx_hips):
                    continue
                p = self.dst_nodes[di]["parent"]
                pw = dw_rot[p] if p >= 0 else Quaternion((1.0, 0.0, 0.0, 0.0))
                if di in c_by_dst_idx:
                    si = dst_to_src_idx[di]
                    if di in animated_dst:
                        w_q = (sw_rot[si] @ c_by_dst_idx[di]).normalized()
                        loc_q = (pw.inverted() @ w_q).normalized()
                    else:
                        loc_q = self.dst_nodes[di]["q"].copy()
                        w_q = (pw @ loc_q).normalized()
                else:
                    loc_q = self.dst_nodes[di]["q"].copy()
                    w_q = (pw @ loc_q).normalized()
                dst_local_q[di][k] = loc_q
                dw_rot[di] = w_q

            # Procedural finger synthesis (local delta from rest)
            q_id = Quaternion((1.0, 0.0, 0.0, 0.0))
            for mode, dst_i, ref_a, ref_b, w_val in finger_synth_specs:
                rest_a = self.dst_nodes[ref_a]["q"]
                da = (rest_a.inverted() @ dst_local_q[ref_a][k]).normalized()
                if da.w < 0.0:
                    da.negate()
                if mode == "blend":
                    rest_b = self.dst_nodes[ref_b]["q"]
                    db = (rest_b.inverted() @ dst_local_q[ref_b][k]).normalized()
                    if db.w < 0.0:
                        db.negate()
                    delta = da.slerp(db, w_val)
                elif mode == "copy":
                    delta = da
                else:
                    delta = q_id.slerp(da, w_val)
                dst_local_q[dst_i][k] = (self.dst_nodes[dst_i]["q"] @ delta).normalized()

        # Build compact output tracks:
        #   - Ensure shortest-arc quaternion sign continuity across keys
        #   - Omit tracks whose bone stays identically at rest across all keys
        #     (always keep model_root and Hips so clip duration / root offset hold)
        #   - Drop constant rest translations (owner rule 22.09)
        tracks_out = []
        keep_always = {idx_root, idx_hips}
        for di in range(dst_n):
            qs = dst_local_q[di]
            ts = dst_local_t[di]
            rest_q = self.dst_nodes[di]["q"]
            rest_t = self.dst_nodes[di]["t"]

            # Enforce sign continuity
            for k in range(1, nkeys):
                if qs[k - 1].dot(qs[k]) < 0.0:
                    qs[k] = -qs[k]

            q_diff = False
            for q in qs:
                if abs(q.dot(rest_q)) < 0.9999995:  # ~0.11 deg
                    q_diff = True
                    break

            t_diff = False
            if ts is not None:
                for v in ts:
                    if (v - rest_t).length > 1e-4:
                        t_diff = True
                        break

            if not q_diff and not t_diff and di not in keep_always:
                continue

            tracks_out.append({
                "node": di,
                "times": times,
                "t": ts if t_diff else None,
                "q": qs,
                "s": None,  # canonical df3_humanoid has unit scales everywhere
            })

        return {
            "clip_name": clip["name"],
            "clip_flags": clip["flags"],
            "type_mask": clip["type_mask"],
            "fps": clip["fps"],
            "frames": clip["frames"],
            "markers": clip["markers"],
            "tracks": tracks_out,
            "df3c": src_dfo["df3c"],
            "source_hash": src_dfo["raw_hash"],
        }


def build_blender_action(arm_obj, dst_nodes, dst_rest_wrot, retargeted: dict):
    """Create a native Blender 5.2 Action on arm_obj from retargeted DF3 tracks."""
    action_name = retargeted["clip_name"]
    act = bpy.data.actions.new(name=action_name)
    act.use_fake_user = True
    if arm_obj.animation_data is None:
        arm_obj.animation_data_create()
    arm_obj.animation_data.action = act

    # Blender pose_bone basis transforms:
    # A bone's pose matrix in armature space is:
    #   M_pose_world = M_parent_pose_world * M_rest_local * M_pose_basis
    # Therefore in Blender armature space (same frame as bone.matrix_local):
    #   M_pose_basis = inv(M_rest_local) * M_target_local_bl
    # Convert DF3 local (t, q) -> Blender local (t_bl, q_bl):
    #   In DF3:  p_parent = R_df3 * p_child + t_df3
    #   In Blender: R_bl = R_d2b * R_df3 * R_b2d, t_bl = R_d2b * t_df3 * METRES_PER_UNIT
    # Note: bone.matrix_local already encodes each bone's edit-bone basis (Y along bone),
    # while glTF/DF3 NODE local (t, q) is relative to the parent's bone-local frame!
    # Check exact bone_local_rest in Blender from edit/data bones:
    arm_data = arm_obj.data
    bone_rest_bl = {}
    bone_rest_local_bl = {}
    for b in arm_data.bones:
        bone_rest_bl[b.name] = b.matrix_local.copy()
    for b in arm_data.bones:
        if b.parent is not None:
            bone_rest_local_bl[b.name] = b.parent.matrix_local.inverted() @ b.matrix_local
        else:
            bone_rest_local_bl[b.name] = b.matrix_local.copy()

    # Precompute per-bone basis rotation from DF3 bone space to Blender bone space
    # Since df3_humanoid.glb was exported directly from df3_humanoid.blend via glTF (+Y up)
    # and compiled by df3convert model:
    #   world_mat_df3_in_bl = R_d2b * world_mat_df3 * R_b2d
    # Let's map world rotations directly into Blender pose bones for exact zero-error match!
    fps = retargeted["fps"] if retargeted["fps"] > 1e-4 else 20.0
    tracks = retargeted["tracks"]
    nkeys = len(tracks[0]["times"]) if tracks else 1
    track_by_node = {tr["node"]: tr for tr in tracks}
    order = topo_order(dst_nodes)

    for pb in arm_obj.pose.bones:
        pb.rotation_mode = "QUATERNION"

    # Evaluate and keyframe each frame
    for k in range(nkeys):
        frame = 1.0 + k
        # 1. Compute DF3 world matrices for this key
        dw_mat = [None] * len(dst_nodes)
        for i in order:
            nd = dst_nodes[i]
            tr = track_by_node.get(i)
            t = tr["t"][k] if (tr is not None and tr["t"] is not None) else nd["t"]
            q = tr["q"][k] if tr is not None else nd["q"]
            loc = make_trs_mat(t, q, 1.0)
            p = nd["parent"]
            dw_mat[i] = (dw_mat[p] @ loc) if p >= 0 else loc

        # 2. Compute exact Blender armature-space matrices for each bone:
        # In glTF export, bone Y-axis is exported as the node's local +Y (or +Z/+X mapped via glTF).
        # Specifically: world_bl_rot = R_d2b @ dw_rot @ R_b2d @ (bone_rest_world_bl_rot_fix)
        # Better: delta_world_bl = R_d2b @ (dw_rot @ inv(dst_rest_wrot)) @ R_b2d
        #         pose_world_bl_rot = delta_world_bl @ bone_rest_bl.to_3x3()
        #         pose_world_bl_pos = R_d2b @ dw_pos * METRES_PER_UNIT
        pose_world_bl = {}
        for i in order:
            bname = dst_nodes[i]["name"]
            if bname not in bone_rest_bl:
                continue
            dw_rot = dw_mat[i].to_3x3().to_quaternion()
            delta_df3 = (dw_rot @ dst_rest_wrot[i].inverted()).normalized()
            delta_bl = (R_DF3_TO_BL @ delta_df3.to_matrix() @ R_BL_TO_DF3)
            rest_m = bone_rest_bl[bname]
            rot_bl = delta_bl @ rest_m.to_3x3()
            pos_df3 = Vector((dw_mat[i][0][3], dw_mat[i][1][3], dw_mat[i][2][3]))
            pos_bl = (R_DF3_TO_BL @ pos_df3) * METRES_PER_UNIT
            m_bl = rot_bl.to_4x4()
            m_bl[0][3] = pos_bl.x
            m_bl[1][3] = pos_bl.y
            m_bl[2][3] = pos_bl.z
            pose_world_bl[bname] = m_bl

        # 3. Convert pose_world_bl to pose_bone.matrix_basis and insert keyframes
        for i in order:
            bname = dst_nodes[i]["name"]
            if bname not in arm_obj.pose.bones or bname not in pose_world_bl:
                continue
            pb = arm_obj.pose.bones[bname]
            b = arm_data.bones[bname]
            if b.parent is not None and b.parent.name in pose_world_bl:
                m_local_pose = pose_world_bl[b.parent.name].inverted() @ pose_world_bl[bname]
            else:
                m_local_pose = pose_world_bl[bname]
            m_basis = bone_rest_local_bl[bname].inverted() @ m_local_pose
            loc, rot, _ = m_basis.decompose()
            pb.location = loc
            pb.rotation_quaternion = rot
            if i in track_by_node:
                if track_by_node[i]["t"] is not None:
                    pb.keyframe_insert(data_path="location", frame=frame)
                pb.keyframe_insert(data_path="rotation_quaternion", frame=frame)

    return act


def make_material(name: str, rgba, roughness=0.45, metallic=0.05):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = rgba
        bsdf.inputs["Roughness"].default_value = roughness
        bsdf.inputs["Metallic"].default_value = metallic
    return m


def add_cylinder_segment(col, name, p0: Vector, p1: Vector, radius: float, mat):
    vec = p1 - p0
    length = vec.length
    if length < 1e-4:
        return None
    bpy.ops.mesh.primitive_cylinder_add(vertices=12, radius=radius, depth=length, location=(p0 + p1) * 0.5)
    obj = bpy.context.active_object
    obj.name = name
    q = Vector((0.0, 0.0, 1.0)).rotation_difference(vec.normalized())
    obj.rotation_mode = "QUATERNION"
    obj.rotation_quaternion = q
    obj.data.materials.append(mat)
    for c in list(obj.users_collection):
        c.objects.unlink(obj)
    col.objects.link(obj)
    return obj


def render_side_by_side(
    arm_obj,
    dst_nodes,
    dst_rest_wrot,
    src_dfo: dict,
    retargeted: dict,
    clip_label: str,
    key_idx: int,
    out_png: Path,
):
    """Render side-by-side comparison: LEFT = legacy _humanoid skeleton + saber,
    RIGHT = retargeted df3_humanoid mannequin + saber on WeaponHand_R."""
    scene = bpy.context.scene
    temp_col = bpy.data.collections.new(f"Compare_{clip_label}_{key_idx}")
    scene.collection.children.link(temp_col)

    mat_old = make_material("CmpOldBone", (0.85, 0.35, 0.15, 1.0), 0.35, 0.1)
    mat_old_j = make_material("CmpOldJoint", (1.0, 0.72, 0.25, 1.0), 0.3, 0.2)
    mat_saber = make_material("CmpSaberBlade", (0.15, 0.75, 1.0, 1.0), 0.15, 0.0)
    mat_hilt = make_material("CmpSaberHilt", (0.18, 0.20, 0.24, 1.0), 0.3, 0.8)
    mat_floor = make_material("CmpFloor", (0.22, 0.24, 0.28, 1.0), 0.85, 0.0)

    # 1. Pose df3_humanoid arm_obj at key_idx, shifted +0.65m along +X (right side in camera)
    # Wait: camera looks from -Y toward +Y (front view), so -X is right side of screen, +X is left side!
    # Let's place OLD on +0.62m X (left of screen) and NEW on -0.62m X (right of screen).
    old_x_off = Vector((0.62, 0.0, 0.0))
    new_x_off = Vector((-0.62, 0.0, 0.0))

    # Pose NEW armature directly via build_blender_action logic for single key
    order = topo_order(dst_nodes)
    track_by_node = {tr["node"]: tr for tr in retargeted["tracks"]}
    dw_mat = [None] * len(dst_nodes)
    for i in order:
        nd = dst_nodes[i]
        tr = track_by_node.get(i)
        t = tr["t"][key_idx] if (tr is not None and tr["t"] is not None) else nd["t"]
        q = tr["q"][key_idx] if tr is not None else nd["q"]
        loc = make_trs_mat(t, q, 1.0)
        p = nd["parent"]
        dw_mat[i] = (dw_mat[p] @ loc) if p >= 0 else loc

    arm_data = arm_obj.data
    bone_rest_bl = {b.name: b.matrix_local.copy() for b in arm_data.bones}
    bone_rest_local_bl = {
        b.name: (b.parent.matrix_local.inverted() @ b.matrix_local if b.parent else b.matrix_local.copy())
        for b in arm_data.bones
    }
    pose_world_bl = {}
    for i in order:
        bname = dst_nodes[i]["name"]
        if bname not in bone_rest_bl:
            continue
        dw_rot = dw_mat[i].to_3x3().to_quaternion()
        delta_df3 = (dw_rot @ dst_rest_wrot[i].inverted()).normalized()
        delta_bl = R_DF3_TO_BL @ delta_df3.to_matrix() @ R_BL_TO_DF3
        rot_bl = delta_bl @ bone_rest_bl[bname].to_3x3()
        pos_df3 = Vector((dw_mat[i][0][3], dw_mat[i][1][3], dw_mat[i][2][3]))
        pos_bl = (R_DF3_TO_BL @ pos_df3) * METRES_PER_UNIT
        m_bl = rot_bl.to_4x4()
        m_bl[0][3] = pos_bl.x
        m_bl[1][3] = pos_bl.y
        m_bl[2][3] = pos_bl.z
        pose_world_bl[bname] = m_bl

    # Temporarily detach any active Action so Blender does not overwrite our manual key_idx pose on render
    saved_action = arm_obj.animation_data.action if arm_obj.animation_data else None
    if arm_obj.animation_data:
        arm_obj.animation_data.action = None

    arm_obj.location = new_x_off
    for i in order:
        bname = dst_nodes[i]["name"]
        if bname not in arm_obj.pose.bones or bname not in pose_world_bl:
            continue
        pb = arm_obj.pose.bones[bname]
        b = arm_data.bones[bname]
        if b.parent is not None and b.parent.name in pose_world_bl:
            m_loc = pose_world_bl[b.parent.name].inverted() @ pose_world_bl[bname]
        else:
            m_loc = pose_world_bl[bname]
        m_basis = bone_rest_local_bl[bname].inverted() @ m_loc
        loc, rot, _ = m_basis.decompose()
        pb.rotation_mode = "QUATERNION"
        pb.location = loc
        pb.rotation_quaternion = rot

    # Add saber proxy on NEW WeaponHand_R (blade along bone +Z in DF3 -> +X forward in rest)
    idx_wr = next((i for i, nd in enumerate(dst_nodes) if nd["name"] == "WeaponHand_R"), -1)
    if idx_wr >= 0:
        wm = dw_mat[idx_wr]
        p_hand = (R_DF3_TO_BL @ Vector((wm[0][3], wm[1][3], wm[2][3]))) * METRES_PER_UNIT + new_x_off
        # In DF3 WeaponHand_R rest, col2 (+Z) is +X forward (blade direction)
        blade_dir_df3 = Vector((wm[0][2], wm[1][2], wm[2][2])).normalized()
        blade_dir_bl = (R_DF3_TO_BL @ blade_dir_df3).normalized()
        add_cylinder_segment(temp_col, "NewHilt", p_hand - blade_dir_bl * 0.14, p_hand + blade_dir_bl * 0.12, 0.018, mat_hilt)
        add_cylinder_segment(temp_col, "NewBlade", p_hand + blade_dir_bl * 0.12, p_hand + blade_dir_bl * 1.05, 0.014, mat_saber)

    # 2. Build OLD _humanoid stick-figure skeleton + saber proxy at key_idx on LEFT (+0.62m X)
    src_nodes = src_dfo["nodes"]
    src_scales = src_dfo["skel"]["node_scales"]
    src_tracks = src_dfo["clip"]["tracks"]
    src_ord = topo_order(src_nodes)
    sw_mat = [None] * len(src_nodes)
    for si in src_ord:
        snd = src_nodes[si]
        tr = src_tracks.get(snd["name"])
        if tr is not None:
            kk = min(key_idx, len(tr["times"]) - 1)
            lt = tr["t"][kk] if tr["t"] is not None else snd["t"]
            lq = tr["q"][kk]
            ls = tr["s"][kk] if tr["s"] is not None else 1.0
        else:
            lt, lq, ls = snd["t"], snd["q"], src_scales[si]
        loc = make_trs_mat(lt, lq, ls)
        p = snd["parent"]
        sw_mat[si] = (sw_mat[p] @ loc) if p >= 0 else loc

    skip_old_bones = {"Motion", "ltail", "rtail", "ceyebrow", "lblip2", "rblip2", "ltlip2", "rtlip2", "mc5", "mc7"}
    old_pos_bl = []
    for si in range(len(src_nodes)):
        v = Vector((sw_mat[si][0][3], sw_mat[si][1][3], sw_mat[si][2][3]))
        old_pos_bl.append((R_DF3_TO_BL @ v) * METRES_PER_UNIT + old_x_off)

    for si, snd in enumerate(src_nodes):
        p = snd["parent"]
        if p <= 0 or snd["name"] in skip_old_bones:
            continue
        if src_nodes[p]["name"] in skip_old_bones:
            continue
        r = 0.022 if "Hand" not in snd["name"] and "Eye" not in snd["name"] and "Jaw" not in snd["name"] else 0.009
        add_cylinder_segment(temp_col, f"OldBone_{si}", old_pos_bl[p], old_pos_bl[si], r, mat_old)

    # Joint spheres for key OLD landmarks
    for bname in ("Hips", "Head", "LeftShoulder", "RightShoulder", "LeftForeArm", "RightForeArm",
                  "LeftHand", "RightHand", "LeftLeg", "RightLeg", "LeftFoot", "RightFoot"):
        si = next((i for i, nd in enumerate(src_nodes) if nd["name"] == bname), -1)
        if si >= 0:
            rad = 0.09 if bname == "Head" else 0.032
            bpy.ops.mesh.primitive_uv_sphere_add(segments=12, ring_count=8, radius=rad, location=old_pos_bl[si])
            sp = bpy.context.active_object
            sp.data.materials.append(mat_old_j)
            for c in list(sp.users_collection):
                c.objects.unlink(sp)
            temp_col.objects.link(sp)

    # Saber proxy on OLD rhang_tag_bone (blade along col2 / +Z in DF3!)
    si_rh = next((i for i, nd in enumerate(src_nodes) if nd["name"] == "rhang_tag_bone"), -1)
    if si_rh >= 0:
        wm = sw_mat[si_rh]
        p_hand = old_pos_bl[si_rh]
        blade_dir_df3 = Vector((wm[0][2], wm[1][2], wm[2][2])).normalized()
        blade_dir_bl = (R_DF3_TO_BL @ blade_dir_df3).normalized()
        add_cylinder_segment(temp_col, "OldHilt", p_hand - blade_dir_bl * 0.14, p_hand + blade_dir_bl * 0.12, 0.018, mat_hilt)
        add_cylinder_segment(temp_col, "OldBlade", p_hand + blade_dir_bl * 0.12, p_hand + blade_dir_bl * 1.05, 0.014, mat_saber)

    # Floor plane at Z = -24u (-0.6096m) matching clip model_root.z
    floor_z = dw_mat[0][2][3] * METRES_PER_UNIT
    bpy.ops.mesh.primitive_plane_add(size=4.5, location=(0.0, 0.0, floor_z))
    fl = bpy.context.active_object
    fl.data.materials.append(mat_floor)
    for c in list(fl.users_collection):
        c.objects.unlink(fl)
    temp_col.objects.link(fl)

    # Camera & lighting (front-3/4 view showing both characters clearly)
    cam_data = bpy.data.cameras.new("CmpCam")
    cam_data.lens = 45.0
    cam_obj = bpy.data.objects.new("CmpCam", cam_data)
    temp_col.objects.link(cam_obj)
    cam_loc = Vector((0.32, -4.35, floor_z + 1.25))
    cam_tgt = Vector((0.0, 0.0, floor_z + 0.96))
    cam_obj.location = cam_loc
    cam_obj.rotation_euler = (cam_tgt - cam_loc).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam_obj

    light_data = bpy.data.lights.new("CmpKey", type="SUN")
    light_data.energy = 3.2
    light_obj = bpy.data.objects.new("CmpKey", light_data)
    light_obj.rotation_euler = (math.radians(48), math.radians(15), math.radians(-28))
    temp_col.objects.link(light_obj)

    fill_data = bpy.data.lights.new("CmpFill", type="AREA")
    fill_data.energy = 120.0
    fill_data.size = 3.0
    fill_obj = bpy.data.objects.new("CmpFill", fill_data)
    fill_obj.location = (-2.2, -2.5, floor_z + 2.0)
    fill_obj.rotation_euler = (cam_tgt - fill_obj.location).to_track_quat("-Z", "Y").to_euler()
    temp_col.objects.link(fill_obj)

    if scene.world is None:
        scene.world = bpy.data.worlds.new("CmpWorld")
    scene.world.use_nodes = True
    bg = scene.world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs[0].default_value = (0.09, 0.11, 0.14, 1.0)
        bg.inputs[1].default_value = 0.7

    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1280
    scene.render.resolution_y = 768
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = str(out_png)
    arm_obj.show_in_front = False

    bpy.context.view_layer.update()
    bpy.ops.render.render(write_still=True)

    # Clean up temporary comparison objects & restore arm_obj location / action
    arm_obj.location = Vector((0.0, 0.0, 0.0))
    if arm_obj.animation_data and saved_action is not None:
        arm_obj.animation_data.action = saved_action
    for obj in list(temp_col.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    bpy.data.collections.remove(temp_col)


def main():
    argv = sys.argv
    cfg_path = Path(argv[argv.index("--") + 1])
    cfg = json.loads(cfg_path.read_text(encoding="utf-8"))

    t0 = time.time()
    bpy.ops.wm.open_mainfile(filepath=cfg["target_blend"])
    arm_obj = bpy.data.objects.get("DF3_Humanoid")
    if arm_obj is None:
        arm_obj = next((o for o in bpy.data.objects if o.type == "ARMATURE"), None)
    if arm_obj is None:
        raise RuntimeError("Target .blend has no Armature object")

    spec = json.loads(Path(cfg["target_spec"]).read_text(encoding="utf-8"))
    dst_model_dfo = parse_dfo(Path(cfg["target_dfo"]))
    ctx = RetargetContext(dst_model_dfo, spec)

    jobs = cfg["jobs"]
    save_blend = cfg.get("save_blend", "")
    render_dir = Path(cfg["render_dir"]) if cfg.get("render_dir") else None
    render_clips = set(cfg.get("render_clips", []))
    if render_dir:
        render_dir.mkdir(parents=True, exist_ok=True)

    total_clips = 0
    total_frames = 0
    total_tracks = 0
    errors = []

    for job in jobs:
        in_path = Path(job["in_path"])
        out_path = Path(job["out_path"])
        skel_name = job["skeleton_name"]
        try:
            src_dfo = parse_dfo(in_path)
            ret = ctx.retarget_clip(src_dfo)
            write_clip_dfo(
                out_path=out_path,
                dst_nodes=ctx.dst_nodes,
                skeleton_name=skel_name,
                clip_name=ret["clip_name"],
                clip_flags=ret["clip_flags"],
                type_mask=ret["type_mask"],
                fps=ret["fps"],
                frames=ret["frames"],
                markers=ret["markers"],
                tracks_out=ret["tracks"],
                df3c=ret["df3c"],
                source_hash=ret["source_hash"],
            )
            total_clips += 1
            total_frames += ret["frames"]
            total_tracks += len(ret["tracks"])
            if total_clips % 250 == 0:
                print(f"retarget_df3_clips: progress {total_clips}/{len(jobs)} clips ({time.time() - t0:.1f}s)", flush=True)

            stem = in_path.stem.lower()
            if save_blend:
                build_blender_action(arm_obj, ctx.dst_nodes, ctx.dst_wrot, ret)

            if render_dir and (not render_clips or stem in render_clips):
                nk = len(ret["tracks"][0]["times"]) if ret["tracks"] else 1
                sample_keys = [0] if nk <= 2 else sorted(set([0, nk // 2]))
                for ki in sample_keys:
                    png = render_dir / f"cmp_{stem}_k{ki:02d}.png"
                    render_side_by_side(arm_obj, ctx.dst_nodes, ctx.dst_wrot, src_dfo, ret, stem, ki, png)
        except Exception as exc:
            errors.append(f"{in_path.name}: {exc}")

    if save_blend:
        Path(save_blend).parent.mkdir(parents=True, exist_ok=True)
        bpy.ops.wm.save_as_mainfile(filepath=save_blend)

    dt = time.time() - t0
    summary = {
        "clips": total_clips,
        "frames": total_frames,
        "avg_tracks": round(total_tracks / max(1, total_clips), 1),
        "elapsed_sec": round(dt, 2),
        "errors": errors,
    }
    Path(cfg["summary_path"]).write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"retarget_df3_clips: {total_clips} clips, {total_frames} frames, avg_tracks={summary['avg_tracks']} in {dt:.2f}s (errors={len(errors)})")
    if errors:
        for e in errors[:20]:
            print("  ERROR:", e)
        sys.exit(1)


if __name__ == "__main__":
    main()
'''


def collect_jobs(args) -> tuple[list[dict], list[tuple[Path, Path]]]:
    """Return (clip_jobs, animevents_copies)."""
    clip_filter = None
    if args.clips:
        clip_filter = {c.strip().lower() for c in args.clips.split(",") if c.strip()}

    jobs = []
    ae_copies = []

    if args.all_humanoid:
        data_dir = Path(args.data_dir)
        # 1. Shared _humanoid library -> data/shared/model/players/df3_humanoid/df3_humanoid.clips/
        src_shared = data_dir / "shared" / "model" / "players" / "_humanoid" / "_humanoid.clips"
        dst_shared = data_dir / "shared" / "model" / "players" / "df3_humanoid" / "df3_humanoid.clips"
        for p in sorted(src_shared.glob("*.dfo")):
            if clip_filter and p.stem.lower() not in clip_filter:
                continue
            jobs.append({
                "in_path": p,
                "out_path": dst_shared / p.name,
                "skeleton_name": SKELETON_NAME,
            })
        ae_src = data_dir / "ja" / "model" / "players" / "_humanoid" / "animevents.cfg"
        if ae_src.is_file():
            ae_copies.append((ae_src, data_dir / "ja" / "model" / "players" / "df3_humanoid" / "animevents.cfg"))

        # 2. Per-map cutscene libraries _humanoid_<map> -> df3_humanoid_<map>
        ja_players = data_dir / "ja" / "model" / "players"
        for d in sorted(ja_players.glob("_humanoid_*")):
            if not d.is_dir():
                continue
            suffix = d.name[len("_humanoid_"):]
            src_clips_dir = d / f"{d.name}.clips"
            if not src_clips_dir.is_dir():
                continue
            dst_dir = ja_players / f"df3_humanoid_{suffix}"
            dst_clips_dir = dst_dir / f"df3_humanoid_{suffix}.clips"
            skel_ref = f"players/df3_humanoid_{suffix}/df3_humanoid_{suffix}"
            for p in sorted(src_clips_dir.glob("*.dfo")):
                if clip_filter and p.stem.lower() not in clip_filter:
                    continue
                jobs.append({
                    "in_path": p,
                    "out_path": dst_clips_dir / p.name,
                    "skeleton_name": skel_ref,
                })
            ae_map = d / "animevents.cfg"
            if ae_map.is_file():
                ae_copies.append((ae_map, dst_dir / "animevents.cfg"))
    else:
        in_p = Path(args.input)
        out_p = Path(args.output)
        if in_p.is_file():
            jobs.append({
                "in_path": in_p,
                "out_path": out_p,
                "skeleton_name": args.skeleton_name,
            })
        elif in_p.is_dir():
            for p in sorted(in_p.glob("*.dfo")):
                if clip_filter and p.stem.lower() not in clip_filter:
                    continue
                jobs.append({
                    "in_path": p,
                    "out_path": out_p / p.name,
                    "skeleton_name": args.skeleton_name,
                })
        else:
            raise FileNotFoundError(f"Input path does not exist: {in_p}")

    return jobs, ae_copies


def run_retarget(args) -> dict:
    blender_exe = Path(args.blender)
    if not blender_exe.is_file():
        raise FileNotFoundError(f"Blender executable not found: {blender_exe}")

    target_dir = Path(args.target_dir)
    target_blend = target_dir / "df3_humanoid.blend"
    target_dfo = target_dir / "model.dfo"
    target_spec = target_dir / "skeleton_spec.json"
    for p in (target_blend, target_dfo, target_spec):
        if not p.is_file():
            raise FileNotFoundError(f"Missing MDL-15 target rig artifact: {p}")

    jobs, ae_copies = collect_jobs(args)
    if not jobs:
        raise RuntimeError("No input .dfo clips matched")

    stage_root = Path(args.stage_dir)
    stage_root.mkdir(parents=True, exist_ok=True)
    job_dir = Path(tempfile.mkdtemp(prefix="retarget_", dir=str(stage_root)))

    try:
        worker_py = job_dir / "worker.py"
        worker_py.write_text(BLENDER_WORKER_SCRIPT, encoding="utf-8")
        summary_path = job_dir / "summary.json"

        # Resolve unique parent directories once (avoids 9000+ redundant 9p realpath calls)
        dir_win_cache: dict[Path, str | None] = {}
        made_dirs: set[Path] = set()

        def resolve_dir_win(d: Path) -> str | None:
            if d in dir_win_cache:
                return dir_win_cache[d]
            rd = d.resolve()
            s = str(rd)
            if len(s) >= 7 and s.startswith("/mnt/") and s[6] == "/":
                res_win = f"{s[5].upper()}:\\{s[7:].replace('/', chr(92))}"
            else:
                res_win = None
            dir_win_cache[d] = res_win
            return res_win

        # Stage any non-/mnt/<drive>/ paths (e.g., ext4 temp paths in tests)
        staged_outputs = []
        win_jobs = []
        for idx, j in enumerate(jobs):
            in_p: Path = j["in_path"]
            out_p: Path = j["out_path"]
            in_dir_win = resolve_dir_win(in_p.parent)
            if in_dir_win is None:
                st_in = job_dir / "in" / f"{idx:05d}_{in_p.name}"
                st_in.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(in_p, st_in)
                in_win = wsl_to_win(st_in)
            else:
                in_win = in_dir_win + "\\" + in_p.name

            out_dir_win = resolve_dir_win(out_p.parent)
            if out_dir_win is None:
                st_out = job_dir / "out" / f"{idx:05d}_{out_p.name}"
                st_out.parent.mkdir(parents=True, exist_ok=True)
                staged_outputs.append((st_out, out_p))
                out_win = wsl_to_win(st_out)
            else:
                if out_p.parent not in made_dirs:
                    out_p.parent.mkdir(parents=True, exist_ok=True)
                    made_dirs.add(out_p.parent)
                out_win = out_dir_win + "\\" + out_p.name

            win_jobs.append({
                "in_path": in_win,
                "out_path": out_win,
                "skeleton_name": j["skeleton_name"],
            })

        save_blend_stage = None
        save_blend_win = ""
        if args.save_blend:
            sb = Path(args.save_blend)
            if is_win_accessible(sb.parent):
                sb.parent.mkdir(parents=True, exist_ok=True)
                save_blend_win = wsl_to_win(sb)
            else:
                save_blend_stage = job_dir / "retargeted.blend"
                save_blend_win = wsl_to_win(save_blend_stage)

        render_dir_stage = None
        render_dir_win = ""
        if args.render_dir:
            rd = Path(args.render_dir)
            if is_win_accessible(rd):
                rd.mkdir(parents=True, exist_ok=True)
                render_dir_win = wsl_to_win(rd)
            else:
                render_dir_stage = job_dir / "renders"
                render_dir_stage.mkdir(parents=True, exist_ok=True)
                render_dir_win = wsl_to_win(render_dir_stage)

        cfg = {
            "target_blend": wsl_to_win(target_blend),
            "target_dfo": wsl_to_win(target_dfo),
            "target_spec": wsl_to_win(target_spec),
            "jobs": win_jobs,
            "save_blend": save_blend_win,
            "render_dir": render_dir_win,
            "render_clips": [c.strip().lower() for c in args.render_clips.split(",") if c.strip()] if args.render_clips else [],
            "summary_path": wsl_to_win(summary_path),
        }
        cfg_path = job_dir / "config.json"
        cfg_path.write_text(json.dumps(cfg), encoding="utf-8")

        cmd = [
            str(blender_exe),
            "--background",
            "--factory-startup",
            "--python-exit-code", "1",
            "--python", wsl_to_win(worker_py),
            "--", wsl_to_win(cfg_path),
        ]
        res = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True)
        for line in res.stdout.splitlines():
            if "retarget_df3_clips:" in line or "ERROR:" in line:
                print(line)
        if res.returncode != 0 or not summary_path.is_file():
            sys.stderr.write(res.stdout[-3000:] + "\n" + res.stderr[-3000:] + "\n")
            raise RuntimeError(f"Blender retargeter failed (rc={res.returncode})")

        for st_out, final_out in staged_outputs:
            final_out.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(st_out, final_out)
        if save_blend_stage and save_blend_stage.is_file():
            Path(args.save_blend).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(save_blend_stage, Path(args.save_blend))
        if render_dir_stage and render_dir_stage.is_dir():
            rd = Path(args.render_dir)
            rd.mkdir(parents=True, exist_ok=True)
            for png in sorted(render_dir_stage.glob("*.png")):
                shutil.copy2(png, rd / png.name)

        for src_ae, dst_ae in ae_copies:
            dst_ae.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src_ae, dst_ae)

        return json.loads(summary_path.read_text(encoding="utf-8"))
    finally:
        shutil.rmtree(job_dir, ignore_errors=True)


def add_arguments(ap: argparse.ArgumentParser):
    ap.add_argument("--in", dest="input", default="", help="Source legacy .dfo clip or .clips directory")
    ap.add_argument("--out", dest="output", default="", help="Destination .dfo clip or .clips directory")
    ap.add_argument("--all-humanoid", action="store_true", help="Batch retarget shared _humanoid + all 25 per-map _humanoid_* libraries")
    ap.add_argument("--data-dir", default=DEFAULT_DATA_DIR, help="DF3 data/ directory (used with --all-humanoid)")
    ap.add_argument("--target-dir", default=DEFAULT_TARGET_DIR, help="Directory holding df3_humanoid.{blend,dfo,json}")
    ap.add_argument("--skeleton-name", default=SKELETON_NAME, help="SKEL name stored in output clips")
    ap.add_argument("--clips", default="", help="Optional comma-separated clip stems to process (e.g. both_stand1,both_run1)")
    ap.add_argument("--save-blend", default="", help="Optional .blend output with native bpy.data.actions baked onto DF3_Humanoid")
    ap.add_argument("--render-dir", default="", help="Optional directory for side-by-side Blender comparison PNGs")
    ap.add_argument("--render-clips", default="", help="Optional comma-separated clip stems to render (default: all processed)")
    ap.add_argument("--blender", default=DEFAULT_BLENDER)
    ap.add_argument("--stage-dir", default=DEFAULT_STAGE_ROOT)


def main():
    ap = argparse.ArgumentParser(description="DF3 headless Blender 5.2 batch clip retargeter (MDL-16)")
    add_arguments(ap)
    args = ap.parse_args()
    if not args.all_humanoid and (not args.input or not args.output):
        ap.error("Provide --in and --out, or pass --all-humanoid")
    run_retarget(args)


if __name__ == "__main__":
    main()
