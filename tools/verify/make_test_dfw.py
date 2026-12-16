#!/usr/bin/env python3
"""Write a native DF3 test room (.dfw + .dfl) for headless CI verification.

Replaces the legacy RBSP test fixture generator (make_test_bsp.py) so every
synthetic room in tools/verify/smoke_headless.sh and smoke_reference.sh runs
through the native DF3 world pipeline (cm_dfw.cpp, tr_dfw.cpp, dfw.cpp, dfl.cpp)
with zero .bsp files.

    make_test_dfw.py <out.dfw> [--dfl <out.dfl>] [--shader NAME] [--sky NAME]
                     [--fog NAME] [--lightmap] [--lightmap-hdr] [--cloud]
                     [--gridsplit] [--gridhot]
                     [--water NAME] [--lightvolume NAME] [--canopy NAME]
                     [--fall NAME]
                     [--prop MODEL[:Y[:Z[:NAME[:HEALTH]]]] ...]
                     [--npc NAME[:Y[:Z[:SCRIPT[:FLAGS]]]] ...]
                     [--navpath Y1,Y2,..[:GOALNAME]] [--script NAME]
    make_test_dfw.py --check
"""

import math
import os
import struct
import sys

DFW_MAGIC = b"DFW\x00"
DFL_MAGIC = b"DFL\x00"
FORMAT_MAJOR = 1
FORMAT_MINOR = 0
PROFILE_TAG = b"DF3\x01"
COMPILER_VERSION = 1

ATTR_UV1 = 1 << 0
ATTR_UV2 = 1 << 1
ATTR_COLOR = 1 << 2
ATTR_TANGENT = 1 << 3

LIGHTMAP_NONE = -3
LS_NORMAL = 0
LS_NONE = 0xFF

CONTENTS_SOLID = 1
CONTENTS_WATER = 32
SURF_NODAMAGE = 0x1

HALF = 256.0
FLOOR_Z = -64.0
SLAB = 64.0

WATER_Z_NEAR = FLOOR_Z + 2.0
WATER_Z_FAR = FLOOR_Z + 64.0
WATER_HALF = 120.0
WATER_Y = 200.0

FALL_Y_BOTTOM = 110.0
FALL_LEAN = 26.0
FALL_Z0 = FLOOR_Z + 4.0
FALL_Z1 = FLOOR_Z + 62.0
FALL_HALF = 80.0

CANOPY_Z = 16.0
CANOPY_X0 = -8.0
CANOPY_X1 = 72.0
CANOPY_Y0 = 48.0
CANOPY_Y1 = 176.0

SKY_TOP = FLOOR_Z + 2.0 * HALF
SKY_WALLS = (
    (0.0, -1.0, 0.0),
    (0.0, 1.0, 0.0),
    (-1.0, 0.0, 0.0),
    (1.0, 0.0, 0.0),
)

LIGHTMAP_SIZE = 128
LIGHTMAP_GREY = 128
HDR_LIGHTMAP_SIZE = 1024
HDR_LIGHTMAP_VALUE = 1.0 / math.pi

GRID_SIZE = (64.0, 64.0, 128.0)
GRID_AMBIENT = (32, 8, 8)
GRID_DIRECT = (240, 60, 60)
GRID_LATLONG = (32, 64)
GRID_DIM_AMBIENT = (96, 96, 96)
GRID_DIM_DIRECT = (128, 128, 128)
GRID_HOT_A_AMBIENT = (100, 25, 25)
GRID_HOT_A_DIRECT = (100, 25, 25)
GRID_HOT_B_AMBIENT = (200, 50, 50)
GRID_HOT_B_DIRECT = (200, 50, 50)

PROP_Y = 160.0
PROP_Z = FLOOR_Z + 32.0

FNV_OFFSET = 14695981039346656037
FNV_PRIME = 1099511628211
MASK64 = 0xFFFFFFFFFFFFFFFF


class Writer:
    def __init__(self):
        self.buf = bytearray()

    def u8(self, v):
        self.buf.append(v & 0xFF)

    def u16(self, v):
        self.buf += struct.pack("<H", v)

    def i16(self, v):
        self.buf += struct.pack("<h", v)

    def u32(self, v):
        self.buf += struct.pack("<I", v)

    def i32(self, v):
        self.buf += struct.pack("<i", v)

    def u64(self, v):
        self.buf += struct.pack("<Q", v)

    def f32(self, v):
        self.buf += struct.pack("<f", float(v))

    def f32_array(self, vals):
        self.buf += struct.pack("<%df" % len(vals), *(float(x) for x in vals))

    def raw(self, data):
        self.buf += data

    def pad4(self):
        rem = len(self.buf) & 3
        if rem:
            self.buf += b"\x00" * (4 - rem)

    def string(self, s):
        b = s.encode("ascii")
        self.u16(len(b))
        self.raw(b)
        self.pad4()

    def bvh(self, nodes, order):
        self.u32(len(nodes))
        for mins, maxs, left, right in nodes:
            self.f32_array(mins)
            self.f32_array(maxs)
            self.i32(left)
            self.i32(right)
        self.u32(len(order))
        for idx in order:
            self.u32(idx)


