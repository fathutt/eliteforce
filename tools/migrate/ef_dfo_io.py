#!/usr/bin/env python3
"""Binary .dfo 2.0 (+ DF3 chunks) reader/writer and glTF roundtrip helpers for ART-02.

Strictly conforms to src/asset/dfo.cpp and src/asset/dfo_df3.cpp so every
exported .dfo validates cleanly in df3convert dfo-inspect and dfo_model_def_test.
"""

from __future__ import annotations

import json
import math
import struct
from pathlib import Path
from typing import Any

DFO_MAGIC = b"DFO\x00"
DFO_MAJOR = 2
DFO_MINOR = 0
DF3_PROFILE = b"DF3"
DF3_PROFILE_REV = 1

GLB_MAGIC = 0x46546C67
GLB_CHUNK_JSON = 0x4E4F534A
GLB_CHUNK_BIN = 0x004E4942
METRES_PER_UNIT = 0.0254
INV_MPU = 1.0 / METRES_PER_UNIT

KNOWN_DF3_CHUNKS = {
    b"INFO", b"MATS", b"NODE", b"GEOS", b"FRAM", b"PNTS", b"CLIP",
    b"SKIN", b"TANG", b"SUBT", b"SKEL", b"DF3C", b"VARS", b"MRPH",
}


class _Reader:
    def __init__(self, data: bytes):
        self.data = data
        self.at = 0

    def u8(self) -> int:
        v = self.data[self.at]
        self.at += 1
        return v

    def u16(self) -> int:
        v = struct.unpack_from("<H", self.data, self.at)[0]
        self.at += 2
        return v

    def u32(self) -> int:
        v = struct.unpack_from("<I", self.data, self.at)[0]
        self.at += 4
        return v

    def i32(self) -> int:
        v = struct.unpack_from("<i", self.data, self.at)[0]
        self.at += 4
        return v

    def u64(self) -> int:
        v = struct.unpack_from("<Q", self.data, self.at)[0]
        self.at += 8
        return v

    def f32(self) -> float:
        v = struct.unpack_from("<f", self.data, self.at)[0]
        self.at += 4
        return v

    def f32_arr(self, count: int) -> list[float]:
        if count <= 0:
            return []
        vals = list(struct.unpack_from(f"<{count}f", self.data, self.at))
        self.at += count * 4
        return vals

    def u32_arr(self, count: int) -> list[int]:
        if count <= 0:
            return []
        vals = list(struct.unpack_from(f"<{count}I", self.data, self.at))
        self.at += count * 4
        return vals

    def u16_arr(self, count: int) -> list[int]:
        if count <= 0:
            return []
        vals = list(struct.unpack_from(f"<{count}H", self.data, self.at))
        self.at += count * 2
        return vals

    def pad(self):
        rem = self.at & 3
        if rem:
            self.at += 4 - rem

    def s(self) -> str:
        n = self.u16()
        raw = self.data[self.at : self.at + n]
        self.at += n
        self.pad()
        return raw.decode("utf-8", errors="replace")


class _Writer:
    def __init__(self):
        self.buf = bytearray()

    def u8(self, v: int):
        self.buf.append(v & 0xFF)

    def u16(self, v: int):
        self.buf += struct.pack("<H", v & 0xFFFF)

    def u32(self, v: int):
        self.buf += struct.pack("<I", v & 0xFFFFFFFF)

    def i32(self, v: int):
        self.buf += struct.pack("<i", v)

    def u64(self, v: int):
        self.buf += struct.pack("<Q", v & 0xFFFFFFFFFFFFFFFF)

    def f32(self, v: float):
        self.buf += struct.pack("<f", float(v))

    def f32_arr(self, arr: list[float]):
        if arr:
            self.buf += struct.pack(f"<{len(arr)}f", *arr)

    def u32_arr(self, arr: list[int]):
        if arr:
            self.buf += struct.pack(f"<{len(arr)}I", *arr)

    def u16_arr(self, arr: list[int]):
        if arr:
            self.buf += struct.pack(f"<{len(arr)}H", *arr)

    def pad(self):
        while len(self.buf) & 3:
            self.buf.append(0)

    def s(self, text: str):
        raw = text.encode("utf-8")
        self.u16(len(raw))
        self.buf += raw
        self.pad()


