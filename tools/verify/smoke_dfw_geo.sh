#!/usr/bin/env bash
# Live --null-gpu EVO-01 verification for GEO-02 (offline normal welding) and
# GEO-09 (separation of collision.glb/COLL from scene.glb/GEOM).
#
# Runs three short --null-gpu walks on a zero-brush native .dfw map compiled by
# df3convert from level/src/dfwgeo/ (collision strictly from collision.glb +
# patches.src):
#   A) Baseline: scene.glb floor + beveled 30-deg seam, --patch-mode compat --weld-angle 0.
#      Player walks +X and stops at the collision.glb wall at x=160 (org.x ~ 145).
#   B) Render-only edit: adds a huge visual wall across the corridor at x=64 in
#      scene.glb, switches render patches to --patch-mode adaptive, enables
#      --weld-angle 45 (welded > 0, geometryHash changes), leaves COLL untouched.
#      Player passes straight through x=64 and produces the EXACT same movetrace
#      trajectory as A (EVO-01).
#   C) Control (proves the lane catches real collision changes): adds the x=64
#      wall to collision.glb too, recompiles, and asserts the player now stops
#      before x=64 (org.x <= 55).
#
# Usage: smoke_dfw_geo.sh <build dir>
set -euo pipefail

BUILD="${1:?usage: smoke_dfw_geo.sh <build dir>}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ARCH="$(uname -m)"

ENGINE="$BUILD/df3.$ARCH"
GAME="$BUILD/src/game/ja/jagame$ARCH.so"
CONVERT="$BUILD/df3convert"

[ -f "$ENGINE" ] || { echo "FAIL: not built: $ENGINE" >&2; exit 2; }
[ -f "$CONVERT" ] || { echo "FAIL: not built: $CONVERT" >&2; exit 2; }