def hash_bytes(h, data):
    for b in data:
        h = ((h ^ b) * FNV_PRIME) & MASK64
    return h


def hash_u32(h, v):
    return hash_bytes(h, struct.pack("<I", v & 0xFFFFFFFF))


def hash_f32(h, v):
    fv = 0.0 if v == 0.0 else float(v)
    return hash_bytes(h, struct.pack("<f", fv))


def compute_geometry_hash(materials, clusters):
    h = FNV_OFFSET
    h = hash_u32(h, len(materials))
    for name, _sf, _cf in materials:
        b = name.encode("ascii")
        h = hash_u32(h, len(b))
        h = hash_bytes(h, b)
    h = hash_u32(h, len(clusters))
    for cl in clusters:
        h = hash_u32(h, cl["model_idx"])
        h = hash_u32(h, cl["material_idx"])
        h = hash_u32(h, cl["attr_bits"])
        vcount = len(cl["positions"]) // 3
        h = hash_u32(h, vcount)
        for v in cl["positions"]:
            h = hash_f32(h, v)
        for v in cl["normals"]:
            h = hash_f32(h, v)
        for v in cl["uv0"]:
            h = hash_f32(h, v)
        if cl["attr_bits"] & ATTR_UV1:
            for v in cl["uv1"]:
                h = hash_f32(h, v)
        if cl["attr_bits"] & ATTR_UV2:
            for v in cl["uv2"]:
                h = hash_f32(h, v)
        indices = cl["indices"]
        h = hash_u32(h, len(indices))
        for idx in indices:
            h = hash_u32(h, idx)
    return h


def aabb_of_positions(positions):
    xs = positions[0::3]
    ys = positions[1::3]
    zs = positions[2::3]
    return (min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs))


def fall_normal():
    dz = FALL_Z1 - FALL_Z0
    dy = FALL_LEAN
    length = math.sqrt(dy * dy + dz * dz)
    return (0.0, -dz / length, dy / length)


def water_normal():
    dz = WATER_Z_FAR - WATER_Z_NEAR
    dy = 2.0 * WATER_HALF
    length = math.sqrt(dy * dy + dz * dz)
    return (0.0, -dz / length, dy / length)


def sky_wall_frame(normal):
    nx, ny, nz = normal
    forward = (-nx, -ny, -nz)
    right = (forward[1], -forward[0], 0.0)
    origin = (-nx * HALF, -ny * HALF, 0.0)
    return origin, right


def sky_wall_corners(normal):
    (ox, oy, _), (rx, ry, _) = sky_wall_frame(normal)
    return (
        (ox - rx * HALF, oy - ry * HALF, FLOOR_Z),
        (ox + rx * HALF, oy + ry * HALF, FLOOR_Z),
        (ox + rx * HALF, oy + ry * HALF, SKY_TOP),
        (ox - rx * HALF, oy - ry * HALF, SKY_TOP),
    )


def parse_props(specs):
    props = []
    for spec in specs:
        parts = spec.split(":")
        model = parts[0]
        y = float(parts[1]) if len(parts) > 1 and parts[1] else PROP_Y
        z = float(parts[2]) if len(parts) > 2 and parts[2] else PROP_Z
        targetname = parts[3] if len(parts) > 3 and parts[3] else None
        health = parts[4] if len(parts) > 4 and parts[4] else None
        props.append((model, y, z, targetname, health))
    return props


def parse_npcs(specs):
    out = []
    for i, spec in enumerate(specs):
        parts = spec.split(":")
        name = parts[0]
        y = int(parts[1]) if len(parts) > 1 and parts[1] else int(PROP_Y + i * 80)
        z = int(parts[2]) if len(parts) > 2 and parts[2] else int(FLOOR_Z + 24)
        script = parts[3] if len(parts) > 3 and parts[3] else None
        flags = parts[4] if len(parts) > 4 and parts[4] else "64"
        out.append((name, y, z, script, flags))
    return out


def parse_navpath(spec):
    goal = "testgoal"
    if ":" in spec:
        spec, goal = spec.split(":", 1)
    ys = [float(y) for y in spec.split(",") if y.strip()]
    return ys, goal