def read_dfo(path: Path) -> dict[str, Any]:
    raw = path.read_bytes()
    if len(raw) < 16 or raw[:4] != DFO_MAGIC:
        raise ValueError(f"{path}: invalid DFO magic")
    maj, minr, nchunks = struct.unpack_from("<HHI", raw, 4)
    profile = raw[12:15]
    prof_rev = raw[15]
    if maj != DFO_MAJOR:
        raise ValueError(f"{path}: unsupported DFO major {maj}")

    chunks: dict[bytes, bytes] = {}
    unknown: list[tuple[bytes, bytes]] = []
    for i in range(nchunks):
        cid, off, ln = struct.unpack_from("<4sII", raw, 16 + i * 12)
        payload = raw[off : off + ln]
        if cid in KNOWN_DF3_CHUNKS:
            chunks[cid] = payload
        else:
            unknown.append((cid, payload))

    out: dict[str, Any] = {
        "minor": minr,
        "profile": profile.decode("ascii", errors="replace"),
        "profile_rev": prof_rev,
        "unknown": unknown,
        "raw_chunks": {},
    }

    # INFO
    if b"INFO" in chunks:
        r = _Reader(chunks[b"INFO"])
        out["mpu"] = r.f32()
        out["up_axis"] = r.u8()
        out["fwd_axis"] = r.u8()
        out["right_axis"] = r.u8()
        r.u8()
        out["compiler_version"] = r.u32()
        out["source_hash"] = r.u64()
        out["radius"] = r.f32()
        out["insert_offset"] = r.f32_arr(3)
        out["bounds_min"] = r.f32_arr(3)
        out["bounds_max"] = r.f32_arr(3)
    else:
        raise ValueError(f"{path}: missing INFO chunk")

    # MATS
    mats: list[str] = []
    if b"MATS" in chunks:
        r = _Reader(chunks[b"MATS"])
        mc = r.u32()
        for _ in range(mc):
            mats.append(r.s())
    out["materials"] = mats

    # NODE
    nodes: list[dict[str, Any]] = []
    if b"NODE" in chunks:
        r = _Reader(chunks[b"NODE"])
        nc = r.u32()
        for _ in range(nc):
            nodes.append({
                "name": r.s(),
                "parent": r.i32(),
                "type": r.u32(),
                "flags": r.u32(),
                "t": r.f32_arr(3),
                "q": r.f32_arr(4),
                "bFrame": False,
            })
    if b"FRAM" in chunks:
        r = _Reader(chunks[b"FRAM"])
        fc = r.u32()
        for i in range(fc):
            has = r.u32()
            if has and i < len(nodes):
                nodes[i]["bFrame"] = True
                nodes[i]["ft"] = r.f32_arr(3)
                nodes[i]["fq"] = r.f32_arr(4)
                nodes[i]["pivot"] = r.f32_arr(3)
    out["nodes"] = nodes

    # GEOS
    geosets: list[list[dict[str, Any]]] = []
    if b"GEOS" in chunks:
        r = _Reader(chunks[b"GEOS"])
        ng = r.u32()
        for _ in range(ng):
            nm = r.u32()
            gs = []
            for _ in range(nm):
                mname = r.s()
                mnode = r.i32()
                gmode = r.i32()
                lmode = r.i32()
                tmode = r.i32()
                mrad = r.f32()
                nv = r.u32()
                ns = r.u32()
                attrs = r.u32()
                b_int = (attrs & 1) != 0
                pos = r.f32_arr(nv * 3)
                norm = r.f32_arr(nv * 3)
                uvs = r.f32_arr(nv * 2)
                intensity = r.f32_arr(nv) if b_int else []
                surfs = []
                for _ in range(ns):
                    smat = r.i32()
                    fflags = r.u32()
                    sgm = r.i32()
                    slm = r.i32()
                    stm = r.i32()
                    extral = r.f32()
                    nt = r.u32()
                    idx = r.u32_arr(nt * 3)
                    surfs.append({
                        "material": smat,
                        "face_flags": fflags,
                        "geometry_mode": sgm,
                        "lighting_mode": slm,
                        "texture_mode": stm,
                        "extra_light": extral,
                        "indices": idx,
                    })
                gs.append({
                    "name": mname,
                    "node": mnode,
                    "geometry_mode": gmode,
                    "lighting_mode": lmode,
                    "texture_mode": tmode,
                    "radius": mrad,
                    "b_intensity": b_int,
                    "positions": pos,
                    "normals": norm,
                    "uvs": uvs,
                    "intensity": intensity,
                    "surfaces": surfs,
                })
            geosets.append(gs)
    out["geosets"] = geosets

    # PNTS
    points: list[dict[str, Any]] = []
    if b"PNTS" in chunks:
        r = _Reader(chunks[b"PNTS"])
        np_ = r.u32()
        for _ in range(np_):
            points.append({
                "name": r.s(),
                "node": r.i32(),
                "t": r.f32_arr(3),
                "q": r.f32_arr(4),
            })
    out["points"] = points

    # SKIN
    skin = None
    if b"SKIN" in chunks:
        r = _Reader(chunks[b"SKIN"])
        ver = r.u32()
        if ver != 1:
            raise ValueError(f"{path}: unsupported SKIN version {ver}")
        ibm_count = r.u32()
        ibms = r.f32_arr(ibm_count * 16)
        s_ng = r.u32()
        s_geos = []
        for _ in range(s_ng):
            s_nm = r.u32()
            s_gs = []
            for _ in range(s_nm):
                wc = r.u32()
                if wc == 0:
                    s_gs.append({"weight_count": 0, "joints": [], "weights": []})
                else:
                    nv = r.u32()
                    joints = r.u16_arr(nv * wc)
                    r.pad()
                    weights = r.f32_arr(nv * wc)
                    s_gs.append({"weight_count": wc, "joints": joints, "weights": weights})
            s_geos.append(s_gs)
        skin = {"ibms": ibms, "geosets": s_geos}
    out["skin"] = skin

    # TANG
    tangents = None
    if b"TANG" in chunks:
        r = _Reader(chunks[b"TANG"])
        ver = r.u32()
        if ver == 1:
            t_ng = r.u32()
            t_geos = []
            for _ in range(t_ng):
                t_nm = r.u32()
                t_gs = []
                for _ in range(t_nm):
                    nv = r.u32()
                    t_gs.append(r.f32_arr(nv * 4))
                t_geos.append(t_gs)
            tangents = t_geos
    out["tangents"] = tangents

    # Preserve verbatim binary chunks for SUBT, SKEL, VARS, MRPH, CLIP, DF3C
    for cid in (b"SUBT", b"SKEL", b"VARS", b"MRPH", b"CLIP", b"DF3C"):
        if cid in chunks:
            out["raw_chunks"][cid] = chunks[cid]

    return out