WORK="$(mktemp -d "${DF3_SMOKE_RUN_ROOT:-${TMPDIR:-/tmp}}/df3-dfwgeo-XXXXXX")"
cleanup() {
    if [ "${DF3_SMOKE_KEEP_RUN:-0}" = "1" ]; then
        echo "  run directory kept: $WORK"
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

RUN="$WORK/run"
SRC="$WORK/src"
mkdir -p "$RUN/assets/fonts" "$RUN/data/ja/level" "$RUN/user" "$RUN/xdg" "$SRC"

cp -r "$HERE/fixtures/game/." "$RUN/data/ja/"
cp "$HERE/fixtures/game/fonts/"* "$RUN/assets/fonts/"
cp "$ROOT/games/ja"/*.dfscript "$RUN/data/ja/"
python3 "$HERE/make_item_tables.py" --game ja --out "$RUN/data/ja/ext_data" >/dev/null
cp "$ENGINE" "$RUN/"
[ -f "$GAME" ] && cp "$GAME" "$RUN/"

PAK="${DF3_SMOKE_PAK:-$BUILD/assets/shaders.pak}"
if [ -f "$PAK" ]; then
    cp "$PAK" "$RUN/assets/shaders.pak"
else
    python3 "$ROOT/tools/shadergen/shadergen.py" build --out "$WORK/spv" >/dev/null
    python3 "$ROOT/tools/shadergen/shadergen.py" pack --spv-dir "$WORK/spv" \
        --out "$RUN/assets/shaders.pak" >/dev/null
fi
python3 "$ROOT/tools/package/manifest.py" "$RUN/assets" >/dev/null

# Generator for level/src/dfwgeo/ (level.src, entities.src, patches.src, scene.glb, collision.glb).
cat > "$WORK/gen_level.py" <<'PY'
import json
import math
import os
import struct
import sys

K_METRES_PER_UNIT = 0.0254

def q3_to_gltf_pos(p):
    # Inverse of GltfPosToQ3: (x, y, z) -> (y, z, x) * 0.0254
    return (p[1] * K_METRES_PER_UNIT, p[2] * K_METRES_PER_UNIT, p[0] * K_METRES_PER_UNIT)

def q3_to_gltf_dir(d):
    return (d[1], d[2], d[0])

def write_glb(path, meshes):
    bin_buf = bytearray()
    bvs = []
    accs = []
    js_meshes = []
    js_nodes = []

    def pad4(buf):
        while len(buf) & 3:
            buf.append(0)

    def add_vec3(vals, with_minmax):
        pad4(bin_buf)
        off = len(bin_buf)
        for v in vals:
            bin_buf.extend(struct.pack("<fff", v[0], v[1], v[2]))
        bv = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(vals) * 12, "target": 34962})
        acc = {"bufferView": bv, "componentType": 5126, "count": len(vals), "type": "VEC3"}
        if with_minmax:
            acc["min"] = [min(v[i] for v in vals) for i in range(3)]
            acc["max"] = [max(v[i] for v in vals) for i in range(3)]
        idx = len(accs)
        accs.append(acc)
        return idx

    def add_indices(indices):
        pad4(bin_buf)
        off = len(bin_buf)
        for i in indices:
            bin_buf.extend(struct.pack("<I", i))
        bv = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(indices) * 4, "target": 34963})
        idx = len(accs)
        accs.append({"bufferView": bv, "componentType": 5125, "count": len(indices), "type": "SCALAR"})
        return idx

    for mi, (name, q3_pos, q3_nrm, q3_idx) in enumerate(meshes):
        g_pos = [q3_to_gltf_pos(p) for p in q3_pos]
        g_nrm = [q3_to_gltf_dir(n) for n in q3_nrm]
        # Reverse winding CW -> CCW
        g_idx = []
        for t in range(0, len(q3_idx), 3):
            g_idx.extend([q3_idx[t], q3_idx[t + 2], q3_idx[t + 1]])
        ap = add_vec3(g_pos, True)
        an = add_vec3(g_nrm, False)
        ai = add_indices(g_idx)
        js_meshes.append({
            "name": name,
            "primitives": [{"attributes": {"POSITION": ap, "NORMAL": an}, "indices": ai, "material": 0}],
        })
        js_nodes.append({"name": name, "mesh": mi})

    pad4(bin_buf)
    doc = {
        "asset": {"version": "2.0", "generator": "smoke_dfw_geo"},
        "scene": 0,
        "scenes": [{"nodes": list(range(len(js_nodes)))}],
        "nodes": js_nodes,
        "meshes": js_meshes,
        "materials": [{"name": "textures/common/caulk"}],
        "buffers": [{"byteLength": len(bin_buf)}],
        "bufferViews": bvs,
        "accessors": accs,
    }
    js_bytes = json.dumps(doc, separators=(",", ":")).encode("ascii")
    while len(js_bytes) & 3:
        js_bytes += b" "
    total = 12 + 8 + len(js_bytes) + 8 + len(bin_buf)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total))
        f.write(struct.pack("<II", len(js_bytes), 0x4E4F534A))
        f.write(js_bytes)
        f.write(struct.pack("<II", len(bin_buf), 0x004E4942))
        f.write(bin_buf)

def quad(p0, p1, p2, p3, n):
    return [p0, p1, p2, p3], [n, n, n, n], [0, 1, 2, 0, 2, 3]

def make_level(src_dir, add_visual_wall, add_col_wall):
    with open(os.path.join(src_dir, "level.src"), "w") as f:
        f.write("df3_level 1\n")
        f.write("nav_checksum 3735928559\n")
        f.write("grid_size 64 64 128\n")
        f.write("ambient 0.5 0.5 0.5 1\n")
        f.write("global_fog -1\n")
        f.write("area_count 1\n")
        f.write('material "textures/common/caulk" 0 1\n')
        f.write("area_cell -512 -512 -128 512 512 256 0 0\n")

    with open(os.path.join(src_dir, "entities.src"), "w") as f:
        f.write('{\n"classname" "worldspawn"\n}\n')
        f.write('{\n"classname" "info_player_start"\n"origin" "0 0 32"\n"angle" "0"\n}\n')

    # Side curved patch outside the walk corridor (tests patch mode decoupling).
    with open(os.path.join(src_dir, "patches.src"), "w") as f:
        f.write("df3_patches 1\n")
        f.write("patch 3 3 0 0 0 0 0 1 -1 -3 -3 -3 -3 255 255 255 255 255 255 255 255\n")
        for iy, y in enumerate([160.0, 200.0, 240.0]):
            for ix, x in enumerate([0.0, 64.0, 128.0]):
                z = (32.0 if ix == 1 else 0.0) + (16.0 if iy == 1 else 0.0)
                f.write(f"v {x} {y} {z} 0 0 1 {ix} {iy} 0 0 0 0 255 255 255 255\n")
        f.write("end\n")

    # Render scene.glb: floor + 30-deg bevel seam (so --weld-angle 45 welds normals).
    rad30 = math.radians(30.0)
    f_p, f_n, f_i = quad((-256, -256, 0), (512, -256, 0), (512, 256, 0), (-256, 256, 0), (0, 0, 1))
    b1_p, b1_n, b1_i = quad((0, -160, 0), (64, -160, 0), (64, -96, 0), (0, -96, 0), (0, 0, 1))
    b2_p, b2_n, b2_i = quad(
        (64, -160, 0),
        (64 + 64 * math.cos(rad30), -160, -64 * math.sin(rad30)),
        (64 + 64 * math.cos(rad30), -96, -64 * math.sin(rad30)),
        (64, -96, 0),
        (math.sin(rad30), 0, math.cos(rad30)),
    )
    scene_meshes = [
        ("floor_vis", f_p, f_n, f_i),
        ("bevel_a", b1_p, b1_n, b1_i),
        ("bevel_b", b2_p, b2_n, b2_i),
    ]
    if add_visual_wall:
        vw_p, vw_n, vw_i = quad((64, -256, 0), (64, -256, 192), (64, 256, 192), (64, 256, 0), (-1, 0, 0))
        scene_meshes.append(("visual_blocker_x64", vw_p, vw_n, vw_i))
    write_glb(os.path.join(src_dir, "scene.glb"), scene_meshes)

    # Collision collision.glb (0 brushes!): floor at z=0 + far wall at x=160.
    cw_p, cw_n, cw_i = quad((160, -256, 0), (160, -256, 192), (160, 256, 192), (160, 256, 0), (-1, 0, 0))
    col_meshes = [
        ("col_floor", f_p, f_n, f_i),
        ("col_wall_x160", cw_p, cw_n, cw_i),
    ]
    if add_col_wall:
        c64_p, c64_n, c64_i = quad((64, -256, 0), (64, -256, 192), (64, 256, 192), (64, 256, 0), (-1, 0, 0))
        col_meshes.append(("col_wall_x64", c64_p, c64_n, c64_i))
    write_glb(os.path.join(src_dir, "collision.glb"), col_meshes)

make_level(sys.argv[1], sys.argv[2] == "1", sys.argv[3] == "1")
PY

cat > "$RUN/data/ja/walk.cfg" <<'CFG'
fixedtime 33
setviewpos 0 0 57 0
wait 5
g_moveTrace 1
+forward
wait 300
-forward
wait 5
g_moveTrace 0
viewpos
quit
CFG

run_walk() {
    local tag="$1"
    local jmode="$2"
    local log="$WORK/run_${tag}.log"
    if [ "$jmode" != "2" ]; then
        rm -rf "$RUN/user"/*
    fi
    set +e
    ( cd "$RUN" && env -u DISPLAY XDG_RUNTIME_DIR="$RUN/xdg" \
        VK_ICD_FILENAMES=/nonexistent/null-gpu-forbids-vulkan \
        SDL_AUDIODRIVER=dummy \
        timeout -k 10 60 "./df3.$ARCH" --null-gpu \
            +set fs_basepath "$RUN" +set fs_homepath "$RUN/user" \
            +set journal "$jmode" \
            +set s_initsound 0 +set com_errorDialog 0 +set con_notifytime 0 \
            +set g_char_model df3 \
            +set g_char_skin_head model_default +set g_char_skin_torso model_default +set g_char_skin_legs model_default \
            +set com_game ja +set devMode 1 +set com_maxfps -1 \
            +devmap dfwgeo +exec walk.cfg ) > "$log" 2>&1
    local rc=$?
    set -e
    if [ "$rc" -ne 0 ]; then
        tail -n 30 "$log" >&2
        echo "FAIL: run $tag exited $rc" >&2
        exit 1
    fi
    grep -q "CM_LoadMap: loaded level/dfwgeo.dfw" "$log" || {
        tail -n 30 "$log" >&2
        echo "FAIL: run $tag did not load level/dfwgeo.dfw in CM_LoadMap" >&2
        exit 1
    }
    grep -q "R_LoadWorldMap: loaded level/dfwgeo.dfw" "$log" || {
        tail -n 30 "$log" >&2
        echo "FAIL: run $tag did not load level/dfwgeo.dfw in R_LoadWorldMap" >&2
        exit 1
    }
    awk '/movetrace /{ for (i=1; i<=NF; i++) if (substr($i,1,4)=="org=") print $i, $(i+1), $(i+2) }' "$log" \
        > "$WORK/trace_${tag}.txt"
    local n
    n="$(wc -l < "$WORK/trace_${tag}.txt")"
    if [ "$n" -lt 10 ]; then
        tail -n 30 "$log" >&2
        echo "FAIL: run $tag produced only $n movetrace samples" >&2
        exit 1
    fi
}

last_x() {
    tail -n 1 "$WORK/trace_${1}.txt" | awk '{ sub(/^org=/, "", $1); print $1 }'
}

# --- Run A: baseline (compat patches, weld off, no visual blocker; record EVO-01 tape) ---
python3 "$WORK/gen_level.py" "$SRC" 0 0
OUT_A="$("$CONVERT" level --in "$SRC" --out "$RUN/data/ja/level/dfwgeo.dfw" --patch-mode compat --weld-angle 0)"
echo "A: $OUT_A"
HASH_A="$(printf '%s\n' "$OUT_A" | sed -n 's/.*hash=\([0-9a-f][0-9a-f]*\).*/\1/p')"
run_walk A 1
X_A="$(last_x A)"
echo "A: final org.x = $X_A ($(wc -l < "$WORK/trace_A.txt") samples, journal recorded)"
awk -v x="$X_A" 'BEGIN { exit !(x > 135 && x < 150) }' || {
    echo "FAIL: baseline walk did not reach x=160 collision.glb wall (got org.x=$X_A)" >&2
    exit 1
}

# --- Run B: render-only edit (visual wall at x=64 + adaptive patches + 45-deg weld; replay A's tape) ---
python3 "$WORK/gen_level.py" "$SRC" 1 0
OUT_B="$("$CONVERT" level --in "$SRC" --out "$RUN/data/ja/level/dfwgeo.dfw" --patch-mode adaptive --weld-angle 45)"
echo "B: $OUT_B"
HASH_B="$(printf '%s\n' "$OUT_B" | sed -n 's/.*hash=\([0-9a-f][0-9a-f]*\).*/\1/p')"
WELDED_B="$(printf '%s\n' "$OUT_B" | sed -n 's/.*welded=\([0-9][0-9]*\).*/\1/p')"
[ -n "$HASH_A" ] && [ -n "$HASH_B" ] && [ "$HASH_A" != "$HASH_B" ] || {
    echo "FAIL: geometryHash did not change between A ($HASH_A) and B ($HASH_B)" >&2
    exit 1
}
[ -n "$WELDED_B" ] && [ "$WELDED_B" -gt 0 ] || {
    echo "FAIL: GEO-02 expected welded > 0 in run B (got '${WELDED_B:-none}')" >&2
    exit 1
}
run_walk B 2
X_B="$(last_x B)"
echo "B: final org.x = $X_B ($(wc -l < "$WORK/trace_B.txt") samples, journal replayed)"
if ! diff -u "$WORK/trace_A.txt" "$WORK/trace_B.txt"; then
    echo "FAIL: EVO-01 trajectory changed after render-only scene.glb/patch-mode/weld edit" >&2
    exit 1
fi
echo "B: EVO-01 journal replay + movetrace bit-identical to A across visual blocker + adaptive patches + normal weld"

# --- Run C: control (add x=64 wall to collision.glb; player MUST stop before x=64) ---
python3 "$WORK/gen_level.py" "$SRC" 1 1
OUT_C="$("$CONVERT" level --in "$SRC" --out "$RUN/data/ja/level/dfwgeo.dfw" --patch-mode adaptive --weld-angle 45)"
echo "C: $OUT_C"
run_walk C 0
X_C="$(last_x C)"
echo "C: final org.x = $X_C (control collision.glb wall at x=64)"
awk -v x="$X_C" 'BEGIN { exit !(x > 35 && x <= 55) }' || {
    echo "FAIL: control collision.glb wall at x=64 did not stop player (got org.x=$X_C)" >&2
    exit 1
}

echo "smoke_dfw_geo: PASS (A/B org.x=$X_A identical, C control org.x=$X_C, welded=$WELDED_B)"
