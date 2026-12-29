#!/usr/bin/env python3
"""ART-02: Quake 4-grade Blender 5.2 geometry upgrade for worlds, Tier 1 mid-poly assets,
and Tier 2 weighted normals + hero silhouette cleanup.

Modes:
  worlds : Upgrade all 20 stitched level/src/<world>/scene.glb (bevels, 16-24 seg curves,
           strip fake light-volume/flare meshes, weighted normals, spatial UV1 unwrap).
  tier1  : Upgrade Tier 1 weapons, hero starships, and key deck props to Q4 mid-poly
           budgets (1.5K-3.5K weapons, 4K-12K ships, 300-1.8K props) preserving tags/SKIN.
  tier2  : Batch-apply Blender 5.2 face-area WEIGHTED_NORMAL + hero silhouette smoothing
           and TANG tangents across all remaining .dfo geometry models (ZERO re-rigging).
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO_ROOT = Path("/home/ivan/eliteforce/repo")
DATA_ROOT = Path("/home/ivan/eliteforce/data")
BUILD_DIR = Path("/home/ivan/eliteforcebuild")
GROUPS_JSON = REPO_ROOT / "tools/migrate/ef_stitch_groups.json"

sys.path.insert(0, str(REPO_ROOT / "tools"))
sys.path.insert(0, str(REPO_ROOT / "tools/migrate"))
import blender_bridge as bb
import ef_dfo_io as dio
import ef_fx02_upgrade as fx02


# ---------------------------------------------------------------------------
# Blender 5.2 headless worker: World architecture upgrade

BLENDER_WORLD_SCRIPT = r'''
import bpy
import bmesh
import json
import math
import sys

argv = sys.argv
argv = argv[argv.index("--") + 1:] if "--" in argv else []
in_glb, out_glb, cfg_json = argv[0], argv[1], argv[2]
with open(cfg_json, "r", encoding="utf-8") as f:
    cfg = json.load(f)

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=in_glb)

skip_uv_mats = tuple(m.lower() for m in cfg.get("skip_uv_mats", []))
fake_light_mats = tuple(m.lower() for m in cfg.get("fake_light_mats", []))
preserve_light_mats = tuple(m.lower() for m in cfg.get("preserve_light_mats", []))
terrain_mats = ("swamp", "dirt", "rock", "grass", "cliff", "sand", "snow", "terrain",
                "foliage", "tree", "leaf", "bark", "mud", "water", "sky", "lcars", "glass")
has_lights = bool(cfg.get("has_lights", False))
chunk_m = float(cfg.get("lm_chunk_m", 55.0))
angle_limit = math.radians(float(cfg.get("uv_angle_deg", 66.0)))
island_margin = float(cfg.get("uv_margin", 0.02))
weld_dist = float(cfg.get("weld_distance_m", 0.001))

stripped_faces = 0
stripped_objs = 0
subdiv_edges_total = 0
beveled_edges_total = 0
split_chunks = 0
unwrapped = 0
wn_applied = 0

# 1. Strip fake additive light-volume / flare meshes when real LITS exist (preserving forcefields/panels).
if has_lights and fake_light_mats:
    for obj in list(bpy.context.scene.objects):
        if obj.type != "MESH" or obj.data is None:
            continue
        me = obj.data
        mat_names = [m.name.lower() if m else "" for m in me.materials]
        fake_idx = {
            i for i, mn in enumerate(mat_names)
            if any(fk in mn for fk in fake_light_mats)
            and not any(pr in mn for pr in preserve_light_mats)
        }
        if not fake_idx:
            continue
        if len(fake_idx) == len(mat_names) and len(mat_names) > 0:
            stripped_faces += len(me.polygons)
            stripped_objs += 1
            bpy.data.objects.remove(obj, do_unlink=True)
            continue
        bm = bmesh.new()
        bm.from_mesh(me)
        del_faces = [f for f in bm.faces if f.material_index in fake_idx]
        if del_faces:
            stripped_faces += len(del_faces)
            bmesh.ops.delete(bm, geom=del_faces, context="FACES")
            bm.to_mesh(me)
            me.update()
        bm.free()
        if len(me.polygons) == 0:
            stripped_objs += 1
            bpy.data.objects.remove(obj, do_unlink=True)

# 2. Spatial chunking for oversized static meshes before bevel/unwrap.
if chunk_m > 0.0:
    orig_objs = [o for o in bpy.context.scene.objects if o.type == "MESH" and o.data is not None]
    for obj in orig_objs:
        me = obj.data
        if len(me.polygons) < 8:
            continue
        mat_names = [m.name.lower() for m in me.materials if m is not None]
        if any(any(sm in mn for sm in skip_uv_mats) for mn in mat_names):
            continue
        if obj.get("df3_model", 0) not in (0, None):
            continue
        xs = [v.co.x for v in me.vertices]
        ys = [v.co.y for v in me.vertices]
        if max(xs) - min(xs) <= chunk_m and max(ys) - min(ys) <= chunk_m:
            continue
        min_x, min_y = min(xs), min(ys)
        buckets = {}
        for poly in me.polygons:
            c = poly.center
            gx = int(math.floor((c.x - min_x) / chunk_m))
            gy = int(math.floor((c.y - min_y) / chunk_m))
            buckets.setdefault((gx, gy), []).append(poly.index)
        if len(buckets) <= 1:
            continue
        uv0_src = me.uv_layers[0].data if len(me.uv_layers) > 0 else None
        for (gx, gy), poly_indices in sorted(buckets.items()):
            bm = bmesh.new()
            uv_layer = bm.loops.layers.uv.new("UVMap") if uv0_src is not None else None
            vmap = {}
            for pi in poly_indices:
                poly = me.polygons[pi]
                fverts = []
                for vi in poly.vertices:
                    bv = vmap.get(vi)
                    if bv is None:
                        bv = bm.verts.new(me.vertices[vi].co)
                        vmap[vi] = bv
                    fverts.append(bv)
                try:
                    f = bm.faces.new(fverts)
                    f.material_index = poly.material_index
                    if uv_layer is not None:
                        for loop, li in zip(f.loops, poly.loop_indices):
                            loop[uv_layer].uv = uv0_src[li].uv
                except ValueError:
                    pass
            if len(bm.faces) == 0:
                bm.free()
                continue
            cname = f"{obj.name}_c{gx}_{gy}"
            cme = bpy.data.meshes.new(cname)
            for m in me.materials:
                cme.materials.append(m)
            bm.to_mesh(cme)
            bm.free()
            cme.update()
            cobj = bpy.data.objects.new(cname, cme)
            cobj.matrix_world = obj.matrix_world.copy()
            for k in list(obj.keys()):
                if k.startswith("df3_"):
                    cobj[k] = obj[k]
            bpy.context.collection.objects.link(cobj)
            split_chunks += 1
        bpy.data.objects.remove(obj, do_unlink=True)

# 3. Geometry upgrade + bevels + 16-24 seg curved pipe smoothing + weighted normals + UV1.
curve_lo = math.radians(14.0)
curve_hi = math.radians(54.0)
hard_lo = math.radians(75.0)
hard_hi = math.radians(105.0)
sharp_cut = math.radians(55.0)

bpy.ops.object.select_all(action="DESELECT")

for obj in list(bpy.context.scene.objects):
    if obj.type != "MESH" or obj.data is None:
        continue
    me = obj.data
    if len(me.polygons) == 0:
        continue

    mat_names = [m.name.lower() for m in me.materials if m is not None]
    skip_uv = any(any(sm in mn for sm in skip_uv_mats) for mn in mat_names)
    is_terrain = any(any(tm in mn for tm in terrain_mats) for mn in mat_names)
    is_submodel = obj.get("df3_model", 0) not in (0, None)

    bm = bmesh.new()
    bm.from_mesh(me)
    if weld_dist > 0.0:
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=weld_dist)
    bmesh.ops.dissolve_degenerate(bm, dist=1e-5, edges=bm.edges)

    # Upgrade faceted curved pipes/conduits/arches/columns/shafts (14-54 deg dihedral) to 16-24 segs.
    geom_changed = False
    if not skip_uv and not is_terrain and len(bm.faces) < 25000:
        bm.normal_update()
        curve_edges = []
        for e in bm.edges:
            if e.is_manifold and len(e.link_faces) == 2:
                ang = e.calc_face_angle(0.0)
                if curve_lo <= ang <= curve_hi:
                    # Only smooth edges across curved strip facets, skip tiny sliver triangles.
                    if e.calc_length() >= 0.04 and e.link_faces[0].calc_area() > 1e-4 and e.link_faces[1].calc_area() > 1e-4:
                        curve_edges.append(e)
        if curve_edges and len(curve_edges) <= 2500:
            bmesh.ops.subdivide_edges(
                bm,
                edges=curve_edges,
                cuts=1,
                use_grid_fill=False,
                smooth=0.55,
                smooth_falloff='SMOOTH',
            )
            subdiv_edges_total += len(curve_edges)
            geom_changed = True

    # Architectural bevels/chamfers on hard structural wall/frame/corridor edges (75-105 deg).
    if not skip_uv and not is_terrain and not is_submodel and len(bm.faces) < 20000:
        bm.normal_update()
        hard_edges = []
        for e in bm.edges:
            if e.is_manifold and len(e.link_faces) == 2:
                ang = e.calc_face_angle(0.0)
                if hard_lo <= ang <= hard_hi and e.calc_length() >= 0.22:
                    if e.link_faces[0].calc_area() >= 0.02 and e.link_faces[1].calc_area() >= 0.02:
                        hard_edges.append(e)
        if hard_edges and len(hard_edges) <= 1500:
            bmesh.ops.bevel(
                bm,
                geom=hard_edges,
                offset=0.016,
                offset_type='OFFSET',
                segments=1,
                profile=0.5,
                affect='EDGES',
                clamp_overlap=True,
                loop_slide=True,
            )
            beveled_edges_total += len(hard_edges)
            geom_changed = True

    bmesh.ops.dissolve_degenerate(bm, dist=1e-5, edges=bm.edges)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bm.normal_update()

    # Compute face-area weighted loop normals directly (matches WEIGHTED_NORMAL keep_sharp=True, 10x faster than modifier_apply).
    face_w_normals = {}
    for f in bm.faces:
        f.smooth = True
        face_w_normals[f.index] = f.normal * max(1e-7, f.calc_area())
    for e in bm.edges:
        if e.is_manifold and len(e.link_faces) == 2:
            e.smooth = e.calc_face_angle(0.0) <= sharp_cut
        else:
            e.smooth = False

    bm.faces.ensure_lookup_table()
    loop_normals = [None] * sum(len(f.loops) for f in bm.faces)
    li_cursor = 0
    for f in bm.faces:
        fn = f.normal
        for loop in f.loops:
            v = loop.vert
            # Walk fan of faces around v connected to f through smooth edges
            acc = face_w_normals[f.index].copy()
            visited = {f.index}
            stack = [f]
            while stack:
                cf = stack.pop()
                for e in cf.edges:
                    if not e.smooth or v not in e.verts:
                        continue
                    for nf in e.link_faces:
                        if nf.index not in visited:
                            visited.add(nf.index)
                            acc += face_w_normals[nf.index]
                            stack.append(nf)
            if acc.length > 1e-8:
                acc.normalize()
            else:
                acc = fn.copy()
            loop_normals[li_cursor] = tuple(acc)
            li_cursor += 1

    bm.to_mesh(me)
    bm.free()
    me.update()

    if len(me.loops) == len(loop_normals) and len(loop_normals) > 0:
        me.normals_split_custom_set(loop_normals)
        wn_applied += 1

    # Lightmap UV1 unwrap on static world geometry when geometry changed or UV1 missing.
    if not skip_uv and not is_submodel and len(me.polygons) > 0 and (geom_changed or len(me.uv_layers) < 2):
        if len(me.uv_layers) == 0:
            me.uv_layers.new(name="UVMap")
        while len(me.uv_layers) > 1:
            me.uv_layers.remove(me.uv_layers[-1])
        uv1 = me.uv_layers.new(name="UVMap_LM")
        me.uv_layers.active = uv1
        me.uv_layers.active_index = 1
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(
            angle_limit=angle_limit,
            island_margin=island_margin,
            area_weight=0.0,
            correct_aspect=True,
            scale_to_bounds=True,
        )
        bpy.ops.object.mode_set(mode="OBJECT")
        obj.select_set(False)
        unwrapped += 1

bpy.ops.export_scene.gltf(
    filepath=out_glb,
    export_format="GLB",
    export_texcoords=True,
    export_normals=True,
    export_tangents=False,
    export_materials="EXPORT",
    export_image_format="NONE",
    export_extras=True,
    export_lights=True,
    export_import_convert_lighting_mode="RAW",
    export_yup=True,
)
print(
    f"blender art02-world: stripped_objs={stripped_objs} stripped_faces={stripped_faces} "
    f"subdiv_edges={subdiv_edges_total} beveled_edges={beveled_edges_total} "
    f"split_chunks={split_chunks} wn={wn_applied} uv1={unwrapped}"
)
'''


# ---------------------------------------------------------------------------
# Blender 5.2 headless worker: Batch model upgrade (Tier 1 & Tier 2)

BLENDER_MODEL_BATCH_SCRIPT = r'''
import bpy
import bmesh
import json
import math
import sys

argv = sys.argv
argv = argv[argv.index("--") + 1:] if "--" in argv else []
manifest_json = argv[0]
with open(manifest_json, "r", encoding="utf-8") as f:
    jobs = json.load(f)

sharp_cut = math.radians(52.0)


def apply_weighted_normals_bmesh(bm, me, sharp_rad):
    bmesh.ops.dissolve_degenerate(bm, dist=1e-6, edges=bm.edges)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bm.normal_update()
    face_w = {}
    for f in bm.faces:
        f.smooth = True
        face_w[f.index] = f.normal * max(1e-7, f.calc_area())
    for e in bm.edges:
        if e.is_manifold and len(e.link_faces) == 2:
            e.smooth = e.calc_face_angle(0.0) <= sharp_rad
        else:
            e.smooth = False
    bm.faces.ensure_lookup_table()
    loop_normals = []
    for f in bm.faces:
        fn = f.normal
        for loop in f.loops:
            v = loop.vert
            acc = face_w[f.index].copy()
            visited = {f.index}
            stack = [f]
            while stack:
                cf = stack.pop()
                for e in cf.edges:
                    if not e.smooth or v not in e.verts:
                        continue
                    for nf in e.link_faces:
                        if nf.index not in visited:
                            visited.add(nf.index)
                            acc += face_w[nf.index]
                            stack.append(nf)
            if acc.length > 1e-8:
                acc.normalize()
            else:
                acc = fn.copy()
            loop_normals.append(tuple(acc))
    bm.to_mesh(me)
    bm.free()
    me.update()
    if len(me.loops) == len(loop_normals) and len(loop_normals) > 0:
        me.normals_split_custom_set(loop_normals)


for job in jobs:
    in_glb = job["in_glb"]
    out_glb = job["out_glb"]
    mode = job["mode"]  # "tier1" or "tier2"
    target_tris = int(job.get("target_tris", 2400))
    is_hero = bool(job.get("is_hero", False))
    bevel_offset = float(job.get("bevel_offset", 0.003))
    pinned_verts_by_slot = job.get("pinned_verts", {})

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=in_glb)

    mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH" and o.data is not None and len(o.data.polygons) > 0]
    total_tris = sum(len(o.data.polygons) for o in mesh_objs)

    for obj in mesh_objs:
        me = obj.data
        oname = obj.name.lower()
        mat_names = " ".join(m.name.lower() for m in me.materials if m is not None)
        is_arm_hand = any(k in oname or k in mat_names for k in ("hand", "arm", "sleeve", "glove", "finger", "flash", "muzzle"))

        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.dissolve_degenerate(bm, dist=1e-6, edges=bm.edges)

        if mode == "tier1":
            if "flash" in oname or len(bm.faces) < 4:
                pass
            else:
                bm.normal_update()
                uv_layer = bm.loops.layers.uv.active
                seam_edges = set()
                if uv_layer is not None:
                    for e in bm.edges:
                        if not e.is_manifold or len(e.link_faces) != 2:
                            seam_edges.add(e.index)
                            continue
                        f0, f1 = e.link_faces[0], e.link_faces[1]
                        v0, v1 = e.verts[0], e.verts[1]
                        uvs0 = {v0: None, v1: None}
                        uvs1 = {v0: None, v1: None}
                        for l in f0.loops:
                            if l.vert in uvs0:
                                uvs0[l.vert] = l[uv_layer].uv
                        for l in f1.loops:
                            if l.vert in uvs1:
                                uvs1[l.vert] = l[uv_layer].uv
                        if uvs0[v0] and uvs1[v0] and (uvs0[v0] - uvs1[v0]).length > 1e-3:
                            seam_edges.add(e.index)
                        elif uvs0[v1] and uvs1[v1] and (uvs0[v1] - uvs1[v1]).length > 1e-3:
                            seam_edges.add(e.index)

                cur_tris = len(bm.faces)
                obj_target = max(120, int(round(target_tris * (cur_tris / float(max(1, total_tris))))))
                if cur_tris < obj_target and not is_arm_hand:
                    for p_idx in range(3):
                        if len(bm.faces) >= int(obj_target * 0.72):
                            break
                        bm.normal_update()
                        sub_edges = [
                            e for e in bm.edges
                            if e.is_manifold and len(e.link_faces) == 2
                            and math.radians(12.0) <= e.calc_face_angle(0.0) <= math.radians(62.0)
                            and e.calc_length() >= 0.004
                        ]
                        if not sub_edges or (p_idx >= 1 and len(bm.faces) < int(obj_target * 0.45)):
                            extra = [
                                e for e in bm.edges
                                if e.index not in seam_edges and e.calc_length() >= 0.012
                            ]
                            if not extra:
                                extra = [e for e in bm.edges if e.calc_length() >= 0.012]
                            sub_edges = extra
                        if not sub_edges or len(bm.faces) + len(sub_edges) > int(obj_target * 1.45):
                            break
                        bmesh.ops.subdivide_edges(
                            bm,
                            edges=sub_edges,
                            cuts=1,
                            use_grid_fill=False,
                            smooth=0.45 if len(bm.faces) < 400 else 0.55,
                            smooth_falloff='SMOOTH',
                        )

                    bm.normal_update()
                    hard_edges = [
                        e for e in bm.edges
                        if e.is_manifold and len(e.link_faces) == 2
                        and e.calc_face_angle(0.0) >= math.radians(62.0)
                        and e.calc_length() >= max(0.005, bevel_offset * 2.5)
                        and e.link_faces[0].calc_area() > 1e-6 and e.link_faces[1].calc_area() > 1e-6
                    ]
                    if hard_edges and len(hard_edges) <= 800 and len(bm.faces) + len(hard_edges) * 2 <= int(obj_target * 1.75):
                        bmesh.ops.bevel(
                            bm,
                            geom=hard_edges,
                            offset=bevel_offset,
                            offset_type='OFFSET',
                            segments=1,
                            profile=0.5,
                            affect='EDGES',
                            clamp_overlap=True,
                            loop_slide=True,
                        )
                elif total_tris < target_tris and is_arm_hand and len(bm.faces) < 400:
                    bm.normal_update()
                    sub_edges = [
                        e for e in bm.edges
                        if e.is_manifold and len(e.link_faces) == 2
                        and math.radians(15.0) <= e.calc_face_angle(0.0) <= math.radians(60.0)
                        and e.calc_length() >= 0.004
                    ]
                    if sub_edges:
                        bmesh.ops.subdivide_edges(bm, edges=sub_edges, cuts=1, use_grid_fill=False, smooth=0.45, smooth_falloff='SMOOTH')

        else:
            bm.normal_update()
            if is_hero and len(bm.verts) > 16:
                slot_key = str(obj.get("df3_mesh_slot", ""))
                pinned_set = set(pinned_verts_by_slot.get(slot_key, []))
                smooth_verts = []
                for v in bm.verts:
                    if v.is_boundary or v.index in pinned_set:
                        continue
                    if any(e.is_manifold and e.calc_face_angle(0.0) > math.radians(28.0) for e in v.link_edges):
                        smooth_verts.append(v)
                if smooth_verts:
                    bmesh.ops.smooth_vert(bm, verts=smooth_verts, factor=0.22, use_axis_x=True, use_axis_y=True, use_axis_z=True)

        apply_weighted_normals_bmesh(bm, me, sharp_cut)

    bpy.ops.export_scene.gltf(
        filepath=out_glb,
        export_format="GLB",
        export_texcoords=True,
        export_normals=True,
        export_tangents=False,
        export_materials="EXPORT",
        export_image_format="NONE",
        export_extras=True,
        export_yup=True,
    )
print(f"blender art02-models: processed={len(jobs)}")
'''


# ---------------------------------------------------------------------------
# World mode driver

FAKE_LIGHT_MATS = list(fx02.FAKE_CONE_TOKENS) + list(fx02.FAKE_FLARE_TOKENS)

SKIP_UV_MATS = [
    "skies/", "sky/", "skyportal", "water_", "lakewater", "wfall",
    "caulk", "nodraw", "clip", "forcefield",
]


def upgrade_one_world(game: str, wid: str, blender: Path, stage_root: Path, force: bool) -> dict:
    src_dir = DATA_ROOT / game / "level/src" / wid
    scene_glb = src_dir / "scene.glb"
    if not scene_glb.is_file():
        raise FileNotFoundError(f"Missing {scene_glb}")

    orig_gltf, _ = bb.read_glb(scene_glb)
    if not force and orig_gltf.get("asset", {}).get("extras", {}).get("art02_geo"):
        return {"game": game, "id": wid, "status": "skipped_already_art02"}

    # FX-02: Replace decorative glow/flare/lightcone cards with misc_light_cone + KHR lights.
    fx02.upgrade_world_fake_glow_cards(src_dir, dry_run=False, force=force)
    orig_gltf, _ = bb.read_glb(scene_glb)

    has_lights = len(orig_gltf.get("extensions", {}).get("KHR_lights_punctual", {}).get("lights", [])) > 0
    job_dir = Path(tempfile.mkdtemp(prefix=f"art02w_{os.getpid()}_", dir=str(stage_root)))
    try:
        in_stage = job_dir / "in.glb"
        out_stage = job_dir / "out.glb"
        script_stage = job_dir / "run_world.py"
        cfg_stage = job_dir / "cfg.json"

        shutil.copy2(scene_glb, in_stage)
        script_stage.write_text(BLENDER_WORLD_SCRIPT, encoding="utf-8")
        cfg = {
            "has_lights": has_lights,
            "fake_light_mats": FAKE_LIGHT_MATS,
            "preserve_light_mats": list(fx02.PRESERVE_MAT_TOKENS),
            "skip_uv_mats": SKIP_UV_MATS,
            "lm_chunk_m": 55.0,
            "uv_angle_deg": 66.0,
            "uv_margin": 0.02,
            "weld_distance_m": 0.001,
        }
        cfg_stage.write_text(json.dumps(cfg, indent=2), encoding="utf-8")

        cmd = [
            str(blender),
            "--background",
            "--factory-startup",
            "--python-exit-code", "1",
            "--python", bb.wsl_to_win(script_stage),
            "--",
            bb.wsl_to_win(in_stage),
            bb.wsl_to_win(out_stage),
            bb.wsl_to_win(cfg_stage),
        ]
        t0 = time.time()
        res = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True)
        summary = ""
        for line in res.stdout.splitlines():
            if "blender art02-world:" in line:
                summary = line.strip()
        if res.returncode != 0 or not out_stage.is_file():
            sys.stderr.write(res.stdout[-1500:] + "\n" + res.stderr[-1500:] + "\n")
            raise RuntimeError(f"Blender failed on {game}/{wid} (rc={res.returncode})")

        gltf, bin_blob = bb.read_glb(out_stage)
        gltf, bin_blob = bb.strip_embedded_images_and_compact(gltf, bin_blob)
        restored = bb.transplant_df3_extras(gltf, orig_gltf)
        # Restore pristine KHR_lights_punctual intensities/nodes before writing so Blender cannot dim lights.
        orig_khr = orig_gltf.get("extensions", {}).get("KHR_lights_punctual", {})
        if orig_khr.get("lights"):
            gltf.setdefault("extensions", {})["KHR_lights_punctual"] = orig_khr
        gltf.setdefault("asset", {}).setdefault("extras", {})["art02_geo"] = 1

        tmp_out = scene_glb.with_suffix(".glb.tmp")
        bb.write_glb(tmp_out, gltf, bin_blob)
        os.replace(tmp_out, scene_glb)
        return {
            "game": game,
            "id": wid,
            "status": "upgraded",
            "seconds": round(time.time() - t0, 1),
            "restored_extras": restored,
            "summary": summary,
        }
    finally:
        shutil.rmtree(job_dir, ignore_errors=True)


# ---------------------------------------------------------------------------
# Tier 1 & Tier 2 model lists and drivers

TIER1_WEAPON_BUDGET = 2600
TIER1_SHIP_BUDGET = 7500
TIER1_PROP_BUDGET = 1100

TIER1_TARGETS: list[tuple[str, str, int, float]] = [
    # EF2 viewmodel triad & Hazard Team weapons (target 1.5K-3.5K tris, bevel=3mm)
    ("ef2", "weapons/viewmodel-phaser.dfo", 2400, 0.0025),
    ("ef2", "weapons/viewmodel-phaser-stx.dfo", 2400, 0.0025),
    ("ef2", "weapons/viewmodel-tricorder.dfo", 2200, 0.0025),
    ("ef2", "weapons/viewmodel-tricorder-stx.dfo", 2200, 0.0025),
    ("ef2", "weapons/viewmodel-rom-datapad.dfo", 2000, 0.0025),
    ("ef2", "weapons/viewmodel-compressionrifle.dfo", 2400, 0.003),
    ("ef2", "weapons/viewmodel-imod.dfo", 2500, 0.003),
    ("ef2", "weapons/viewmodel-fieldassaultrifle.dfo", 2500, 0.003),
    ("ef2", "weapons/viewmodel-grenadelauncher.dfo", 2600, 0.003),
    ("ef2", "weapons/viewmodel-photon.dfo", 2800, 0.003),
    ("ef2", "weapons/viewmodel-tetryon.dfo", 2600, 0.003),
    ("ef2", "weapons/viewmodel-sniperrifle.dfo", 2400, 0.003),
    ("ef2", "weapons/viewmodel-burstrifle.dfo", 2200, 0.003),
    ("ef2", "weapons/viewmodel-attrex-rifle.dfo", 2600, 0.003),
    ("ef2", "weapons/viewmodel-drull-staff.dfo", 2600, 0.003),
    # EF1 weapon triad & Hazard Team weapons (target 1.5K-3.5K tris, bevel=3mm)
    ("ef1", "weapons2/phaser/phaser.dfo", 1800, 0.0025),
    ("ef1", "weapons2/tricorder/tricorder.dfo", 1800, 0.0025),
    ("ef1", "weapons2/tricorder/padd.dfo", 1600, 0.0025),
    ("ef1", "weapons2/prifle/prifle.dfo", 2000, 0.003),
    ("ef1", "weapons2/imod/imod2.dfo", 2000, 0.003),
    ("ef1", "weapons2/arc_welder/arc.dfo", 2000, 0.003),
    ("ef1", "weapons2/q_burst/q_burst.dfo", 2200, 0.003),
    ("ef1", "weapons2/stasis/stasis.dfo", 2000, 0.003),
    ("ef1", "weapons2/tpd/tpd.dfo", 2000, 0.003),
    ("ef1", "weapons2/launcher/launcher.dfo", 2000, 0.003),
    ("ef1", "weapons2/scavenger/scavenger.dfo", 2000, 0.003),
    # Hero starships (target 4K-12K tris, bevel=6cm in ship scale)
    ("ef2", "vehicle/voyager.dfo", 7500, 0.04),
    ("ef2", "vehicle/enterprise-e-01.dfo", 5500, 0.04),
    ("ef2", "vehicle/enterprise-e-02.dfo", 2500, 0.04),
    ("ef2", "vehicle/enterprise-e-03.dfo", 3000, 0.04),
    ("ef2", "vehicle/enterprise-e-04.dfo", 1200, 0.04),
    ("ef2", "vehicle/borg-sphere.dfo", 5500, 0.04),
    ("ef2", "vehicle/dallas1.dfo", 5000, 0.04),
    ("ef2", "vehicle/akira.dfo", 5000, 0.04),
    ("ef2", "vehicle/galaxy.dfo", 5000, 0.04),
    # Key deck props (target 300-1.8K tris, bevel=8mm)
    ("ef2", "enviro/enterprise_pod-large.dfo", 700, 0.008),
    ("ef2", "enviro/enterprise_pod-small.dfo", 500, 0.008),
    ("ef1", "mapobjects/bridge/cchair.dfo", 600, 0.008),
    ("ef1", "mapobjects/bridge/chair.dfo", 600, 0.008),
    ("ef1", "mapobjects/bridge/confchair.dfo", 700, 0.008),
    ("ef1", "mapobjects/bridge/hazardchair.dfo", 600, 0.008),
    ("ef1", "mapobjects/bridge/helm.dfo", 1100, 0.008),
    ("ef1", "mapobjects/bridge/paris_chair.dfo", 600, 0.008),
    ("ef1", "mapobjects/bridge/station.dfo", 900, 0.008),
    ("ef1", "mapobjects/bridge/stationsleft.dfo", 900, 0.008),
    ("ef1", "mapobjects/stasis/pod.dfo", 800, 0.008),
    ("ef1", "mapobjects/stasis/pod1.dfo", 600, 0.008),
    ("ef1", "mapobjects/stasis/pod2.dfo", 900, 0.008),
    ("ef1", "mapobjects/stasis/door.dfo", 400, 0.008),
    ("ef1", "mapobjects/stasis/door2.dfo", 400, 0.008),
    ("ef1", "mapobjects/stasis/control1.dfo", 600, 0.008),
    ("ef1", "mapobjects/stasis/control2.dfo", 600, 0.008),
    ("ef1", "mapobjects/stasis/monitor.dfo", 700, 0.008),
    ("ef1", "mapobjects/borg/disnode.dfo", 900, 0.008),
    ("ef1", "mapobjects/borg/vynclumn.dfo", 900, 0.008),
    ("ef1", "mapobjects/borg/tank.dfo", 700, 0.008),
]

HERO_TOKENS = (
    "munro", "tuvok", "janeway", "seven", "picard", "hazardteam",
    "chang", "chell", "telsia", "jurot", "kleeya", "barclay",
)


def _has_geos_chunk(path: Path) -> bool:
    try:
        with path.open("rb") as f:
            hdr = f.read(16)
            if len(hdr) < 16 or hdr[:4] != b"DFO\x00":
                return False
            nc = struct.unpack_from("<I", hdr, 8)[0]
            toc = f.read(nc * 12)
            for i in range(nc):
                if toc[i * 12 : i * 12 + 4] == b"GEOS":
                    return True
    except OSError:
        pass
    return False


def _extract_mrph_pinned_verts(dfo: dict) -> dict[str, list[int]]:
    raw = dfo.get("raw_chunks", {}).get(b"MRPH")
    if not raw or len(raw) < 8:
        return {}
    pinned: dict[str, list[int]] = {}
    off = 0
    ver = struct.unpack_from("<I", raw, off)[0]
    off += 4
    if ver != 1:
        return {}
    ng = struct.unpack_from("<I", raw, off)[0]
    off += 4
    for g in range(ng):
        nm = struct.unpack_from("<I", raw, off)[0]
        off += 4
        for m in range(nm):
            nt = struct.unpack_from("<I", raw, off)[0]
            off += 4
            pset: set[int] = set()
            for _ in range(nt):
                slen = struct.unpack_from("<H", raw, off)[0]
                off = (off + 2 + slen + 3) & ~3
                off += 4  # defaultWeight
                nd = struct.unpack_from("<I", raw, off)[0]
                off += 4
                for _ in range(nd):
                    vi = struct.unpack_from("<I", raw, off)[0]
                    pset.add(vi)
                    off += 28
            if g == 0 and pset:
                pinned[str(m)] = sorted(pset)
    return pinned


def _apply_tier2_preserving_topology(dfo: dict, glb_path: Path, is_hero: bool, pinned: dict[str, list[int]]):
    """Apply Blender WEIGHTED_NORMAL normals (and non-MRPH hero smoothing) preserving exact vertex order."""
    gltf, blob = dio._read_glb(glb_path)
    gs0 = dfo["geosets"][0]
    slot_to_mesh = {}
    for nd in gltf.get("nodes", []):
        if "mesh" not in nd:
            continue
        ex = nd.get("extras") or {}
        slot = ex.get("df3_mesh_slot")
        if slot is None:
            nm = nd.get("name", "")
            if nm.startswith("m") and len(nm) >= 5 and nm[1:4].isdigit() and nm[4] == "_":
                slot = int(nm[1:4])
        if slot is not None:
            slot_to_mesh[int(slot)] = gltf["meshes"][nd["mesh"]]

    for m_idx, me in enumerate(gs0):
        gmesh = slot_to_mesh.get(m_idx)
        if gmesh is None:
            continue
        pos = me["positions"]
        uvs = me["uvs"]
        nv = len(pos) // 3
        if nv == 0:
            continue

        # Collect Blender exported points & normals per primitive
        exp_pts: list[tuple[float, float, float]] = []
        exp_nrm: list[tuple[float, float, float]] = []
        exp_uv: list[tuple[float, float]] = []
        for prim in gmesh.get("primitives", []):
            attrs = prim.get("attributes", {})
            if "POSITION" not in attrs or "NORMAL" not in attrs:
                continue
            p_arr = dio._read_accessor(gltf, blob, attrs["POSITION"])
            n_arr = dio._read_accessor(gltf, blob, attrs["NORMAL"])
            u_arr = dio._read_accessor(gltf, blob, attrs["TEXCOORD_0"]) if "TEXCOORD_0" in attrs else [(0.0, 0.0)] * len(p_arr)
            for (gx, gy, gz), (nx, ny, nz), (u, v) in zip(p_arr, n_arr, u_arr):
                exp_pts.append((gz * dio.INV_MPU, gx * dio.INV_MPU, gy * dio.INV_MPU))
                dx, dy, dz = nz, nx, ny
                nl = math.sqrt(dx * dx + dy * dy + dz * dz)
                if nl > 1e-8:
                    dx, dy, dz = dx / nl, dy / nl, dz / nl
                else:
                    dx, dy, dz = 0.0, 0.0, 1.0
                exp_nrm.append((dx, dy, dz))
                exp_uv.append((u, v))

        if not exp_pts:
            continue

        # Spatial hash bucket over original position quantized to 0.25 units
        grid: dict[tuple[int, int, int], list[int]] = {}
        for ei, (ex, ey, ez) in enumerate(exp_pts):
            key = (int(round(ex * 2.0)), int(round(ey * 2.0)), int(round(ez * 2.0)))
            grid.setdefault(key, []).append(ei)

        pinned_set = set(pinned.get(str(m_idx), []))
        new_pos = list(pos)
        new_norm = list(me["normals"])
        for v in range(nv):
            px, py, pz = pos[v * 3], pos[v * 3 + 1], pos[v * 3 + 2]
            ou, ov = uvs[v * 2], uvs[v * 2 + 1]
            bx, by, bz = int(round(px * 2.0)), int(round(py * 2.0)), int(round(pz * 2.0))
            cands = []
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    for dz in (-1, 0, 1):
                        cands.extend(grid.get((bx + dx, by + dy, bz + dz), ()))
            if not cands:
                cands = range(len(exp_pts))

            # Prefer matching UV + closest position (handles hero slight relaxation)
            best_i = -1
            best_score = float("inf")
            for ei in cands:
                ex, ey, ez = exp_pts[ei]
                eu, ev = exp_uv[ei]
                d2 = (ex - px) ** 2 + (ey - py) ** 2 + (ez - pz) ** 2
                duv = (eu - ou) ** 2 + (ev - ov) ** 2
                score = d2 + duv * 16.0
                if score < best_score:
                    best_score = score
                    best_i = ei
            if best_i >= 0:
                nx, ny, nz = exp_nrm[best_i]
                new_norm[v * 3 + 0] = nx
                new_norm[v * 3 + 1] = ny
                new_norm[v * 3 + 2] = nz
                if is_hero and v not in pinned_set:
                    ex, ey, ez = exp_pts[best_i]
                    if (ex - px) ** 2 + (ey - py) ** 2 + (ez - pz) ** 2 < 2.25:
                        new_pos[v * 3 + 0] = ex
                        new_pos[v * 3 + 1] = ey
                        new_pos[v * 3 + 2] = ez

        me["positions"] = new_pos
        me["normals"] = new_norm

    t_geos = []
    for gs in dfo["geosets"]:
        t_geos.append([dio.compute_mesh_tangents(me) for me in gs])
    dfo["tangents"] = t_geos


def run_model_batch(batch_items: list[dict], blender: Path, stage_root: Path) -> list[dict]:
    job_dir = Path(tempfile.mkdtemp(prefix=f"art02m_{os.getpid()}_", dir=str(stage_root)))
    try:
        manifest = []
        loaded_dfos = []
        for idx, item in enumerate(batch_items):
            dfo_path = Path(item["path"])
            dfo = dio.read_dfo(dfo_path)
            if not dfo.get("geosets") or not dfo["geosets"][0]:
                continue
            in_glb = job_dir / f"in_{idx:04d}.glb"
            out_glb = job_dir / f"out_{idx:04d}.glb"
            dio.dfo_to_glb(dfo, in_glb)
            pinned = _extract_mrph_pinned_verts(dfo)
            manifest.append({
                "in_glb": bb.wsl_to_win(in_glb),
                "out_glb": bb.wsl_to_win(out_glb),
                "mode": item["mode"],
                "target_tris": item.get("target_tris", 2400),
                "bevel_offset": item.get("bevel_offset", 0.003),
                "is_hero": item.get("is_hero", False),
                "pinned_verts": pinned,
            })
            loaded_dfos.append((item, dfo_path, dfo, out_glb, pinned))

        if not manifest:
            return []

        script_stage = job_dir / "run_models.py"
        manifest_stage = job_dir / "manifest.json"
        script_stage.write_text(BLENDER_MODEL_BATCH_SCRIPT, encoding="utf-8")
        manifest_stage.write_text(json.dumps(manifest), encoding="utf-8")

        cmd = [
            str(blender),
            "--background",
            "--factory-startup",
            "--python-exit-code", "1",
            "--python", bb.wsl_to_win(script_stage),
            "--",
            bb.wsl_to_win(manifest_stage),
        ]
        res = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True)
        if res.returncode != 0:
            sys.stderr.write(res.stdout[-1500:] + "\n" + res.stderr[-1500:] + "\n")
            raise RuntimeError(f"Blender model batch failed (rc={res.returncode})")

        results = []
        for item, dfo_path, dfo, out_glb, pinned in loaded_dfos:
            if not out_glb.is_file():
                continue
            before_tris = sum(len(s["indices"]) // 3 for me in dfo["geosets"][0] for s in me["surfaces"])
            if item["mode"] == "tier1":
                dio.apply_glb_to_dfo(dfo, out_glb, preserve_skin=True)
            else:
                _apply_tier2_preserving_topology(dfo, out_glb, item.get("is_hero", False), pinned)
            after_tris = sum(len(s["indices"]) // 3 for me in dfo["geosets"][0] for s in me["surfaces"])
            tmp_dfo = dfo_path.with_suffix(".dfo.tmp")
            dio.write_dfo(tmp_dfo, dfo)
            os.replace(tmp_dfo, dfo_path)
            results.append({
                "path": str(dfo_path),
                "mode": item["mode"],
                "before_tris": before_tris,
                "after_tris": after_tris,
            })
        return results
    finally:
        shutil.rmtree(job_dir, ignore_errors=True)


def run_worlds(args) -> int:
    groups = json.loads(GROUPS_JSON.read_text(encoding="utf-8"))
    subset = {x.strip().lower() for x in args.worlds.split(",") if x.strip()} if args.worlds else None
    games = ["ef1", "ef2"] if args.game == "all" else [args.game]
    work = []
    for g in games:
        for grp in groups[g]:
            if subset and grp["id"].lower() not in subset:
                continue
            work.append((g, grp["id"]))

    stage_root = Path(args.stage_dir)
    stage_root.mkdir(parents=True, exist_ok=True)
    blender = Path(args.blender)
    t0 = time.time()
    ok = []
    fail = []
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        futs = {ex.submit(upgrade_one_world, g, wid, blender, stage_root, args.force): (g, wid) for g, wid in work}
        for fut in as_completed(futs):
            g, wid = futs[fut]
            try:
                r = fut.result()
                ok.append(r)
                print(f"  WORLD {g}/{wid:26s} {r['status']} ({r.get('seconds', 0):.1f}s) {r.get('summary', '')}")
            except Exception as exc:
                fail.append(f"{g}/{wid}: {exc}")
                print(f"  FAIL  {g}/{wid}: {exc}", file=sys.stderr)
    print(f"ART-02 worlds finished in {time.time() - t0:.1f}s: ok={len(ok)} fail={len(fail)}")
    return 0 if not fail else 1


def run_tier1(args) -> int:
    stage_root = Path(args.stage_dir)
    stage_root.mkdir(parents=True, exist_ok=True)
    blender = Path(args.blender)

    items = []
    seen = set()
    for game, rel, target_tris, bevel_off in TIER1_TARGETS:
        p = DATA_ROOT / game / "model" / rel
        if p.is_file():
            items.append({
                "path": str(p),
                "mode": "tier1",
                "target_tris": target_tris,
                "bevel_offset": bevel_off,
            })
            seen.add(p.resolve())

    # Include EF2 static enviro props (enterprise consoles/chairs/pods, borg-sphere)
    for g, rel_dir in (("ef2", "enviro/enterprise"), ("ef2", "enviro/borg-sphere")):
        d = DATA_ROOT / g / "model" / rel_dir
        if d.is_dir():
            for p in sorted(d.rglob("*.dfo")):
                if p.resolve() not in seen and _has_geos_chunk(p):
                    items.append({
                        "path": str(p),
                        "mode": "tier1",
                        "target_tris": TIER1_PROP_BUDGET,
                        "bevel_offset": 0.008,
                    })
                    seen.add(p.resolve())

    t0 = time.time()
    batches = [items[i : i + 20] for i in range(0, len(items), 20)]
    results = []
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        futs = [ex.submit(run_model_batch, b, blender, stage_root) for b in batches]
        for fut in as_completed(futs):
            results.extend(fut.result())

    for r in results:
        rel = Path(r["path"]).relative_to(DATA_ROOT)
        print(f"  TIER1 {str(rel):55s} tris: {r['before_tris']:5d} -> {r['after_tris']:5d}")
    print(f"ART-02 Tier 1 upgraded {len(results)} models in {time.time() - t0:.1f}s")
    return 0


def run_tier2(args) -> int:
    stage_root = Path(args.stage_dir)
    stage_root.mkdir(parents=True, exist_ok=True)
    blender = Path(args.blender)

    tier1_set = {(DATA_ROOT / g / "model" / rel).resolve() for g, rel, _, _ in TIER1_TARGETS}
    for g, rel_dir in (("ef2", "enviro/enterprise"), ("ef2", "enviro/borg-sphere")):
        d = DATA_ROOT / g / "model" / rel_dir
        if d.is_dir():
            for p in d.rglob("*.dfo"):
                tier1_set.add(p.resolve())

    games = ["ef1", "ef2"] if args.game == "all" else [args.game]
    items = []
    hero_count = 0
    for g in games:
        for p in sorted((DATA_ROOT / g / "model").rglob("*.dfo")):
            if p.name.endswith(".clip.dfo") or p.resolve() in tier1_set:
                continue
            if not _has_geos_chunk(p):
                continue
            low = str(p).lower()
            is_hero = any(tok in low for tok in HERO_TOKENS)
            if is_hero:
                hero_count += 1
            items.append({
                "path": str(p),
                "mode": "tier2",
                "is_hero": is_hero,
            })

    t0 = time.time()
    batch_sz = max(20, args.batch_size)
    batches = [items[i : i + batch_sz] for i in range(0, len(items), batch_sz)]
    results = []
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        futs = [ex.submit(run_model_batch, b, blender, stage_root) for b in batches]
        for fut in as_completed(futs):
            results.extend(fut.result())

    print(f"ART-02 Tier 2 upgraded {len(results)} models (heroes={hero_count}) in {time.time() - t0:.1f}s")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="ART-02 Blender 5.2 geometry & model upgrade pipeline")
    ap.add_argument("--mode", choices=["worlds", "tier1", "tier2", "all"], required=True)
    ap.add_argument("--game", choices=["ef1", "ef2", "all"], default="all")
    ap.add_argument("--worlds", default="", help="Optional comma-separated world IDs for --mode worlds")
    ap.add_argument("--blender", default=bb.DEFAULT_BLENDER)
    ap.add_argument("--stage-dir", default=bb.DEFAULT_STAGE_ROOT)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--batch-size", type=int, default=120)
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()

    rc = 0
    if args.mode in ("worlds", "all"):
        rc |= run_worlds(args)
    if args.mode in ("tier1", "all"):
        rc |= run_tier1(args)
    if args.mode in ("tier2", "all"):
        rc |= run_tier2(args)
    return rc


if __name__ == "__main__":
    sys.exit(main())