def _quat_rotate(q: list[float], v: tuple[float, float, float]) -> tuple[float, float, float]:
    x, y, z, w = q
    vx, vy, vz = v
    tx = 2.0 * (y * vz - z * vy)
    ty = 2.0 * (z * vx - x * vz)
    tz = 2.0 * (x * vy - y * vx)
    return (
        vx + w * tx + (y * tz - z * ty),
        vy + w * ty + (z * tx - x * tz),
        vz + w * tz + (x * ty - y * tx),
    )


def compute_dfo_bounds(dfo: dict[str, Any]) -> tuple[list[float], list[float], float]:
    nodes = dfo["nodes"]
    bmin = [float("inf")] * 3
    bmax = [float("-inf")] * 3
    any_v = False
    max_r2 = 0.0

    for gs in dfo["geosets"]:
        for me in gs:
            pos = me["positions"]
            nv = len(pos) // 3
            m_node = me["node"]
            m_max_r2 = 0.0
            for i in range(nv):
                px, py, pz = pos[i * 3], pos[i * 3 + 1], pos[i * 3 + 2]
                m_max_r2 = max(m_max_r2, px * px + py * py + pz * pz)
                vx, vy, vz = px, py, pz
                cur = m_node
                steps = 0
                while cur >= 0 and steps <= len(nodes):
                    nd = nodes[cur]
                    rx, ry, rz = _quat_rotate(nd["q"], (vx, vy, vz))
                    vx = rx + nd["t"][0]
                    vy = ry + nd["t"][1]
                    vz = rz + nd["t"][2]
                    cur = nd["parent"]
                    steps += 1
                any_v = True
                bmin[0] = min(bmin[0], vx)
                bmin[1] = min(bmin[1], vy)
                bmin[2] = min(bmin[2], vz)
                bmax[0] = max(bmax[0], vx)
                bmax[1] = max(bmax[1], vy)
                bmax[2] = max(bmax[2], vz)
                max_r2 = max(max_r2, vx * vx + vy * vy + vz * vz)
            me["radius"] = math.sqrt(m_max_r2)

    if not any_v:
        return [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], 0.0
    return bmin, bmax, math.sqrt(max_r2)


