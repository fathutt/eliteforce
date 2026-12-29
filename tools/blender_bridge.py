#!/usr/bin/env python3
"""DF3 Blender 5.2 LTS workflow bridge (stdlib-only, no custom Blender addon needed)."""

import argparse
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

GLB_MAGIC = 0x46546C67
GLB_CHUNK_JSON = 0x4E4F534A
GLB_CHUNK_BIN = 0x004E4942
DEFAULT_BLENDER = "/mnt/f/Program Files/Blender Foundation/Blender 5.2/blender.exe"
DEFAULT_STAGE_ROOT = "/mnt/f/eliteforce/temp/blender_work"
METRES_PER_UNIT = 0.0254


def read_glb(path: Path):
    raw = path.read_bytes()
    if len(raw) < 20:
        raise ValueError(f"{path}: GLB too small")
    magic, version, total_len = struct.unpack_from("<III", raw, 0)
    if magic != GLB_MAGIC or version != 2:
        raise ValueError(f"{path}: invalid GLB header")
    off = 12
    gltf = None
    bin_blob = b""
    while off + 8 <= min(total_len, len(raw)):
        clen, ctype = struct.unpack_from("<II", raw, off)
        off += 8
        chunk = raw[off:off + clen]
        off += clen
        if ctype == GLB_CHUNK_JSON and gltf is None:
            gltf = json.loads(chunk.decode("utf-8"))
        elif ctype == GLB_CHUNK_BIN and not bin_blob:
            bin_blob = chunk
    if gltf is None:
        raise ValueError(f"{path}: missing JSON chunk")
    return gltf, bin_blob


def write_glb(path: Path, gltf: dict, bin_blob: bytes):
    js = json.dumps(gltf, separators=(",", ":"), ensure_ascii=True).encode("utf-8")
    while len(js) & 3:
        js += b" "
    blob = bytearray(bin_blob)
    while len(blob) & 3:
        blob.append(0)
    if blob:
        gltf_bufs = gltf.get("buffers")
        if gltf_bufs and isinstance(gltf_bufs, list) and len(gltf_bufs) > 0:
            gltf_bufs[0]["byteLength"] = len(blob)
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
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(out))


def strip_blender_suffix(name: str) -> str:
    if len(name) > 4 and name[-4] == "." and name[-3:].isdigit():
        return name[:-4]
    return name


def singular_data_stem(stem: str) -> str:
    s = stem.replace("\\", "/").strip("/").lower()
    for ext in (".png", ".tga", ".jpg", ".jpeg", ".dfm"):
        if s.endswith(ext):
            s = s[:-len(ext)]
            break
    replacements = [
        ("textures/", "texture/"),
        ("models/", "model/"),
        ("gfx/", "gfx/"),
        ("sprites/", "sprite/"),
    ]
    for old, new in replacements:
        if s.startswith(old):
            s = new + s[len(old):]
            break
    return s


def resolve_texture_png(mat_name: str, data_dir: Path, game: str) -> Path | None:
    stem = singular_data_stem(strip_blender_suffix(mat_name))
    candidates = [stem]
    roots = [data_dir / game]
    if game == "ef1":
        roots.append(data_dir / "ef2")
    roots.append(data_dir / "shared")

    # Also inspect .dfm to resolve albedo / first stage map when material stem differs from PNG stem.
    for root in roots:
        dfm_path = root / (stem + ".dfm")
        if dfm_path.is_file():
            try:
                txt = dfm_path.read_text(encoding="utf-8", errors="ignore")
                for pat in (r"^\s*albedo\s*:\s*(\S+)", r"^\s*map\s*:\s*(\S+)"):
                    for m in re.finditer(pat, txt, re.MULTILINE | re.IGNORECASE):
                        tok = m.group(1).strip('"')
                        if not tok.startswith("$"):
                            candidates.append(singular_data_stem(tok))
            except OSError:
                pass
            break

    for c in candidates:
        for root in roots:
            p = root / (c + ".png")
            if p.is_file():
                return p
    return None


