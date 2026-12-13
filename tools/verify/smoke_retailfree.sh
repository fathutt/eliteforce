#!/usr/bin/env bash
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================
# PIL-03: 100% RETAIL-FREE end-to-end verification (zero .pk3 at runtime).
#
# Mode 1 (default, self-contained CI lane under --null-gpu, ~2s):
#   bash tools/verify/smoke_retailfree.sh <build dir>
#   Compiles a native .dfw + Recast .dfnav via df3convert, stages a .dfo 2.0
#   character, singular model/players/*/animevents.cfg, template/npcs/*.dfscript,
#   text/en/*.def, singular effect/*.efx, script/*.dfscript, sound/sound.txt
#   (EFX reverb) + WAV, and verifies full load + script + audio + save/load
#   with fs_cdpath="" and 0 .pk3 files.
#
# Mode 2 (live yavin1b against data/, supports --null-gpu or lavapipe+validation):
#   bash tools/verify/smoke_retailfree.sh <build dir> --yavin1b <data dir>
#   Set DF3_SMOKE_NULL_GPU=0 to run under Xvfb + Vulkan lavapipe + validation
#   and capture control screenshots into $DF3_PILOT_SHOTS_DIR (optional).
set -euo pipefail

BUILD="${1:?usage: smoke_retailfree.sh <build dir> [--yavin1b <data dir>]}"
shift
MODE="fixture"
DATA_DIR=""
if [ "${1:-}" = "--yavin1b" ]; then
    MODE="yavin1b"
    DATA_DIR="${2:?usage: smoke_retailfree.sh <build dir> --yavin1b <data dir>}"
fi

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ARCH="$(uname -m)"

ENGINE="$BUILD/df3.$ARCH"
GAME="$BUILD/src/game/ja/jagame$ARCH.so"
CONVERT="$BUILD/df3convert"

[ -f "$ENGINE" ] || { echo "FAIL: not built: $ENGINE" >&2; exit 2; }
[ -f "$GAME" ]   || { echo "FAIL: not built: $GAME" >&2; exit 2; }
if [ "$MODE" = "fixture" ]; then
    [ -f "$CONVERT" ] || { echo "FAIL: not built: $CONVERT" >&2; exit 2; }
fi