def compute_mesh_tangents(me: dict[str, Any]) -> list[float]:
    """Compute MikkTSpace-compatible per-vertex tangents (tx, ty, tz, sign) in DF3 space.

    Matches mikktspace.h: bitangent = fSign * cross(N, T).
    """
    pos = me["positions"]
    norm = me["normals"]
    uvs = me["uvs"]
    nv = len(pos) // 3
    if nv == 0:
        return []

    acc_t = [0.0] * (nv * 3)
    acc_b = [0.0] * (nv * 3)

    for surf in me["surfaces"]:
        idx = surf["indices"]
        for t in range(0, len(idx), 3):
            i0, i1, i2 = idx[t], idx[t + 1], idx[t + 2]
            p0x, p0y, p0z = pos[i0 * 3], pos[i0 * 3 + 1], pos[i0 * 3 + 2]
            p1x, p1y, p1z = pos[i1 * 3], pos[i1 * 3 + 1], pos[i1 * 3 + 2]
            p2x, p2y, p2z = pos[i2 * 3], pos[i2 * 3 + 1], pos[i2 * 3 + 2]

            u0, v0 = uvs[i0 * 2], uvs[i0 * 2 + 1]
            u1, v1 = uvs[i1 * 2], uvs[i1 * 2 + 1]
            u2, v2 = uvs[i2 * 2], uvs[i2 * 2 + 1]

            e1x, e1y, e1z = p1x - p0x, p1y - p0y, p1z - p0z
            e2x, e2y, e2z = p2x - p0x, p2y - p0y, p2z - p0z
            du1, dv1 = u1 - u0, v1 - v0
            du2, dv2 = u2 - u0, v2 - v0

            det = du1 * dv2 - du2 * dv1
            if abs(det) < 1e-12:
                continue
            inv = 1.0 / det
            tx = (e1x * dv2 - e2x * dv1) * inv
            ty = (e1y * dv2 - e2y * dv1) * inv
            tz = (e1z * dv2 - e2z * dv1) * inv
            bx = (e2x * du1 - e1x * du2) * inv
            by = (e2y * du1 - e1y * du2) * inv
            bz = (e2z * du1 - e1z * du2) * inv

            for vi in (i0, i1, i2):
                acc_t[vi * 3 + 0] += tx
                acc_t[vi * 3 + 1] += ty
                acc_t[vi * 3 + 2] += tz
                acc_b[vi * 3 + 0] += bx
                acc_b[vi * 3 + 1] += by
                acc_b[vi * 3 + 2] += bz

    out = [0.0] * (nv * 4)
    for v in range(nv):
        nx, ny, nz = norm[v * 3], norm[v * 3 + 1], norm[v * 3 + 2]
        nlen = math.sqrt(nx * nx + ny * ny + nz * nz)
        if nlen > 1e-8:
            nx, ny, nz = nx / nlen, ny / nlen, nz / nlen
        else:
            nx, ny, nz = 0.0, 0.0, 1.0

        tx, ty, tz = acc_t[v * 3], acc_t[v * 3 + 1], acc_t[v * 3 + 2]
        dot_nt = nx * tx + ny * ty + nz * tz
        tx -= nx * dot_nt
        ty -= ny * dot_nt
        tz -= nz * dot_nt
        tlen = math.sqrt(tx * tx + ty * ty + tz * tz)
        if tlen > 1e-8:
            tx, ty, tz = tx / tlen, ty / tlen, tz / tlen
            # cross(N, T)
            cx = ny * tz - nz * ty
            cy = nz * tx - nx * tz
            cz = nx * ty - ny * tx
            bx, by, bz = acc_b[v * 3], acc_b[v * 3 + 1], acc_b[v * 3 + 2]
            sign = -1.0 if (cx * bx + cy * by + cz * bz) < 0.0 else 1.0
        else:
            # Orthonormal fallback tangent perpendicular to N
            if abs(nx) < 0.9:
                ax, ay, az = 1.0, 0.0, 0.0
            else:
                ax, ay, az = 0.0, 1.0, 0.0
            tx = ay * nz - az * ny
            ty = az * nx - ax * nz
            tz = ax * ny - ay * nx
            tlen = math.sqrt(tx * tx + ty * ty + tz * tz)
            if tlen > 1e-8:
                tx, ty, tz = tx / tlen, ty / tlen, tz / tlen
            else:
                tx, ty, tz = 1.0, 0.0, 0.0
            sign = 1.0

        out[v * 4 + 0] = tx
        out[v * 4 + 1] = ty
        out[v * 4 + 2] = tz
        out[v * 4 + 3] = sign
    return out