def cmd_inspect(args):
    gltf, bin_blob = read_glb(Path(args.input))
    meshes = gltf.get("meshes", [])
    mats = gltf.get("materials", [])
    nodes = gltf.get("nodes", [])
    accs = gltf.get("accessors", [])
    imgs = gltf.get("images", [])
    skins = gltf.get("skins", [])
    anims = gltf.get("animations", [])
    lights = gltf.get("extensions", {}).get("KHR_lights_punctual", {}).get("lights", [])

    total_verts = 0
    total_tris = 0
    uv1_prims = 0
    total_prims = 0
    bmin = [float("inf")] * 3
    bmax = [float("-inf")] * 3
    for m in meshes:
        for p in m.get("primitives", []):
            total_prims += 1
            attrs = p.get("attributes", {})
            if "POSITION" in attrs:
                acc = accs[attrs["POSITION"]]
                total_verts += acc["count"]
                if "min" in acc and "max" in acc:
                    for k in range(3):
                        bmin[k] = min(bmin[k], acc["min"][k])
                        bmax[k] = max(bmax[k], acc["max"][k])
            if "indices" in p:
                total_tris += accs[p["indices"]]["count"] // 3
            if "TEXCOORD_1" in attrs:
                uv1_prims += 1

    print(f"GLB: {args.input} ({Path(args.input).stat().st_size:,} B, BIN={len(bin_blob):,} B)")
    print(f"  meshes={len(meshes)} prims={total_prims} verts={total_verts} tris={total_tris} uv1_prims={uv1_prims}/{total_prims}")
    print(f"  materials={len(mats)} nodes={len(nodes)} skins={len(skins)} anims={len(anims)} images={len(imgs)} lights={len(lights)}")
    if bmin[0] < float("inf"):
        # glTF (x=df3_y, y=df3_z, z=df3_x) in metres
        dx_m, dy_m, dz_m = bmax[2] - bmin[2], bmax[0] - bmin[0], bmax[1] - bmin[1]
        print(f"  size(DF3 LxWxH): {dx_m:.2f}m x {dy_m:.2f}m x {dz_m:.2f}m ({dx_m/METRES_PER_UNIT:.0f}u x {dy_m/METRES_PER_UNIT:.0f}u x {dz_m/METRES_PER_UNIT:.0f}u)")
    for idx, anim in enumerate(anims):
        print(f"    anim[{idx}]: name={anim.get('name','')} channels={len(anim.get('channels', []))} samplers={len(anim.get('samplers', []))}")
    for idx, lt in enumerate(lights):
        print(f"    light[{idx}]: name={lt.get('name','')} type={lt.get('type','')} color={lt.get('color')} intensity={lt.get('intensity')}")


def cmd_pack(args):
    gltf, bin_blob = read_glb(Path(args.input))
    # Clear stale external URI images before embedding resolved PNGs so Blender sees real textures.
    gltf, bin_blob = strip_embedded_images_and_compact(gltf, bin_blob)
    data_dir = Path(args.data_dir)
    blob = bytearray(bin_blob)
    bvs = gltf.setdefault("bufferViews", [])
    images = gltf.setdefault("images", [])
    textures = gltf.setdefault("textures", [])
    mats = gltf.get("materials", [])

    packed_count = 0
    tex_cache = {}
    for mat in mats:
        name = mat.get("name", "")
        png_path = resolve_texture_png(name, data_dir, args.game)
        if not png_path:
            continue
        key = str(png_path)
        if key not in tex_cache:
            png_bytes = png_path.read_bytes()
            while len(blob) & 3:
                blob.append(0)
            off = len(blob)
            blob += png_bytes
            bv_idx = len(bvs)
            bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(png_bytes)})
            img_idx = len(images)
            images.append({"name": png_path.stem, "bufferView": bv_idx, "mimeType": "image/png"})
            tex_idx = len(textures)
            textures.append({"source": img_idx})
            tex_cache[key] = tex_idx
            packed_count += 1
        pbr = mat.setdefault("pbrMetallicRoughness", {})
        pbr["baseColorTexture"] = {"index": tex_cache[key]}

    write_glb(Path(args.output), gltf, bytes(blob))
    print(f"pack: {args.input} -> {args.output} (packed {packed_count}/{len(mats)} textures)")