def build_entities(props=(), npcs=(), cloud=False, script=None, navpath=None):
    world_script = b""
    if script:
        world_script = b'"spawnscript" "%s"\n' % script.encode("latin-1")

    out = (
        b'{\n'
        b'"classname" "worldspawn"\n'
        b'"message" "DF3 headless fixture"\n'
        + world_script +
        b'}\n'
        b'{\n'
        b'"classname" "info_player_start"\n'
        + b'"origin" "0 0 %d"\n' % int(FLOOR_Z + 24) +
        b'"angle" "90"\n'
        b'}\n'
    )

    for model, y, z, targetname, health in props:
        out += (
            b'{\n'
            b'"classname" "misc_model_breakable"\n'
            + b'"model" "%s"\n' % model.encode("ascii") +
            b'"origin" "0 %d %d"\n' % (int(y), int(z)) +
            b'"angle" "270"\n'
            + (b'"targetname" "%s"\n'
               b'"script_targetname" "%s"\n' % (targetname.encode("ascii"),
                                                 targetname.encode("ascii"))
               if targetname else b"")
            + (b'"health" "%s"\n' % health.encode("ascii") if health else b"")
            + b'"spawnflags" "0"\n'
            b'}\n'
        )

    for name, y, z, npc_script, flags in npcs:
        out += (
            b'{\n'
            b'"classname" "NPC_spawner"\n'
            + b'"NPC_type" "%s"\n' % name.encode("ascii") +
            b'"origin" "0 %d %d"\n' % (int(y), int(z)) +
            b'"angle" "270"\n'
            + (b'"spawnscript" "%s"\n' % npc_script.encode("ascii") if npc_script else b"")
            + b'"spawnflags" "%s"\n' % str(flags).encode("ascii")
            + b'}\n'
        )

    if navpath:
        ys, goalname = navpath
        for i, y in enumerate(ys):
            last = (i == len(ys) - 1)
            out += (
                b'{\n'
                + (b'"classname" "waypoint_navgoal"\n' if last
                   else b'"classname" "waypoint"\n')
                + b'"origin" "0 %d %d"\n' % (int(y), int(FLOOR_Z + 24))
                + (b'"targetname" "%s"\n' % goalname.encode("ascii") if last else b"")
                + b'"spawnflags" "0"\n'
                b'}\n'
            )

    if cloud:
        out += (
            b'{\n'
            b'"classname" "fx_cloudlayer"\n'
            + b'"origin" "0 200 %d"\n' % int(FLOOR_Z + 96) +
            b'"radius" "64"\n'
            b'}\n'
        )

    return bytes(out)


def light_grid_origin_and_bounds():
    mins = (-HALF, -HALF, FLOOR_Z)
    maxs = (HALF, HALF, HALF)
    origin = []
    bounds = []
    for i in range(3):
        step = GRID_SIZE[i]
        o = step * math.ceil(mins[i] / step)
        top = step * math.floor(maxs[i] / step)
        origin.append(o)
        bounds.append(int((top - o) / step) + 1)
    return tuple(origin), tuple(bounds)


def pack_container(magic, header_extra, chunks):
    header_size = 8 + len(header_extra)
    table_size = 12 * len(chunks)
    cursor = (header_size + table_size + 3) & ~3
    offsets = []
    for _fourcc, payload in chunks:
        offsets.append(cursor)
        cursor += len(payload)
        cursor = (cursor + 3) & ~3

    w = Writer()
    w.raw(magic)
    w.u16(FORMAT_MAJOR)
    w.u16(FORMAT_MINOR)
    w.raw(header_extra)
    for (fourcc, payload), ofs in zip(chunks, offsets):
        w.raw(fourcc)
        w.u32(ofs)
        w.u32(len(payload))
    w.pad4()
    for (_fourcc, payload), ofs in zip(chunks, offsets):
        assert len(w.buf) == ofs
        w.raw(payload)
        w.pad4()
    return bytes(w.buf)