def write_dfo(path: Path, dfo: dict[str, Any]):
    bmin, bmax, rad = compute_dfo_bounds(dfo)
    if dfo.get("radius", 0.0) <= 0.0 or rad > 0.0:
        dfo["radius"] = rad

    chunks: list[tuple[bytes, bytes]] = []

    # INFO
    w = _Writer()
    w.f32(dfo.get("mpu", METRES_PER_UNIT))
    w.u8(dfo.get("up_axis", 2))
    w.u8(dfo.get("fwd_axis", 0))
    w.u8(dfo.get("right_axis", 1))
    w.u8(0)
    w.u32(dfo.get("compiler_version", 1))
    w.u64(dfo.get("source_hash", 0))
    w.f32(dfo.get("radius", rad))
    w.f32_arr(dfo.get("insert_offset", [0.0, 0.0, 0.0]))
    w.f32_arr(bmin)
    w.f32_arr(bmax)
    chunks.append((b"INFO", bytes(w.buf)))

    # MATS
    w = _Writer()
    mats = dfo["materials"]
    w.u32(len(mats))
    for m in mats:
        w.s(m)
    chunks.append((b"MATS", bytes(w.buf)))

    # NODE
    w = _Writer()
    nodes = dfo["nodes"]
    w.u32(len(nodes))
    for nd in nodes:
        w.s(nd["name"])
        w.i32(nd["parent"])
        w.u32(nd["type"])
        w.u32(nd["flags"])
        w.f32_arr(nd["t"])
        w.f32_arr(nd["q"])
    chunks.append((b"NODE", bytes(w.buf)))

    # GEOS
    w = _Writer()
    geosets = dfo["geosets"]
    w.u32(len(geosets))
    for gs in geosets:
        w.u32(len(gs))
        for me in gs:
            w.s(me["name"])
            w.i32(me["node"])
            w.i32(me["geometry_mode"])
            w.i32(me["lighting_mode"])
            w.i32(me["texture_mode"])
            w.f32(me["radius"])
            nv = len(me["positions"]) // 3
            w.u32(nv)
            w.u32(len(me["surfaces"]))
            w.u32(1 if me.get("b_intensity") else 0)
            w.f32_arr(me["positions"])
            w.f32_arr(me["normals"])
            w.f32_arr(me["uvs"])
            if me.get("b_intensity"):
                w.f32_arr(me["intensity"])
            for s in me["surfaces"]:
                w.i32(s["material"])
                w.u32(s["face_flags"])
                w.i32(s["geometry_mode"])
                w.i32(s["lighting_mode"])
                w.i32(s["texture_mode"])
                w.f32(s["extra_light"])
                w.u32(len(s["indices"]) // 3)
                w.u32_arr(s["indices"])
    chunks.append((b"GEOS", bytes(w.buf)))

    # FRAM
    if any(nd.get("bFrame") for nd in nodes):
        w = _Writer()
        w.u32(len(nodes))
        for nd in nodes:
            if nd.get("bFrame"):
                w.u32(1)
                w.f32_arr(nd["ft"])
                w.f32_arr(nd["fq"])
                w.f32_arr(nd["pivot"])
            else:
                w.u32(0)
        chunks.append((b"FRAM", bytes(w.buf)))

    # PNTS
    points = dfo.get("points", [])
    if points:
        w = _Writer()
        w.u32(len(points))
        for pt in points:
            w.s(pt["name"])
            w.i32(pt["node"])
            w.f32_arr(pt["t"])
            w.f32_arr(pt["q"])
        chunks.append((b"PNTS", bytes(w.buf)))

    # SKIN
    skin = dfo.get("skin")
    if skin is not None:
        w = _Writer()
        w.u32(1)
        ibms = skin["ibms"]
        w.u32(len(ibms) // 16)
        w.f32_arr(ibms)
        w.u32(len(skin["geosets"]))
        for s_gs in skin["geosets"]:
            w.u32(len(s_gs))
            for ms in s_gs:
                wc = ms["weight_count"]
                w.u32(wc)
                if wc > 0:
                    nv = len(ms["joints"]) // wc
                    w.u32(nv)
                    w.u16_arr(ms["joints"])
                    w.pad()
                    w.f32_arr(ms["weights"])
        chunks.append((b"SKIN", bytes(w.buf)))

    # TANG
    tang = dfo.get("tangents")
    if tang is not None:
        w = _Writer()
        w.u32(1)
        w.u32(len(tang))
        for t_gs in tang:
            w.u32(len(t_gs))
            for t_arr in t_gs:
                w.u32(len(t_arr) // 4)
                w.f32_arr(t_arr)
        chunks.append((b"TANG", bytes(w.buf)))

    # Raw preserved DF3 chunks (SUBT, SKEL, VARS, MRPH, CLIP, DF3C)
    for cid in (b"SUBT", b"SKEL", b"DF3C", b"VARS", b"MRPH", b"CLIP"):
        if cid in dfo.get("raw_chunks", {}):
            chunks.append((cid, dfo["raw_chunks"][cid]))

    for cid, payload in dfo.get("unknown", []):
        chunks.append((cid, payload))

    out = _Writer()
    out.buf += DFO_MAGIC
    out.u16(DFO_MAJOR)
    out.u16(dfo.get("minor", DFO_MINOR))
    out.u32(len(chunks))
    out.buf += DF3_PROFILE
    out.u8(DF3_PROFILE_REV)
    at = 16 + 12 * len(chunks)
    for cid, payload in chunks:
        out.buf += cid
        out.u32(at)
        out.u32(len(payload))
        at += (len(payload) + 3) & ~3
    for _, payload in chunks:
        out.buf += payload
        out.pad()

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(out.buf))


def dfo_to_glb(dfo: dict[str, Any], out_glb: Path):
    """Export DFO geoset 0 meshes to glTF 2.0 GLB (metres, CCW, +Y up) for Blender 5.2."""
    mats_in = dfo["materials"]
    gltf_mats = [{"name": m if m else f"mat_{i}"} for i, m in enumerate(mats_in)]
    if not gltf_mats:
        gltf_mats.append({"name": "default"})

    blob = bytearray()
    bvs = []
    accs = []
    meshes = []
    nodes = []

    gs0 = dfo["geosets"][0] if dfo["geosets"] else []
    for m_idx, me in enumerate(gs0):
        pos = me["positions"]
        norm = me["normals"]
        uvs = me["uvs"]
        nv = len(pos) // 3
        if nv == 0:
            continue

        # Convert DF3 (x,y,z) units -> glTF (y*mpu, z*mpu, x*mpu) metres
        g_pos = []
        g_norm = []
        pmin = [float("inf")] * 3
        pmax = [float("-inf")] * 3
        for v in range(nv):
            gx = pos[v * 3 + 1] * METRES_PER_UNIT
            gy = pos[v * 3 + 2] * METRES_PER_UNIT
            gz = pos[v * 3 + 0] * METRES_PER_UNIT
            g_pos.extend((gx, gy, gz))
            pmin[0] = min(pmin[0], gx)
            pmin[1] = min(pmin[1], gy)
            pmin[2] = min(pmin[2], gz)
            pmax[0] = max(pmax[0], gx)
            pmax[1] = max(pmax[1], gy)
            pmax[2] = max(pmax[2], gz)

            nx, ny, nz = norm[v * 3 + 1], norm[v * 3 + 2], norm[v * 3 + 0]
            nl = math.sqrt(nx * nx + ny * ny + nz * nz)
            if nl > 1e-8:
                nx, ny, nz = nx / nl, ny / nl, nz / nl
            else:
                nx, ny, nz = 0.0, 1.0, 0.0
            g_norm.extend((nx, ny, nz))

        def push_f32(arr: list[float], acc_type: str, with_minmax: bool = False) -> int:
            while len(blob) & 3:
                blob.append(0)
            off = len(blob)
            blob.extend(struct.pack(f"<{len(arr)}f", *arr))
            bv_i = len(bvs)
            bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(arr) * 4})
            acc_i = len(accs)
            acc = {
                "bufferView": bv_i,
                "componentType": 5126,
                "count": nv,
                "type": acc_type,
            }
            if with_minmax:
                acc["min"] = pmin
                acc["max"] = pmax
            accs.append(acc)
            return acc_i

        acc_pos = push_f32(g_pos, "VEC3", with_minmax=True)
        acc_nrm = push_f32(g_norm, "VEC3")
        acc_uv = push_f32(uvs, "VEC2")

        prims = []
        for s_idx, s in enumerate(me["surfaces"]):
            idx = s["indices"]
            if not idx:
                continue
            # Flip CW (i0,i1,i2) -> CCW (i0,i2,i1)
            ccw = []
            for t in range(0, len(idx), 3):
                ccw.extend((idx[t], idx[t + 2], idx[t + 1]))
            while len(blob) & 3:
                blob.append(0)
            off = len(blob)
            blob.extend(struct.pack(f"<{len(ccw)}I", *ccw))
            bv_i = len(bvs)
            bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(ccw) * 4})
            acc_i = len(accs)
            accs.append({
                "bufferView": bv_i,
                "componentType": 5125,
                "count": len(ccw),
                "type": "SCALAR",
            })
            mat_i = s["material"] if 0 <= s["material"] < len(gltf_mats) else 0
            prims.append({
                "attributes": {
                    "POSITION": acc_pos,
                    "NORMAL": acc_nrm,
                    "TEXCOORD_0": acc_uv,
                },
                "indices": acc_i,
                "material": mat_i,
            })

        if not prims:
            continue
        mesh_idx = len(meshes)
        meshes.append({
            "name": me["name"] or f"mesh_{m_idx}",
            "primitives": prims,
        })
        nodes.append({
            "name": f"m{m_idx:03d}_{me['name']}",
            "mesh": mesh_idx,
            "extras": {"df3_mesh_slot": m_idx},
        })

    gltf = {
        "asset": {"version": "2.0", "generator": "ef_dfo_io"},
        "scene": 0,
        "scenes": [{"nodes": list(range(len(nodes)))}],
        "nodes": nodes,
        "meshes": meshes,
        "materials": gltf_mats,
        "accessors": accs,
        "bufferViews": bvs,
        "buffers": [{"byteLength": len(blob)}],
    }

    js = json.dumps(gltf, separators=(",", ":"), ensure_ascii=True).encode("utf-8")
    while len(js) & 3:
        js += b" "
    while len(blob) & 3:
        blob.append(0)
    total = 12 + 8 + len(js) + (8 + len(blob) if blob else 0)
    out = bytearray()
    out += struct.pack("<III", GLB_MAGIC, 2, total)
    out += struct.pack("<II", len(js), GLB_CHUNK_JSON)
    out += js
    if blob:
        out += struct.pack("<II", len(blob), GLB_CHUNK_BIN)
        out += blob
    out_glb.parent.mkdir(parents=True, exist_ok=True)
    out_glb.write_bytes(bytes(out))