def strip_embedded_images_and_compact(gltf: dict, bin_blob: bytes):
    # Remove image/texture references from materials & top-level tables,
    # then rebuild bufferViews + BIN tightly with only referenced views.
    for mat in gltf.get("materials", []):
        if "name" in mat:
            mat["name"] = strip_blender_suffix(mat["name"]).replace("\\", "/").lower()
        pbr = mat.get("pbrMetallicRoughness")
        if isinstance(pbr, dict):
            pbr.pop("baseColorTexture", None)
            pbr.pop("metallicRoughnessTexture", None)
        for k in ("normalTexture", "occlusionTexture", "emissiveTexture"):
            mat.pop(k, None)

    gltf.pop("images", None)
    gltf.pop("textures", None)
    gltf.pop("samplers", None)

    old_bvs = gltf.get("bufferViews", [])
    accs = gltf.get("accessors", [])
    used_bvs = []
    bv_remap = {}
    for acc in accs:
        if "bufferView" in acc:
            old_i = acc["bufferView"]
            if old_i not in bv_remap:
                bv_remap[old_i] = len(used_bvs)
                used_bvs.append(old_i)
            acc["bufferView"] = bv_remap[old_i]
        sparse = acc.get("sparse")
        if isinstance(sparse, dict):
            for sub in ("indices", "values"):
                if sub in sparse and "bufferView" in sparse[sub]:
                    old_i = sparse[sub]["bufferView"]
                    if old_i not in bv_remap:
                        bv_remap[old_i] = len(used_bvs)
                        used_bvs.append(old_i)
                    sparse[sub]["bufferView"] = bv_remap[old_i]

    new_bvs = []
    new_blob = bytearray()
    for old_i in used_bvs:
        bv = dict(old_bvs[old_i])
        off = bv.get("byteOffset", 0)
        length = bv["byteLength"]
        while len(new_blob) & 3:
            new_blob.append(0)
        bv["byteOffset"] = len(new_blob)
        bv["buffer"] = 0
        new_blob += bin_blob[off:off + length]
        new_bvs.append(bv)

    gltf["bufferViews"] = new_bvs
    if new_blob:
        gltf["buffers"] = [{"byteLength": len(new_blob)}]
    else:
        gltf.pop("buffers", None)
    return gltf, bytes(new_blob)


def transplant_df3_extras(gltf: dict, ref_gltf: dict):
    # Map reference node name -> extras, and material name -> extras fallback.
    ref_nodes = ref_gltf.get("nodes", [])
    ref_meshes = ref_gltf.get("meshes", [])
    ref_mats = ref_gltf.get("materials", [])

    by_name = {}
    by_mat = {}
    for nd in ref_nodes:
        ex = nd.get("extras")
        if not isinstance(ex, dict):
            continue
        df3_ex = {k: v for k, v in ex.items() if k.startswith("df3_")}
        if not df3_ex:
            continue
        nm = strip_blender_suffix(nd.get("name", ""))
        if nm:
            by_name[nm] = df3_ex
        mi = nd.get("mesh")
        if mi is not None and 0 <= mi < len(ref_meshes):
            prims = ref_meshes[mi].get("primitives", [])
            if prims and "material" in prims[0]:
                mat_idx = prims[0]["material"]
                if 0 <= mat_idx < len(ref_mats):
                    mn = strip_blender_suffix(ref_mats[mat_idx].get("name", "")).lower()
                    if mn and mn not in by_mat:
                        by_mat[mn] = df3_ex

    meshes = gltf.get("meshes", [])
    mats = gltf.get("materials", [])
    restored = 0
    for nd in gltf.get("nodes", []):
        if "mesh" not in nd:
            continue
        cur = nd.get("extras")
        if isinstance(cur, dict) and any(k.startswith("df3_") for k in cur):
            # Clean any stale lightmapNum if UV1 was freshly regenerated without explicit pages.
            continue
        nm = strip_blender_suffix(nd.get("name", ""))
        src_ex = by_name.get(nm)
        if src_ex is None:
            mi = nd["mesh"]
            if 0 <= mi < len(meshes):
                prims = meshes[mi].get("primitives", [])
                if prims and "material" in prims[0]:
                    mat_idx = prims[0]["material"]
                    if 0 <= mat_idx < len(mats):
                        mn = strip_blender_suffix(mats[mat_idx].get("name", "")).lower()
                        src_ex = by_mat.get(mn)
        if src_ex:
            merged = dict(cur) if isinstance(cur, dict) else {}
            for k, v in src_ex.items():
                if k not in merged:
                    merged[k] = v
            nd["extras"] = merged
            restored += 1
    return restored