WORK="$(mktemp -d "${DF3_SMOKE_RUN_ROOT:-${TMPDIR:-/tmp}}/df3-rf-XXXXXX")"
XVFB_PID=""
cleanup() {
    [ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null || true
    if [ "${DF3_SMOKE_KEEP_RUN:-0}" = "1" ]; then
        echo "  run directory kept: $WORK"
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

RUN="$WORK/run"
mkdir -p "$RUN/assets" "$RUN/user/ja" "$RUN/xdg"

cp -r "$ROOT/assets/." "$RUN/assets/"
PAK="${DF3_SMOKE_PAK:-$BUILD/assets/shaders.pak}"
if [ -f "$PAK" ]; then
    cp "$PAK" "$RUN/assets/shaders.pak"
else
    python3 "$ROOT/tools/shadergen/shadergen.py" build --out "$WORK/spv" >/dev/null
    python3 "$ROOT/tools/shadergen/shadergen.py" pack --spv-dir "$WORK/spv" \
        --out "$RUN/assets/shaders.pak" >/dev/null
fi
python3 "$ROOT/tools/package/manifest.py" "$RUN/assets" >/dev/null
cp "$ENGINE" "$RUN/"
cp "$GAME" "$RUN/"

SOUND_WAV="$RUN/sound.wav"
printf '[general]\ndrivers = wave\n[wave]\nfile = %s\n' "$SOUND_WAV" > "$RUN/alsoft.conf"

# Common check helper.
assert_log() {
    local pat="$1"
    local msg="$2"
    local log="$3"
    if ! grep -Eq "$pat" "$log"; then
        echo "FAIL: $msg" >&2
        tail -n 40 "$log" >&2
        exit 1
    fi
}

forbid_log() {
    local pat="$1"
    local msg="$2"
    local log="$3"
    if grep -Eq "$pat" "$log"; then
        echo "FAIL: $msg" >&2
        grep -En "$pat" "$log" | head -n 20 >&2
        exit 1
    fi
}

# =========================================================================
# Mode 1: self-contained CI e2e retail-free fixture
# =========================================================================
if [ "$MODE" = "fixture" ]; then
    SRC="$WORK/src"
    mkdir -p "$SRC" \
        "$RUN/data/ja/level" \
        "$RUN/data/ja/model/players/df3" \
        "$RUN/data/ja/template/npcs" \
        "$RUN/data/ja/text/en" \
        "$RUN/data/ja/effect" \
        "$RUN/data/ja/script" \
        "$RUN/data/ja/sound/df3" \
        "$RUN/data/ja/texture/df3"

    cp -r "$HERE/fixtures/game/." "$RUN/data/ja/"
    cp "$ROOT/games/ja"/*.dfscript "$RUN/data/ja/"
    python3 "$HERE/make_item_tables.py" --game ja --out "$RUN/data/ja/ext_data" >/dev/null

    # .dfo 2.0 character + singular animevents.cfg
    python3 "$HERE/make_test_dfo.py" character \
        "$RUN/data/ja/model/players/df3/model.dfo" >/dev/null
    cat > "$RUN/data/ja/model/players/df3/animevents.cfg" <<'AEV'
UPPEREVENTS
{
}
LOWEREVENTS
{
}
AEV

    # Native template/npcs/*.dfscript (FMT-09)
    cat > "$RUN/data/ja/template/npcs/df3_rf.dfscript" <<'NPC'
@version 1
@kind data

templates {
    df3_rf_bot {
        playerModel: df3
        saberColor: blue
        health: 100
    }
}
NPC

    # Native text/en/*.def (FMT-11)
    cat > "$RUN/data/ja/text/en/df3_rf.def" <<'TXT'
HELLO "Retail Free OK"
TXT

    # Native .dfm + PNG texture (MAT-03)
    python3 "$HERE/make_test_material.py" "$RUN/data/ja/texture/df3" >/dev/null

    # Singular effect/df3_rf.efx (FMT-10 / PIL-03)
    cat > "$RUN/data/ja/effect/df3_rf.efx" <<'EFX'
Particle
{
    life                100
    cullrange           0
    shaders
    [
        white
    ]
}
EFX

    # Sound zone with EFX reverb (SND-11) + real PCM WAV
    cat > "$RUN/data/ja/sound/sound.txt" <<'SND'
ambientSoundSets
{
    df3_rf_outdoor
    {
        reverb outdoor
        generalSet
        {
            volume 50
            minTime 100
            maxTime 200
            waves
            {
                sound/df3/df3_rf_beep.wav
            }
        }
    }
}
SND
    python3 - "$RUN/data/ja/sound/df3/df3_rf_beep.wav" <<'PY'
import math, struct, sys, wave
rate = 22050
n = rate // 5
with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    frames = bytearray()
    for i in range(n):
        v = int(12000 * math.sin(2.0 * math.pi * 440.0 * i / rate))
        frames.extend(struct.pack("<h", v))
    w.writeframes(bytes(frames))
PY

    # Native .dfscript level script (ICA-09)
    cat > "$RUN/data/ja/script/df3_rf_run.dfscript" <<'SCR'
@version 1
@kind script

df3_rf_run {
    on start {
        print("!DF3_RF_SCRIPT_OK");
        sound("CHAN_AUTO", "sound/df3/df3_rf_beep.wav");
    }
}
SCR

    # Generate native .dfw + .dfnav via df3convert (zero .bsp, zero .pk3)
    python3 - "$SRC" <<'PY'
import json, os, struct, sys

K_METRES_PER_UNIT = 0.0254
def q3_to_gltf_pos(p):
    return (p[1] * K_METRES_PER_UNIT, p[2] * K_METRES_PER_UNIT, p[0] * K_METRES_PER_UNIT)
def q3_to_gltf_dir(d):
    return (d[1], d[2], d[0])

def write_glb(path, meshes):
    bin_buf = bytearray()
    bvs, accs, js_meshes, js_nodes = [], [], [], []
    def pad4(buf):
        while len(buf) & 3:
            buf.append(0)
    def add_vec3(vals, mm):
        pad4(bin_buf)
        off = len(bin_buf)
        for v in vals:
            bin_buf.extend(struct.pack("<fff", v[0], v[1], v[2]))
        bv = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(vals) * 12, "target": 34962})
        acc = {"bufferView": bv, "componentType": 5126, "count": len(vals), "type": "VEC3"}
        if mm:
            acc["min"] = [min(v[i] for v in vals) for i in range(3)]
            acc["max"] = [max(v[i] for v in vals) for i in range(3)]
        accs.append(acc)
        return len(accs) - 1
    def add_idx(indices):
        pad4(bin_buf)
        off = len(bin_buf)
        for i in indices:
            bin_buf.extend(struct.pack("<I", i))
        bv = len(bvs)
        bvs.append({"buffer": 0, "byteOffset": off, "byteLength": len(indices) * 4, "target": 34963})
        accs.append({"bufferView": bv, "componentType": 5125, "count": len(indices), "type": "SCALAR"})
        return len(accs) - 1
    for mi, (name, q3_pos, q3_nrm, q3_idx) in enumerate(meshes):
        g_pos = [q3_to_gltf_pos(p) for p in q3_pos]
        g_nrm = [q3_to_gltf_dir(n) for n in q3_nrm]
        g_idx = []
        for t in range(0, len(q3_idx), 3):
            g_idx.extend([q3_idx[t], q3_idx[t + 2], q3_idx[t + 1]])
        ap, an, ai = add_vec3(g_pos, True), add_vec3(g_nrm, False), add_idx(g_idx)
        js_meshes.append({"name": name, "primitives": [{"attributes": {"POSITION": ap, "NORMAL": an}, "indices": ai, "material": 0}]})
        js_nodes.append({"name": name, "mesh": mi})
    pad4(bin_buf)
    doc = {
        "asset": {"version": "2.0", "generator": "smoke_retailfree"},
        "scene": 0, "scenes": [{"nodes": list(range(len(js_nodes)))}],
        "nodes": js_nodes, "meshes": js_meshes,
        "materials": [{"name": "textures/df3/pbr_stone"}],
        "buffers": [{"byteLength": len(bin_buf)}],
        "bufferViews": bvs, "accessors": accs,
    }
    js = json.dumps(doc, separators=(",", ":")).encode("ascii")
    while len(js) & 3:
        js += b" "
    total = 12 + 8 + len(js) + 8 + len(bin_buf)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total))
        f.write(struct.pack("<II", len(js), 0x4E4F534A))
        f.write(js)
        f.write(struct.pack("<II", len(bin_buf), 0x004E4942))
        f.write(bin_buf)

src = sys.argv[1]
with open(os.path.join(src, "level.src"), "w") as f:
    f.write("df3_level 1\nnav_checksum 3735928559\ngrid_size 64 64 128\n"
            "ambient 0.5 0.5 0.5 1\nglobal_fog -1\narea_count 1\n"
            'material "textures/df3/pbr_stone" 0 1\n'
            "area_cell -512 -512 -128 512 512 256 0 0\n")

with open(os.path.join(src, "entities.src"), "w") as f:
    f.write('{\n"classname" "worldspawn"\n"soundSet" "df3_rf_outdoor"\n}\n')
    f.write('{\n"classname" "info_player_start"\n"origin" "0 0 32"\n"angle" "0"\n}\n')
    f.write('{\n"classname" "target_scriptrunner"\n"origin" "64 0 32"\n'
            '"targetname" "rf_runner"\n"usescript" "df3_rf_run"\n}\n')
    f.write('{\n"classname" "fx_runner"\n"origin" "128 0 32"\n'
            '"fxFile" "df3_rf.efx"\n"delay" "500"\n}\n')

floor = ([(-256, -256, 0), (256, -256, 0), (256, 256, 0), (-256, 256, 0)],
         [(0, 0, 1)] * 4, [0, 2, 1, 0, 3, 2])
write_glb(os.path.join(src, "scene.glb"), [("floor_vis", *floor)])
write_glb(os.path.join(src, "collision.glb"), [("col_floor", *floor)])
PY

    "$CONVERT" level --in "$SRC" \
        --out "$RUN/data/ja/level/df3_rf.dfw" \
        --nav-out "$RUN/data/ja/level/df3_rf.dfnav" >/dev/null

    cat > "$RUN/data/ja/rf_test.cfg" <<'CFG'
fixedtime 50
wait 15
use rf_runner
wait 20
string DF3_RF_HELLO
wait 5
save df3_rf_save
wait 15
load df3_rf_save
wait 20
quit
CFG

    LOG="$WORK/run_rf.log"
    set +e
    ( cd "$RUN" && env -u DISPLAY XDG_RUNTIME_DIR="$RUN/xdg" \
        VK_ICD_FILENAMES=/nonexistent/null-gpu-forbids-vulkan \
        ALSOFT_CONF="$RUN/alsoft.conf" ALSOFT_DRIVERS=wave \
        timeout -k 10 90 "./df3.$ARCH" --null-gpu \
            +set fs_basepath "$RUN" +set fs_homepath "$RUN/user" +set fs_cdpath "" \
            +set s_initsound 1 +set com_errorDialog 0 +set con_notifytime 0 +set g_debugIcarus 1 \
            +set g_char_model df3 \
            +set g_char_skin_head model_default +set g_char_skin_torso model_default +set g_char_skin_legs model_default \
            +set com_game ja +set devMode 1 +set com_maxfps -1 \
            +devmap df3_rf +exec rf_test.cfg ) > "$LOG" 2>&1
    RC=$?
    set -e
    if [ "$RC" -ne 0 ]; then
        echo "FAIL: retail-free fixture run exited $RC" >&2
        tail -n 40 "$LOG" >&2
        exit 1
    fi

    assert_log "0 files in pk3 files" "expected 0 pk3 files" "$LOG"
    assert_log "paths[[:space:]]+0 pack\(s\)" "expected 0 pack(s) in file reads" "$LOG"
    assert_log "CM_LoadMap: loaded level/df3_rf\.dfw" "expected CM_LoadMap to load level/df3_rf.dfw" "$LOG"
    assert_log "R_LoadWorldMap: loaded level/df3_rf\.dfw" "expected R_LoadWorldMap to load level/df3_rf.dfw" "$LOG"
    assert_log "Nav: loaded level/df3_rf\.dfnav \([1-9][0-9]* tiles, [1-9][0-9]* polys\)" "expected Recast .dfnav load" "$LOG"
    NAV_COUNT="$(grep -c "Nav: loaded level/df3_rf.dfnav" "$LOG" || true)"
    if [ "$NAV_COUNT" -lt 2 ]; then
        echo "FAIL: expected >=2 .dfnav loads (initial + save/load round-trip), got $NAV_COUNT" >&2
        tail -n 40 "$LOG" >&2
        exit 1
    fi
    assert_log "DF3_RF_SCRIPT_OK" "expected .dfscript VM execution" "$LOG"
    assert_log "Retail Free OK" "expected native text/en/df3_rf.def resolution" "$LOG"
    assert_log "EFX reverb" "expected OpenAL EFX reverb initialization" "$LOG"
    assert_log "OpenAL: pool [0-9]+ source\(s\), [1-9][0-9]* played, .* 0 error\(s\)" "expected OpenAL playback with 0 errors" "$LOG"
    if [ ! -s "$SOUND_WAV" ] || [ "$(stat -c %s "$SOUND_WAV")" -lt 1024 ]; then
        echo "FAIL: expected non-empty OpenAL wave output ($SOUND_WAV)" >&2
        exit 1
    fi
    forbid_log "RegisterEffect: INVALID file: effects/df3_rf\.efx" "singular effect/df3_rf.efx failed to load" "$LOG"
    forbid_log "NPC_LoadParms: invalid \.dfscript" "template/npcs/df3_rf.dfscript failed to parse" "$LOG"
    forbid_log "Failed to open savegame" "save/load round-trip failed" "$LOG"
    forbid_log "Assertion .* failed|AddressSanitizer|LeakSanitizer|runtime error:|VUID-" "runtime error or assert detected" "$LOG"

    echo "smoke_retailfree: PASS (0 pk3, .dfw+.dfnav[$NAV_COUNT]+.dfo+.dfscript+.def+effect/+OpenAL+EFX+save/load, wav=$(stat -c %s "$SOUND_WAV")B)"
    exit 0
fi

# =========================================================================
# Mode 2: live yavin1b against data/ (0 .pk3, null-gpu or lavapipe+validation)
# =========================================================================
[ -f "$DATA_DIR/ja/level/yavin1b.dfw" ]   || { echo "FAIL: missing $DATA_DIR/ja/level/yavin1b.dfw" >&2; exit 2; }
[ -f "$DATA_DIR/ja/level/yavin1b.dfnav" ] || { echo "FAIL: missing $DATA_DIR/ja/level/yavin1b.dfnav" >&2; exit 2; }
[ -f "$DATA_DIR/ja/light/yavin1b.dfl" ]   || { echo "FAIL: missing $DATA_DIR/ja/light/yavin1b.dfl" >&2; exit 2; }

ln -s "$(cd "$DATA_DIR" && pwd)" "$RUN/data"

USE_NULL_GPU="${DF3_SMOKE_NULL_GPU:-1}"
SHOTS_DIR="${DF3_PILOT_SHOTS_DIR:-}"
EXTRA_ARGS=()
RUN_ENV=( env XDG_RUNTIME_DIR="$RUN/xdg" ALSOFT_CONF="$RUN/alsoft.conf" ALSOFT_DRIVERS=wave )

if [ "$USE_NULL_GPU" = "1" ]; then
    EXTRA_ARGS+=( --null-gpu )
    RUN_ENV=( env -u DISPLAY XDG_RUNTIME_DIR="$RUN/xdg" \
              VK_ICD_FILENAMES=/nonexistent/null-gpu-forbids-vulkan \
              ALSOFT_CONF="$RUN/alsoft.conf" ALSOFT_DRIVERS=wave )
    cat > "$RUN/user/ja/yavin1b_rf.cfg" <<'CFG'
fixedtime 50
wait 450
save yavin1b_rf_save
wait 20
load yavin1b_rf_save
wait 40
quit
CFG
else
    DISP="${DF3_SMOKE_DISPLAY:-:97}"
    Xvfb "$DISP" -screen 0 1280x720x24 -nolisten tcp >/dev/null 2>&1 &
    XVFB_PID=$!
    sleep 0.5
    LAVAPIPE_ICD=""
    for p in /usr/share/vulkan/icd.d/lvp_icd.x86_64.json /usr/share/vulkan/icd.d/lvp_icd.json; do
        [ -f "$p" ] && { LAVAPIPE_ICD="$p"; break; }
    done
    [ -n "$LAVAPIPE_ICD" ] || { echo "FAIL: missing lavapipe ICD" >&2; exit 2; }
    RUN_ENV=( env DISPLAY="$DISP" XDG_RUNTIME_DIR="$RUN/xdg" \
              VK_ICD_FILENAMES="$LAVAPIPE_ICD" \
              VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation \
              ALSOFT_CONF="$RUN/alsoft.conf" ALSOFT_DRIVERS=wave )
    EXTRA_ARGS+=( +set r_mode -1 +set r_customwidth 640 +set r_customheight 360 +set r_fullscreen 0 )
    cat > "$RUN/user/ja/yavin1b_rf.cfg" <<'CFG'
fixedtime 200
wait 120
fixedtime 50
setviewpos 296 -4848 456 100
wait 4
screenshot_tga rf_yavin1b_spawn
wait 2
setviewpos 864 -3312 180 210
wait 4
screenshot_tga rf_yavin1b_river
wait 2
setviewpos 1759 3215 550 90
wait 4
screenshot_tga rf_yavin1b_temple
wait 2
save yavin1b_rf_save
wait 10
load yavin1b_rf_save
wait 10
quit
CFG
fi

LOG="$WORK/yavin1b_rf.log"
set +e
( cd "$RUN" && "${RUN_ENV[@]}" \
    timeout -k 15 480 "./df3.$ARCH" "${EXTRA_ARGS[@]}" \
        +set fs_basepath "$RUN" +set fs_homepath "$RUN/user" +set fs_cdpath "" \
        +set s_initsound 1 +set com_errorDialog 0 +set con_notifytime 0 \
        +set com_game academy +set devMode 1 +set com_maxfps -1 \
        +devmap yavin1b +exec yavin1b_rf.cfg ) > "$LOG" 2>&1
RC=$?
set -e

if [ -n "$SHOTS_DIR" ] && [ -d "$RUN/user/ja/screenshots" ]; then
    mkdir -p "$SHOTS_DIR"
    cp -f "$RUN/user/ja/screenshots/"rf_yavin1b_*.tga "$SHOTS_DIR/" 2>/dev/null || true
fi

if [ "$RC" -ne 0 ]; then
    echo "FAIL: retail-free yavin1b exited $RC (null_gpu=$USE_NULL_GPU)" >&2
    tail -n 50 "$LOG" >&2
    exit 1
fi

assert_log "0 files in pk3 files" "expected 0 pk3 files on yavin1b" "$LOG"
assert_log "paths[[:space:]]+0 pack\(s\)" "expected 0 pack(s) on yavin1b" "$LOG"
assert_log "CM_LoadMap: loaded level/yavin1b\.dfw" "expected yavin1b.dfw in CM_LoadMap" "$LOG"
assert_log "R_LoadWorldMap: loaded level/yavin1b\.dfw" "expected yavin1b.dfw in R_LoadWorldMap" "$LOG"
assert_log "Nav: loaded level/yavin1b\.dfnav \([1-9][0-9]* tiles, [1-9][0-9]* polys\)" "expected yavin1b.dfnav load" "$LOG"
NAV_COUNT="$(grep -c "Nav: loaded level/yavin1b.dfnav" "$LOG" || true)"
if [ "$NAV_COUNT" -lt 2 ]; then
    echo "FAIL: expected >=2 yavin1b.dfnav loads (initial + save/load round-trip), got $NAV_COUNT" >&2
    tail -n 40 "$LOG" >&2
    exit 1
fi
assert_log "strings: [5-9][0-9]* \.def file\(s\) read" "expected native .def strings on yavin1b" "$LOG"
assert_log "materials: [1-9][0-9]* \.dfm loaded, [1-9][0-9]* explicit PBR stage\(s\), [1-9][0-9]* data/ PNG\(s\)" "expected data/ .dfm+PBR+PNG materials" "$LOG"
assert_log "EFX reverb" "expected OpenAL EFX reverb on yavin1b" "$LOG"
assert_log "OpenAL: pool 64 source\(s\), [1-9][0-9]* played, .* [1-9][0-9]* music refill\(s\), 0 error\(s\)" "expected OpenAL SFX+music with 0 errors" "$LOG"
if [ ! -s "$SOUND_WAV" ] || [ "$(stat -c %s "$SOUND_WAV")" -lt 4096 ]; then
    echo "FAIL: expected non-empty OpenAL wave output on yavin1b ($SOUND_WAV)" >&2
    exit 1
fi
forbid_log "RegisterEffect: INVALID file:" "yavin1b had missing .efx effect(s)" "$LOG"
forbid_log "NPC_LoadParms: invalid \.dfscript" "yavin1b had invalid NPC .dfscript" "$LOG"
forbid_log "Can't find ext_data/" "yavin1b missing ext_data" "$LOG"
forbid_log "Failed to open savegame" "yavin1b save/load round-trip failed" "$LOG"
forbid_log "DROPPED|Assertion .* failed|AddressSanitizer|LeakSanitizer|runtime error:|VUID-" "yavin1b hit error/assert/VUID" "$LOG"

if [ "$USE_NULL_GPU" = "0" ]; then
    for shot in rf_yavin1b_spawn rf_yavin1b_river rf_yavin1b_temple; do
        if [ ! -s "$RUN/user/ja/screenshots/${shot}.tga" ]; then
            echo "FAIL: missing lavapipe screenshot ${shot}.tga" >&2
            exit 1
        fi
    done
fi

LOAD_LINE="$(grep -m1 "load total" "$LOG" || echo "load total ?")"
AL_LINE="$(grep -m1 "OpenAL: pool" "$LOG" || echo "OpenAL ?")"
echo "smoke_retailfree (yavin1b, null_gpu=$USE_NULL_GPU): PASS (0 pk3, nav_loads=$NAV_COUNT, wav=$(stat -c %s "$SOUND_WAV")B)"
echo "  $LOAD_LINE"
echo "  $AL_LINE"