def _read_glb(path: Path) -> tuple[dict, bytes]:
    raw = path.read_bytes()
    magic, version, total = struct.unpack_from("<III", raw, 0)
    if magic != GLB_MAGIC or version != 2:
        raise ValueError(f"{path}: invalid GLB")
    off = 12
    gltf = None
    blob = b""
    while off + 8 <= min(total, len(raw)):
        clen, ctype = struct.unpack_from("<II", raw, off)
        off += 8
        chunk = raw[off : off + clen]
        off += clen
        if ctype == GLB_CHUNK_JSON and gltf is None:
            gltf = json.loads(chunk.decode("utf-8"))
        elif ctype == GLB_CHUNK_BIN and not blob:
            blob = chunk
    if gltf is None:
        raise ValueError(f"{path}: missing JSON")
    return gltf, blob


def _read_accessor(gltf: dict, blob: bytes, acc_idx: int) -> list[Any]:
    acc = gltf["accessors"][acc_idx]
    bv = gltf["bufferViews"][acc["bufferView"]]
    base = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    stride = bv.get("byteStride", 0)
    count = acc["count"]
    ctype = acc["componentType"]
    atype = acc["type"]
    comps = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[atype]
    fmt_map = {5126: ("f", 4), 5125: ("I", 4), 5123: ("H", 2), 5121: ("B", 1)}
    fc, sz = fmt_map[ctype]
    elem_sz = comps * sz
    step = stride if stride >= elem_sz else elem_sz
    vals = []
    for i in range(count):
        off = base + i * step
        tup = struct.unpack_from(f"<{comps}{fc}", blob, off)
        vals.append(tup[0] if comps == 1 else tup)
    return vals