def cmd_unpack(args):
    gltf, bin_blob = read_glb(Path(args.input))
    gltf, bin_blob = strip_embedded_images_and_compact(gltf, bin_blob)
    restored = 0
    if args.ref:
        ref_gltf, _ = read_glb(Path(args.ref))
        restored = transplant_df3_extras(gltf, ref_gltf)
    write_glb(Path(args.output), gltf, bin_blob)
    print(f"unpack: {args.input} -> {args.output} (restored extras on {restored} nodes)")


BLENDER_CLEAN_UV_SCRIPT = r'''
import bpy
import bmesh
import json
import math
import struct
import mathutils
import sys

argv = sys.argv
argv = argv[argv.index("--") + 1:] if "--" in argv else []
in_glb, out_glb, cfg_json = argv[0], argv[1], argv[2]
with open(cfg_json, "r", encoding="utf-8") as f:
    cfg = json.load(f)

# Preserve raw KHR_lights_punctual intensities across Blender's glTF importer
# (Blender converts glTF candelas to Watts on import by dividing by ~54.35,
# while our exporter uses RAW mode which would otherwise compound that drop!).
orig_light_by_name = {}
orig_light_by_idx = []
try:
    with open(in_glb, "rb") as gf:
        hdr = gf.read(20)
        if len(hdr) == 20 and hdr[:4] == b"glTF":
            jlen = struct.unpack_from("<I", hdr, 12)[0]
            jraw = gf.read(jlen).decode("utf-8", errors="ignore")
            jgltf = json.loads(jraw)
            for lt in jgltf.get("extensions", {}).get("KHR_lights_punctual", {}).get("lights", []):
                inten = float(lt.get("intensity", 1.0))
                orig_light_by_idx.append(inten)
                nm = lt.get("name", "")
                if nm:
                    orig_light_by_name[nm] = inten
except Exception:
    pass

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=in_glb)

for li, ldata in enumerate(bpy.data.lights):
    if ldata.name in orig_light_by_name:
        ldata.energy = orig_light_by_name[ldata.name]
    elif li < len(orig_light_by_idx):
        ldata.energy = orig_light_by_idx[li]

skip_mats = set(m.lower() for m in cfg.get("skip_uv_mats", []))
weld_dist = float(cfg.get("weld_distance_m", 0.001))
angle_limit = math.radians(float(cfg.get("uv_angle_deg", 66.0)))
island_margin = float(cfg.get("uv_margin", 0.02))
unwrap_uv1 = bool(cfg.get("unwrap_uv1", True))
chunk_m = float(cfg.get("lm_chunk_m", 55.0))

cleaned = 0
unwrapped = 0
split_chunks = 0

# Split huge static world meshes (e.g. 250m terrain) into spatial XY cells before UV1 unwrap
# so each cell gets its own lightmap page instead of stretching one 256x256 map over 300m.
if unwrap_uv1 and chunk_m > 0.0:
    orig_objs = [o for o in bpy.context.scene.objects if o.type == "MESH" and o.data is not None]
    for obj in orig_objs:
        me = obj.data
        if len(me.polygons) < 8:
            continue
        mat_names = [m.name.lower() for m in me.materials if m is not None]
        if any(any(sm in mn for sm in skip_mats) for mn in mat_names):
            continue
        # Skip brush submodels (df3_model > 0)
        if obj.get("df3_model", 0) not in (0, None):
            continue
        xs = [v.co.x for v in me.vertices]
        ys = [v.co.y for v in me.vertices]
        span_x = max(xs) - min(xs)
        span_y = max(ys) - min(ys)
        if span_x <= chunk_m and span_y <= chunk_m:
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

        # Build one clean mesh object per spatial cell, preserving materials and df3_* extras.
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

for obj in list(bpy.context.scene.objects):
    if obj.type != "MESH" or obj.data is None:
        continue
    me = obj.data
    if len(me.polygons) == 0:
        continue

    # Check material names on this mesh to decide whether to skip UV1 (sky/water).
    mat_names = [m.name.lower() for m in me.materials if m is not None]
    skip_uv = any(any(sm in mn for sm in skip_mats) for mn in mat_names)

    # Weld duplicate seam vertices & drop degenerate faces via bmesh.
    bm = bmesh.new()
    bm.from_mesh(me)
    if weld_dist > 0.0:
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=weld_dist)
    bmesh.ops.dissolve_degenerate(bm, dist=1e-5, edges=bm.edges)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    me.update()
    cleaned += 1

    # Ensure UV0 exists and create clean UV1 (TEXCOORD_1) via Smart UV Project on static world geometry only
    # (inline brush submodels df3_model > 0 are lit via HDR lightgrid, never lightmap UV1).
    is_submodel = obj.get("df3_model", 0) not in (0, None)
    if unwrap_uv1 and not skip_uv and not is_submodel and len(me.polygons) > 0:
        if len(me.uv_layers) == 0:
            me.uv_layers.new(name="UVMap")
        while len(me.uv_layers) > 1:
            me.uv_layers.remove(me.uv_layers[-1])
        uv1 = me.uv_layers.new(name="UVMap_LM")
        me.uv_layers.active = uv1
        me.uv_layers.active_index = 1

        bpy.ops.object.select_all(action="DESELECT")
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
        unwrapped += 1

# Author optional lights directly in Blender (exported via KHR_lights_punctual!).
# Input coordinates in cfg["lights"] are in DF3 engine units (+X fwd, +Y left, +Z up).
# glTF mapping used by DF3 glb_io.cpp: glTF(x, y, z) = DF3(y, z, x) * 0.0254.
# Blender's glTF importer/exporter maps Blender(X, Y, Z) <-> glTF(X, Z, -Y), so:
#   Blender_pos = (DF3_y * s, -DF3_x * s, DF3_z * s)
#   Blender_dir = (DF3_dy,    -DF3_dx,    DF3_dz)
s = 0.0254
lights_added = 0
for lt in cfg.get("lights", []):
    ltype = lt.get("type", "point").upper()
    btype = {"DIRECTIONAL": "SUN", "SUN": "SUN", "POINT": "POINT", "SPOT": "SPOT"}.get(ltype, "POINT")
    name = lt.get("name", f"DF3Light_{lights_added}")
    ldata = bpy.data.lights.new(name=name, type=btype)
    col = lt.get("color", [1.0, 1.0, 1.0])
    ldata.color = (float(col[0]), float(col[1]), float(col[2]))
    intensity = float(lt.get("intensity", 1.0))
    # With export_import_convert_lighting_mode="RAW", Blender exports
    # ldata.energy verbatim as glTF KHR_lights_punctual intensity (no 683 lm/W scaling).
    ldata.energy = intensity
    if btype in ("POINT", "SPOT") and float(lt.get("range", 0.0)) > 0.0:
        ldata.use_custom_distance = True
        ldata.cutoff_distance = float(lt["range"]) * s
    if btype == "SPOT":
        ldata.spot_size = math.radians(float(lt.get("outer_deg", 60.0)))
        inner_deg = float(lt.get("inner_deg", 30.0))
        outer_deg = max(1.0, float(lt.get("outer_deg", 60.0)))
        ldata.spot_blend = max(0.0, min(1.0, 1.0 - inner_deg / outer_deg))

    lobj = bpy.data.objects.new(name=name, object_data=ldata)
    bpy.context.collection.objects.link(lobj)

    pos = lt.get("position", [0.0, 0.0, 0.0])
    lobj.location = (float(pos[1]) * s, -float(pos[0]) * s, float(pos[2]) * s)

    if btype in ("SUN", "SPOT") and "direction" in lt:
        d = lt["direction"]
        bdir = mathutils.Vector((float(d[1]), -float(d[0]), float(d[2])))
        if bdir.length > 1e-6:
            bdir.normalize()
            # Blender lights emit along local -Z.
            lobj.rotation_mode = "QUATERNION"
            lobj.rotation_quaternion = bdir.to_track_quat("-Z", "Y")
    lights_added += 1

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
print(f"blender clean-uv: cleaned={cleaned} unwrapped_uv1={unwrapped} split_chunks={split_chunks} lights={lights_added}")
'''