def build_dfw_and_dfl(visible="df3/smoke", sky=None, fog=None, lightmap=None,
                      props=(), npcs=(), cloud=False, water=None,
                      grid_split=False, water_contents=CONTENTS_WATER,
                      script=None, grid_hot=False, navpath=None,
                      overlay_shape="pool"):
    materials = [
        ("textures/df3/solid", 0, CONTENTS_SOLID),
        (visible, SURF_NODAMAGE, CONTENTS_SOLID),
    ]
    sky_mat_idx = None
    if sky:
        sky_mat_idx = len(materials)
        materials.append((sky, SURF_NODAMAGE, CONTENTS_SOLID))
    water_mat_idx = None
    if water:
        water_mat_idx = len(materials)
        materials.append((water, SURF_NODAMAGE, water_contents))

    clusters = []

    # Cluster 0: floor quad
    floor_pos = [
        -HALF, -HALF, FLOOR_Z,
        HALF, -HALF, FLOOR_Z,
        HALF, HALF, FLOOR_Z,
        -HALF, HALF, FLOOR_Z,
    ]
    floor_nrm = [0.0, 0.0, 1.0] * 4
    floor_uv0 = [0.0, 0.0, 1.0, 0.0, 1.0, 1.0, 0.0, 1.0]
    floor_attr = ATTR_COLOR | (ATTR_UV1 if lightmap else 0)
    f_mins, f_maxs = aabb_of_positions(floor_pos)
    clusters.append({
        "region_idx": 0,
        "model_idx": 0,
        "material_idx": 1,
        "attr_bits": floor_attr,
        "surface_flags": SURF_NODAMAGE,
        "fog_num": 0 if fog else -1,
        "lightmap_num": 0 if lightmap else LIGHTMAP_NONE,
        "mins": f_mins,
        "maxs": f_maxs,
        "positions": floor_pos,
        "normals": floor_nrm,
        "uv0": floor_uv0,
        "uv1": list(floor_uv0) if lightmap else [],
        "uv2": [],
        "colors": bytes([255, 255, 255, 255] * 4),
        "indices": [0, 2, 1, 0, 3, 2],
    })

    # Optional sky walls (4 quads)
    if sky:
        pos = []
        nrm = []
        uv0 = []
        idx = []
        for k, normal in enumerate(SKY_WALLS):
            corners = sky_wall_corners(normal)
            for (x, y, z), (s, t) in zip(corners, ((0.0, 1.0), (1.0, 1.0),
                                                   (1.0, 0.0), (0.0, 0.0))):
                pos.extend((x, y, z))
                nrm.extend(normal)
                uv0.extend((s, t))
            base = k * 4
            idx.extend((base + 0, base + 2, base + 1, base + 0, base + 3, base + 2))
        s_mins, s_maxs = aabb_of_positions(pos)
        clusters.append({
            "region_idx": 0,
            "model_idx": 0,
            "material_idx": sky_mat_idx,
            "attr_bits": ATTR_COLOR,
            "surface_flags": SURF_NODAMAGE,
            "fog_num": -1,
            "lightmap_num": LIGHTMAP_NONE,
            "mins": s_mins,
            "maxs": s_maxs,
            "positions": pos,
            "normals": nrm,
            "uv0": uv0,
            "uv1": [],
            "uv2": [],
            "colors": bytes([255, 255, 255, 255] * (4 * len(SKY_WALLS))),
            "indices": idx,
        })

    # Optional overlay quad (water pool, waterfall, canopy, or light volume)
    if water:
        pos = []
        nrm = []
        uv0 = []
        if overlay_shape == "canopy":
            for x, y, s, t in ((CANOPY_X0, CANOPY_Y0, 0.0, 0.0),
                               (CANOPY_X1, CANOPY_Y0, 1.0, 0.0),
                               (CANOPY_X1, CANOPY_Y1, 1.0, 1.0),
                               (CANOPY_X0, CANOPY_Y1, 0.0, 1.0)):
                pos.extend((x, y, CANOPY_Z))
                nrm.extend((0.0, 0.0, -1.0))
                uv0.extend((s, t))
        elif overlay_shape == "fall":
            fn = fall_normal()
            for x, y, z, s, t in ((-FALL_HALF, FALL_Y_BOTTOM, FALL_Z0, 0.0, 0.0),
                                  (FALL_HALF, FALL_Y_BOTTOM, FALL_Z0, 1.0, 0.0),
                                  (FALL_HALF, FALL_Y_BOTTOM + FALL_LEAN, FALL_Z1, 1.0, 1.0),
                                  (-FALL_HALF, FALL_Y_BOTTOM + FALL_LEAN, FALL_Z1, 0.0, 1.0)):
                pos.extend((x, y, z))
                nrm.extend(fn)
                uv0.extend((s, t))
        else:
            wn = water_normal()
            for x, y, z, s, t in ((-WATER_HALF, WATER_Y - WATER_HALF, WATER_Z_NEAR, 0.0, 0.0),
                                  (WATER_HALF, WATER_Y - WATER_HALF, WATER_Z_NEAR, 1.0, 0.0),
                                  (WATER_HALF, WATER_Y + WATER_HALF, WATER_Z_FAR, 1.0, 1.0),
                                  (-WATER_HALF, WATER_Y + WATER_HALF, WATER_Z_FAR, 0.0, 1.0)):
                pos.extend((x, y, z))
                nrm.extend(wn)
                uv0.extend((s, t))
        w_mins, w_maxs = aabb_of_positions(pos)
        clusters.append({
            "region_idx": 0,
            "model_idx": 0,
            "material_idx": water_mat_idx,
            "attr_bits": ATTR_COLOR,
            "surface_flags": SURF_NODAMAGE,
            "fog_num": -1,
            "lightmap_num": LIGHTMAP_NONE,
            "mins": w_mins,
            "maxs": w_maxs,
            "positions": pos,
            "normals": nrm,
            "uv0": uv0,
            "uv1": [],
            "uv2": [],
            "colors": bytes([255, 255, 255, 255] * 4),
            "indices": [0, 2, 1, 0, 3, 2],
        })

    geom_hash = compute_geometry_hash(materials, clusters)

    # Compute union AABB across clusters
    cl_mins = [min(c["mins"][a] for c in clusters) for a in range(3)]
    cl_maxs = [max(c["maxs"][a] for c in clusters) for a in range(3)]

    chunks = []

    # INFO
    w = Writer()
    w.f32(0.0254)
    w.u8(2)
    w.u8(0)
    w.u8(1)
    w.u8(0)
    w.u32(COMPILER_VERSION)
    w.u32(0)  # navChecksum
    w.u64(0)  # sourceHash
    w.u64(geom_hash)
    w.f32_array((-HALF, -HALF, FLOOR_Z))
    w.f32_array((HALF, HALF, HALF))
    w.f32(0.0)  # distanceCull
    w.f32_array(GRID_SIZE)
    chunks.append((b"INFO", bytes(w.buf)))

    # MATS
    w = Writer()
    w.u32(len(materials))
    for name, sf, cf in materials:
        w.string(name)
        w.u32(sf)
        w.u32(cf)
    chunks.append((b"MATS", bytes(w.buf)))

    # MODL
    w = Writer()
    w.u32(1)
    w.f32_array((-HALF, -HALF, FLOOR_Z))
    w.f32_array((HALF, HALF, HALF))
    w.u32(0)                # firstCluster
    w.u32(len(clusters))    # clusterCount
    w.u32(0)                # firstBrush
    w.u32(1)                # brushCount
    w.u32(0)                # firstColMesh
    w.u32(0)                # colMeshCount
    w.u32(CONTENTS_SOLID)
    chunks.append((b"MODL", bytes(w.buf)))

    # AREA
    w = Writer()
    w.u32(1)  # areaCount
    w.u32(1)  # cellCount
    w.f32_array((-4096.0, -4096.0, -4096.0))
    w.f32_array((4096.0, 4096.0, 4096.0))
    w.i32(0)  # area
    w.i32(0)  # cluster
    w.bvh([((-4096.0, -4096.0, -4096.0), (4096.0, 4096.0, 4096.0), -1, 1)], [0])
    chunks.append((b"AREA", bytes(w.buf)))

    # VIS_
    w = Writer()
    w.u32(1)  # numClusters
    w.u32(1)  # rowBytes
    w.raw(b"\xFF")
    chunks.append((b"VIS_", bytes(w.buf)))

    # CLST + GEOM
    w_clst = Writer()
    w_geom = Writer()
    w_clst.u32(len(clusters))
    w_geom.u32(len(clusters))
    for cl in clusters:
        vcount = len(cl["positions"]) // 3
        w_clst.u32(cl["region_idx"])
        w_clst.u32(cl["model_idx"])
        w_clst.u32(cl["material_idx"])
        w_clst.u32(cl["attr_bits"])
        w_clst.u32(cl["surface_flags"])
        w_clst.i32(cl["fog_num"])
        w_clst.i16(cl["lightmap_num"])
        w_clst.u16(0)
        w_clst.f32_array(cl["mins"])
        w_clst.f32_array(cl["maxs"])
        w_clst.u32(vcount)
        w_clst.u32(1)  # 1 LOD
        w_clst.f32(0.0)
        w_clst.u32(len(cl["indices"]))

        w_geom.f32_array(cl["positions"])
        w_geom.f32_array(cl["normals"])
        w_geom.f32_array(cl["uv0"])
        if cl["attr_bits"] & ATTR_UV1:
            w_geom.f32_array(cl["uv1"])
        if cl["attr_bits"] & ATTR_COLOR:
            w_geom.raw(cl["colors"])
        for idx in cl["indices"]:
            w_geom.u32(idx)

    w_clst.bvh([(cl_mins, cl_maxs, -1, len(clusters))], list(range(len(clusters))))
    chunks.append((b"CLST", bytes(w_clst.buf)))
    chunks.append((b"GEOM", bytes(w_geom.buf)))

    # COLL: floor slab [-HALF..HALF, -HALF..HALF, FLOOR_Z-SLAB..FLOOR_Z]
    # Positional side order (-X, +X, -Y, +Y, -Z, +Z) matches CM_BoundBrush.
    slab_planes = (
        ((-1.0, 0.0, 0.0), HALF),
        ((1.0, 0.0, 0.0), HALF),
        ((0.0, -1.0, 0.0), HALF),
        ((0.0, 1.0, 0.0), HALF),
        ((0.0, 0.0, -1.0), -(FLOOR_Z - SLAB)),
        ((0.0, 0.0, 1.0), FLOOR_Z),
    )
    w = Writer()
    w.u32(len(slab_planes))
    for n, d in slab_planes:
        w.f32_array(n)
        w.f32(d)
    w.u32(len(slab_planes))
    for i in range(len(slab_planes)):
        w.u32(i)   # planeNum
        w.u32(0)   # surfaceFlags
        w.u32(0)   # materialIdx (textures/df3/solid)
    w.u32(1)  # brushCount
    w.u32(0)  # firstSide
    w.u32(6)  # sideCount
    w.u32(CONTENTS_SOLID)
    w.f32_array((-HALF, -HALF, FLOOR_Z - SLAB))
    w.f32_array((HALF, HALF, FLOOR_Z))
    w.u32(0)  # colMeshCount
    w.bvh([((-HALF, -HALF, FLOOR_Z - SLAB), (HALF, HALF, FLOOR_Z), -1, 1)], [0])
    w.bvh([], [])
    chunks.append((b"COLL", bytes(w.buf)))

    # FOGS
    if fog:
        w = Writer()
        w.i32(0)  # globalFog = 0
        w.u32(1)  # 1 fog volume
        w.string(fog)
        w.f32_array((-4096.0, -4096.0, -4096.0))
        w.f32_array((4096.0, 4096.0, 4096.0))
        w.u8(0)   # hasSurface = false
        w.u8(0)
        w.u8(0)
        w.u8(0)
        w.f32_array((0.0, 0.0, 0.0, 0.0))
        w.f32_array((0.0, 0.0, 0.0))
        w.f32(0.0)  # depthForOpaque = 0 -> read fogParms from material
        chunks.append((b"FOGS", bytes(w.buf)))

    # ENTS
    ent_bytes = build_entities(props=props, npcs=npcs, cloud=cloud,
                               script=script, navpath=navpath)
    w = Writer()
    w.u32(len(ent_bytes))
    w.raw(ent_bytes)
    chunks.append((b"ENTS", bytes(w.buf)))

    dfw_extra = struct.pack("<I", len(chunks)) + PROFILE_TAG
    dfw_bytes = pack_container(DFW_MAGIC, dfw_extra, chunks)

    # DFL (LMAP optional + GRID always)
    dfl_chunks = []
    if lightmap == "internal":
        w = Writer()
        w.u32(1)  # pageCount
        w.u8(0)   # LightmapFormat::Rgba8Srgb
        w.u8(0)   # hasDeluxe
        w.u16(0)
        w.u32(LIGHTMAP_SIZE)
        w.u32(LIGHTMAP_SIZE)
        w.raw(bytes([LIGHTMAP_GREY, LIGHTMAP_GREY, LIGHTMAP_GREY, 255])
              * (LIGHTMAP_SIZE * LIGHTMAP_SIZE))
        dfl_chunks.append((b"LMAP", bytes(w.buf)))
    elif lightmap == "hdr":
        w = Writer()
        w.u32(1)  # pageCount
        w.u8(1)   # LightmapFormat::Rgba16fLinear
        w.u8(0)   # hasDeluxe
        w.u16(0)
        w.u32(HDR_LIGHTMAP_SIZE)
        w.u32(HDR_LIGHTMAP_SIZE)
        px = struct.pack("<4e", HDR_LIGHTMAP_VALUE, HDR_LIGHTMAP_VALUE,
                         HDR_LIGHTMAP_VALUE, 1.0)
        w.raw(px * (HDR_LIGHTMAP_SIZE * HDR_LIGHTMAP_SIZE))
        dfl_chunks.append((b"LMAP", bytes(w.buf)))

    # GRID
    origin, bounds = light_grid_origin_and_bounds()
    bx, by, bz = bounds
    if grid_hot:
        palette = [
            (GRID_HOT_B_AMBIENT, GRID_HOT_B_DIRECT),
            (GRID_HOT_A_AMBIENT, GRID_HOT_A_DIRECT),
        ]
        split_idx = True
    elif grid_split:
        palette = [
            (GRID_AMBIENT, GRID_DIRECT),
            (GRID_DIM_AMBIENT, GRID_DIM_DIRECT),
        ]
        split_idx = True
    else:
        palette = [(GRID_AMBIENT, GRID_DIRECT)]
        split_idx = False

    if split_idx:
        indices = []
        for _cz in range(bz):
            for _cy in range(by):
                for cx in range(bx):
                    indices.append(1 if cx < bx // 2 else 0)
    else:
        indices = [0] * (bx * by * bz)

    w = Writer()
    w.f32_array(origin)
    w.f32_array(GRID_SIZE)
    w.u32(bx)
    w.u32(by)
    w.u32(bz)
    w.u8(0)  # LightGridFormat::U8Retail
    w.u8(0)
    w.u8(0)
    w.u8(0)
    w.u32(len(palette))
    w.u32(len(indices))
    w.raw(struct.pack("<%dI" % len(indices), *indices))
    for amb, direct in palette:
        w.raw(bytes([LS_NORMAL, LS_NONE, LS_NONE, LS_NONE]))
        w.raw(bytes(GRID_LATLONG))
        w.u16(0)
        for _ in range(4):
            w.raw(bytes(amb))
        for _ in range(4):
            w.raw(bytes(direct))
    dfl_chunks.append((b"GRID", bytes(w.buf)))

    baker_ver = 1 if lightmap == "hdr" else 0
    dfl_extra = (struct.pack("<I", baker_ver) + PROFILE_TAG
                 + struct.pack("<QII", geom_hash, len(dfl_chunks), 0))
    dfl_bytes = pack_container(DFL_MAGIC, dfl_extra, dfl_chunks)

    return dfw_bytes, dfl_bytes, geom_hash


def verify_container(data, magic, header_size, chunk_count_ofs):
    failures = []
    if data[:4] != magic:
        failures.append("bad magic %r (expected %r)" % (data[:4], magic))
        return failures
    if len(data) < header_size:
        failures.append("truncated header (%d < %d)" % (len(data), header_size))
        return failures
    cc = struct.unpack_from("<I", data, chunk_count_ofs)[0]
    table_end = header_size + cc * 12
    if len(data) < table_end:
        failures.append("truncated chunk table")
        return failures
    for i in range(cc):
        fourcc, ofs, size = struct.unpack_from("<4sII", data, header_size + i * 12)
        if ofs % 4 != 0:
            failures.append("chunk %r offset %d not 4-byte aligned" % (fourcc, ofs))
        if ofs < table_end or ofs + size > len(data):
            failures.append("chunk %r span %d..%d out of bounds (%d)"
                            % (fourcc, ofs, ofs + size, len(data)))
    return failures


def check():
    failures = []
    cases = [
        ("plain", dict()),
        ("sky", dict(sky="textures/df3/sky")),
        ("fog+split", dict(sky="textures/df3/sky", fog="textures/df3/fog", grid_split=True)),
        ("lightmap", dict(visible="df3/lightmapped", lightmap="internal")),
        ("lightmap-hdr", dict(visible="df3/lightmapped", lightmap="hdr")),
        ("gridhot", dict(grid_hot=True)),
        ("water", dict(water="df3/water")),
        ("fall", dict(water="df3/waterfall", water_contents=0, overlay_shape="fall")),
        ("canopy", dict(water="df3/canopy", water_contents=0, overlay_shape="canopy")),
        ("entities", dict(props=[("models/df3/anim.md3", 160.0, -32.0, "tgt", "100")],
                          npcs=[("df3walk", -180, -40, "df3_nav", "0")],
                          navpath=([-150.0, 0.0, 150.0], "goal"),
                          cloud=True, script="df3_script")),
    ]
    for label, kw in cases:
        dfw_b, dfl_b, ghash = build_dfw_and_dfl(**kw)
        for err in verify_container(dfw_b, DFW_MAGIC, 16, 8):
            failures.append("%s .dfw: %s" % (label, err))
        for err in verify_container(dfl_b, DFL_MAGIC, 32, 24):
            failures.append("%s .dfl: %s" % (label, err))
        dfl_hash = struct.unpack_from("<Q", dfl_b, 16)[0]
        if dfl_hash != ghash:
            failures.append("%s: geometryHash mismatch (dfl=%#x != dfw=%#x)"
                            % (label, dfl_hash, ghash))

    if failures:
        for f in failures:
            print("error: %s" % f, file=sys.stderr)
        return 1

    plain_dfw, plain_dfl, _ = build_dfw_and_dfl()
    print("test dfw: %d bytes (+ %d bytes dfl), %d fixture configs verified"
          % (len(plain_dfw), len(plain_dfl), len(cases)))
    return 0


def derive_dfl_path(dfw_path):
    abs_p = os.path.abspath(dfw_path)
    parent = os.path.dirname(abs_p)
    stem = os.path.splitext(os.path.basename(abs_p))[0]
    if os.path.basename(parent) == "level":
        return os.path.join(os.path.dirname(parent), "light", stem + ".dfl")
    return os.path.join(parent, stem + ".dfl")


def main(argv):
    args = argv[1:]
    if "--check" in args:
        return check()

    visible = "df3/smoke"
    sky = None
    fog = None
    lightmap = None
    prop_specs = []
    npc_specs = []
    navpath_spec = None
    cloud = False
    grid_split = False
    grid_hot = False
    script = None
    water = None
    water_contents = CONTENTS_WATER
    overlay_shape = "pool"
    path = None
    dfl_path = None

    i = 0
    while i < len(args):
        if args[i] == "--dfl" and i + 1 < len(args):
            dfl_path = args[i + 1]
            i += 2
        elif args[i] == "--shader" and i + 1 < len(args):
            visible = args[i + 1]
            i += 2
        elif args[i] == "--sky" and i + 1 < len(args):
            sky = args[i + 1]
            i += 2
        elif args[i] == "--fog" and i + 1 < len(args):
            fog = args[i + 1]
            i += 2
        elif args[i] == "--lightmap":
            lightmap = "internal"
            i += 1
        elif args[i] == "--lightmap-hdr":
            lightmap = "hdr"
            i += 1
        elif args[i] == "--cloud":
            cloud = True
            i += 1
        elif args[i] == "--gridsplit":
            grid_split = True
            i += 1
        elif args[i] == "--gridhot":
            grid_hot = True
            i += 1
        elif args[i] == "--water" and i + 1 < len(args):
            water = args[i + 1]
            water_contents = CONTENTS_WATER
            overlay_shape = "pool"
            i += 2
        elif args[i] == "--fall" and i + 1 < len(args):
            water = args[i + 1]
            water_contents = 0
            overlay_shape = "fall"
            i += 2
        elif args[i] == "--canopy" and i + 1 < len(args):
            water = args[i + 1]
            water_contents = 0
            overlay_shape = "canopy"
            i += 2
        elif args[i] == "--lightvolume" and i + 1 < len(args):
            water = args[i + 1]
            water_contents = 0
            overlay_shape = "pool"
            i += 2
        elif args[i] == "--prop" and i + 1 < len(args):
            prop_specs.append(args[i + 1])
            i += 2
        elif args[i] == "--script" and i + 1 < len(args):
            script = args[i + 1]
            i += 2
        elif args[i] == "--npc" and i + 1 < len(args):
            npc_specs.append(args[i + 1])
            i += 2
        elif args[i] == "--navpath" and i + 1 < len(args):
            navpath_spec = args[i + 1]
            i += 2
        elif path is None:
            path = args[i]
            i += 1
        else:
            print("unexpected argument: %s" % args[i], file=sys.stderr)
            return 2

    if path is None:
        print("usage: %s <out.dfw> [--dfl <out.dfl>] [--shader NAME] [--sky NAME] "
              "[--fog NAME] [--lightmap] [--lightmap-hdr] [--cloud] [--gridsplit] "
              "[--gridhot] [--water NAME] [--lightvolume NAME] [--canopy NAME] "
              "[--fall NAME] [--prop SPEC ...] [--npc SPEC ...] "
              "[--navpath SPEC] [--script NAME]" % argv[0], file=sys.stderr)
        return 2

    props = parse_props(prop_specs)
    npcs = parse_npcs(npc_specs)
    navpath = parse_navpath(navpath_spec) if navpath_spec else None

    dfw_bytes, dfl_bytes, _ = build_dfw_and_dfl(
        visible=visible, sky=sky, fog=fog, lightmap=lightmap,
        props=props, npcs=npcs, cloud=cloud, water=water,
        grid_split=grid_split, water_contents=water_contents,
        script=script, grid_hot=grid_hot, navpath=navpath,
        overlay_shape=overlay_shape,
    )

    out_dir = os.path.dirname(os.path.abspath(path))
    os.makedirs(out_dir, exist_ok=True)
    with open(path, "wb") as f:
        f.write(dfw_bytes)

    if dfl_path is None:
        dfl_path = derive_dfl_path(path)
    os.makedirs(os.path.dirname(os.path.abspath(dfl_path)), exist_ok=True)
    with open(dfl_path, "wb") as f:
        f.write(dfl_bytes)

    print("%s: %d bytes (+ %s: %d bytes), shader %s%s"
          % (path, len(dfw_bytes), os.path.basename(dfl_path), len(dfl_bytes),
             visible, ", sky %s" % sky if sky else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