def apply_glb_to_dfo(dfo: dict[str, Any], glb_path: Path, preserve_skin: bool = True):
    """Update DFO geoset 0 from Blender-exported GLB, transferring SKIN weights if needed."""
    gltf, blob = _read_glb(glb_path)
    gs0 = dfo["geosets"][0]
    skin = dfo.get("skin")
    skin_gs0 = skin["geosets"][0] if (skin and skin.get("geosets")) else None

    # Build lookup from df3_mesh_slot -> glTF mesh
    slot_to_mesh: dict[int, dict] = {}
    for nd in gltf.get("nodes", []):
        if "mesh" not in nd:
            continue
        ex = nd.get("extras") or {}
        slot = ex.get("df3_mesh_slot")
        if slot is None:
            # Fallback from node name prefix m000_
            nm = nd.get("name", "")
            if nm.startswith("m") and len(nm) >= 5 and nm[1:4].isdigit() and nm[4] == "_":
                slot = int(nm[1:4])
        if slot is not None:
            slot_to_mesh[int(slot)] = gltf["meshes"][nd["mesh"]]

    mats_in = dfo["materials"]
    mat_lookup = {m.lower(): i for i, m in enumerate(mats_in)}

    for m_idx, me in enumerate(gs0):
        gmesh = slot_to_mesh.get(m_idx)
        if gmesh is None:
            continue

        old_pos = me["positions"]
        old_nv = len(old_pos) // 3
        old_skin = skin_gs0[m_idx] if (skin_gs0 and m_idx < len(skin_gs0)) else None

        new_pos: list[float] = []
        new_norm: list[float] = []
        new_uv: list[float] = []
        new_surfs: list[dict[str, Any]] = []

        # Preserve original surface metadata by material index
        old_surf_by_mat = {s["material"]: s for s in me["surfaces"]}
        default_surf = me["surfaces"][0] if me["surfaces"] else {
            "material": 0, "face_flags": 0, "geometry_mode": 0,
            "lighting_mode": 0, "texture_mode": 0, "extra_light": 0.0,
        }

        g_mats = gltf.get("materials", [])
        base_v = 0
        for p_idx, prim in enumerate(gmesh.get("primitives", [])):
            attrs = prim.get("attributes", {})
            if "POSITION" not in attrs:
                continue
            p_arr = _read_accessor(gltf, blob, attrs["POSITION"])
            n_arr = _read_accessor(gltf, blob, attrs["NORMAL"]) if "NORMAL" in attrs else [(0.0, 1.0, 0.0)] * len(p_arr)
            u_arr = _read_accessor(gltf, blob, attrs["TEXCOORD_0"]) if "TEXCOORD_0" in attrs else [(0.0, 0.0)] * len(p_arr)
            idx_arr = _read_accessor(gltf, blob, prim["indices"]) if "indices" in prim else list(range(len(p_arr)))

            for gx, gy, gz in p_arr:
                new_pos.extend((gz * INV_MPU, gx * INV_MPU, gy * INV_MPU))
            for nx, ny, nz in n_arr:
                dx, dy, dz = nz, nx, ny
                nl = math.sqrt(dx * dx + dy * dy + dz * dz)
                if nl > 1e-8:
                    dx, dy, dz = dx / nl, dy / nl, dz / nl
                else:
                    dx, dy, dz = 0.0, 0.0, 1.0
                new_norm.extend((dx, dy, dz))
            for u, v in u_arr:
                new_uv.extend((u, v))

            # Flip glTF CCW -> DF3 CW
            cw_idx = []
            for t in range(0, len(idx_arr), 3):
                cw_idx.extend((base_v + idx_arr[t], base_v + idx_arr[t + 2], base_v + idx_arr[t + 1]))

            mat_i = default_surf["material"]
            if "material" in prim and 0 <= prim["material"] < len(g_mats):
                gm_name = g_mats[prim["material"]].get("name", "")
                if len(gm_name) > 4 and gm_name[-4] == "." and gm_name[-3:].isdigit():
                    gm_name = gm_name[:-4]
                if gm_name.lower() in mat_lookup:
                    mat_i = mat_lookup[gm_name.lower()]
                elif p_idx < len(me["surfaces"]):
                    mat_i = me["surfaces"][p_idx]["material"]

            tmpl = old_surf_by_mat.get(mat_i, default_surf)
            new_surfs.append({
                "material": mat_i,
                "face_flags": tmpl["face_flags"],
                "geometry_mode": tmpl["geometry_mode"],
                "lighting_mode": tmpl["lighting_mode"],
                "texture_mode": tmpl["texture_mode"],
                "extra_light": tmpl["extra_light"],
                "indices": cw_idx,
            })
            base_v += len(p_arr)

        if not new_pos or not new_surfs:
            continue

        new_nv = len(new_pos) // 3
        me["positions"] = new_pos
        me["normals"] = new_norm
        me["uvs"] = new_uv
        me["surfaces"] = new_surfs
        if me.get("b_intensity"):
            me["intensity"] = [1.0] * new_nv

        # Transfer SKIN weights by nearest original vertex when topology changed
        if preserve_skin and old_skin and old_skin["weight_count"] > 0 and old_nv > 0:
            wc = old_skin["weight_count"]
            if new_nv == old_nv:
                pass  # vertex count identical, keep exact weights unless position order changed
            old_pts = [(old_pos[i * 3], old_pos[i * 3 + 1], old_pos[i * 3 + 2]) for i in range(old_nv)]
            old_j = old_skin["joints"]
            old_w = old_skin["weights"]
            new_j = [0] * (new_nv * wc)
            new_w = [0.0] * (new_nv * wc)
            for v in range(new_nv):
                px, py, pz = new_pos[v * 3], new_pos[v * 3 + 1], new_pos[v * 3 + 2]
                best_i = 0
                best_d2 = float("inf")
                for i, (ox, oy, oz) in enumerate(old_pts):
                    dx, dy, dz = px - ox, py - oy, pz - oz
                    d2 = dx * dx + dy * dy + dz * dz
                    if d2 < best_d2:
                        best_d2 = d2
                        best_i = i
                        if d2 < 1e-8:
                            break
                for k in range(wc):
                    new_j[v * wc + k] = old_j[best_i * wc + k]
                    new_w[v * wc + k] = old_w[best_i * wc + k]
            old_skin["joints"] = new_j
            old_skin["weights"] = new_w

    # Recompute TANG v1 tangents for geoset 0 (drop stale lower-LOD tangents if geosets > 1)
    t_geos = []
    for gs in dfo["geosets"]:
        t_gs = []
        for me in gs:
            t_gs.append(compute_mesh_tangents(me))
        t_geos.append(t_gs)
    dfo["tangents"] = t_geos