def wsl_to_win(path: Path) -> str:
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


def cmd_clean_uv(args):
    blender = Path(args.blender)
    if not blender.is_file():
        raise FileNotFoundError(f"Blender executable not found: {blender}")

    stage_root = Path(args.stage_dir)
    stage_root.mkdir(parents=True, exist_ok=True)
    job_dir = Path(tempfile.mkdtemp(prefix=f"job_{os.getpid()}_", dir=str(stage_root)))
    try:
        in_stage = job_dir / "in.glb"
        out_stage = job_dir / "out.glb"
        script_stage = job_dir / "run.py"
        cfg_stage = job_dir / "cfg.json"

        shutil.copy2(args.input, in_stage)
        script_stage.write_text(BLENDER_CLEAN_UV_SCRIPT, encoding="utf-8")

        lights = []
        if args.lights_json:
            lights = json.loads(Path(args.lights_json).read_text(encoding="utf-8"))
            if isinstance(lights, dict) and "lights" in lights:
                lights = lights["lights"]

        skip_mats = [s.strip() for s in args.skip_uv_mats.split(",") if s.strip()]
        cfg = {
            "weld_distance_m": args.weld_distance,
            "uv_angle_deg": args.uv_angle,
            "uv_margin": args.uv_margin,
            "unwrap_uv1": not args.no_uv1,
            "lm_chunk_m": args.lm_chunk_m,
            "skip_uv_mats": skip_mats,
            "lights": lights,
        }
        cfg_stage.write_text(json.dumps(cfg, indent=2), encoding="utf-8")

        cmd = [
            str(blender),
            "--background",
            "--factory-startup",
            "--python-exit-code", "1",
            "--python", wsl_to_win(script_stage),
            "--",
            wsl_to_win(in_stage),
            wsl_to_win(out_stage),
            wsl_to_win(cfg_stage),
        ]
        res = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True)
        for line in res.stdout.splitlines():
            if "blender clean-uv:" in line or "Error" in line:
                print(line)
        if res.returncode != 0 or not out_stage.is_file():
            sys.stderr.write(res.stdout[-2000:] + "\n" + res.stderr[-2000:] + "\n")
            raise RuntimeError(f"Blender failed (rc={res.returncode})")

        gltf, bin_blob = read_glb(out_stage)
        gltf, bin_blob = strip_embedded_images_and_compact(gltf, bin_blob)
        ref_gltf, _ = read_glb(Path(args.input))
        restored = transplant_df3_extras(gltf, ref_gltf)
        write_glb(Path(args.output), gltf, bin_blob)
        print(f"clean-uv: wrote {args.output} (restored df3 extras on {restored} nodes)")
    finally:
        shutil.rmtree(job_dir, ignore_errors=True)


def cmd_build_model(args):
    in_path = Path(args.input)
    out_dfo = Path(args.output)
    conv = Path(args.convert)
    if not conv.is_file():
        raise FileNotFoundError(f"df3convert executable not found: {conv}")

    gltf, bin_blob = read_glb(in_path)
    gltf, bin_blob = strip_embedded_images_and_compact(gltf, bin_blob)

    clean_glb = Path(args.save_glb) if args.save_glb else out_dfo.with_suffix(".glb")
    write_glb(clean_glb, gltf, bin_blob)
    print(f"build-model: cleaned GLB -> {clean_glb} ({clean_glb.stat().st_size:,} B, mats={len(gltf.get('materials', []))}, skins={len(gltf.get('skins', []))}, anims={len(gltf.get('animations', []))})")

    out_dfo.parent.mkdir(parents=True, exist_ok=True)
    cmd = [str(conv), "model", "--in", str(clean_glb), "--out", str(out_dfo)]
    if args.no_auto_lods:
        cmd.append("--no-auto-lods")
    if args.clip_out_dir:
        cmd.extend(["--clip-out-dir", args.clip_out_dir])
    subprocess.run(cmd, check=True)
    subprocess.run([str(conv), "dfo-inspect", str(out_dfo)], check=True)
    clip_dfo = out_dfo.with_suffix(".clip.dfo")
    if clip_dfo.is_file():
        subprocess.run([str(conv), "dfo-inspect", str(clip_dfo)], check=True)


def main():
    ap = argparse.ArgumentParser(description="DF3 Blender 5.2 glTF bridge")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_ins = sub.add_parser("inspect", help="Inspect GLB meshes, UVs, and KHR_lights_punctual")
    p_ins.add_argument("input")
    p_ins.set_defaults(func=cmd_inspect)

    p_pack = sub.add_parser("pack", help="Embed PNG textures from data/ for Blender editing")
    p_pack.add_argument("input")
    p_pack.add_argument("output")
    p_pack.add_argument("--data-dir", default="data")
    p_pack.add_argument("--game", default="ef2")
    p_pack.set_defaults(func=cmd_pack)

    p_unp = sub.add_parser("unpack", help="Strip embedded PNGs & clean material suffixes after Blender export")
    p_unp.add_argument("input")
    p_unp.add_argument("output")
    p_unp.add_argument("--ref", default="", help="Original scene.glb to transplant df3_* extras from")
    p_unp.set_defaults(func=cmd_unpack)

    p_cuv = sub.add_parser("clean-uv", help="Headless Blender 5.2 mesh cleanup, UV1 unwrap, and light authoring")
    p_cuv.add_argument("input")
    p_cuv.add_argument("output")
    p_cuv.add_argument("--blender", default=DEFAULT_BLENDER)
    p_cuv.add_argument("--stage-dir", default=DEFAULT_STAGE_ROOT)
    p_cuv.add_argument("--weld-distance", type=float, default=0.001, help="Weld distance in metres (default 1mm)")
    p_cuv.add_argument("--uv-angle", type=float, default=66.0, help="Smart UV Project angle limit in degrees")
    p_cuv.add_argument("--uv-margin", type=float, default=0.02, help="Smart UV Project island margin")
    p_cuv.add_argument("--lm-chunk-m", type=float, default=55.0, help="Split static meshes wider than this (metres) before UV1 unwrap (0 disables)")
    p_cuv.add_argument("--no-uv1", action="store_true")
    p_cuv.add_argument("--skip-uv-mats", default="skies/,water_,lakewater,wfall,caulk_water")
    p_cuv.add_argument("--lights-json", default="")
    p_cuv.set_defaults(func=cmd_clean_uv)

    p_bm = sub.add_parser("build-model", help="Clean Blender model GLB, compile .dfo (+ .clip.dfo), and inspect")
    p_bm.add_argument("input", help="Edited GLB from Blender")
    p_bm.add_argument("output", help="Destination .dfo path")
    p_bm.add_argument("--save-glb", default="", help="Optional path for clean stripped .glb (default: beside output .dfo)")
    p_bm.add_argument("--convert", default="/home/ivan/eliteforcebuild/df3convert")
    p_bm.add_argument("--clip-out-dir", default="")
    p_bm.add_argument("--no-auto-lods", action="store_true")
    p_bm.set_defaults(func=cmd_build_model)

    rt_script = Path(__file__).resolve().parent / "rig" / "retarget_df3_clips.py"
    if rt_script.is_file():
        p_rt = sub.add_parser("retarget-clips", help="Headless Blender 5.2 batch clip retargeter (_humanoid -> df3_humanoid)")
        sys.path.insert(0, str(rt_script.parent))
        import retarget_df3_clips as _rt_mod
        _rt_mod.add_arguments(p_rt)
        p_rt.set_defaults(func=_rt_mod.run_retarget)

    args = ap.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
