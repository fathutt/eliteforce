#!/usr/bin/env bash
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================
# BEN-110: Lavapipe reference frame suite with tolerance (7 shots, zero retail).
#
# Captures 7 deterministic 640x360 PNG frames in one Vulkan lavapipe run:
#   1. ref_menu.png       - RmlUi front menu (layout, fonts, buttons)
#   2. ref_world.png      - Lit PBR textured world room (lightmap, AO, tonemap)
#   3. ref_character.png  - Ghoul2 character (models/players/df3, PBR + IBL)
#   4. ref_sky.png        - Fullscreen cubemap sky (SKY-01, 1-draw triangle)
#   5. ref_water.png      - Water surface (VOL-23 + VOL-05, reflection/refraction)
#   6. ref_lava.png       - Molten lava via typed .dfm (VOL-05 + HDR bloom)
#   7. ref_slime.png      - Toxic slime via typed .dfm (VOL-05 soft emission)
#
# Usage:
#   bash tools/verify/smoke_reference.sh <build dir>
#   DF3_REF_UPDATE=1 bash tools/verify/smoke_reference.sh <build dir>
set -euo pipefail

BUILD="${1:?usage: smoke_reference.sh <build dir>}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ARCH="$(uname -m)"

ENGINE="$BUILD/df3.$ARCH"
GAME="$BUILD/src/game/ja/jagame$ARCH.so"
GOLDENS="$HERE/goldens"

[ -f "$ENGINE" ] || { echo "FAIL: not built: $ENGINE" >&2; exit 2; }
[ -f "$GAME" ]   || { echo "FAIL: not built: $GAME" >&2; exit 2; }

WORK="$(mktemp -d "${DF3_SMOKE_RUN_ROOT:-${TMPDIR:-/tmp}}/df3-ref-XXXXXX")"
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

# Assemble self-contained no-retail staging directory.
RUN="$WORK/run"
mkdir -p "$RUN/assets" "$RUN/data/ja/maps" "$RUN/data/ja/shaders" \
         "$RUN/data/ja/texture/df3" "$RUN/data/ja/textures/df3" \
         "$RUN/data/ja/models/players/df3pbr" "$RUN/user" "$RUN/xdg"

cp -r "$ROOT/assets/." "$RUN/assets/"
cp -r "$HERE/fixtures/game/." "$RUN/data/ja/"
cp "$ROOT/games/ja"/*.dfscript "$RUN/data/ja/"
python3 "$HERE/make_item_tables.py" --game ja --out "$RUN/data/ja/ext_data" >/dev/null
cp "$ENGINE" "$RUN/"
cp "$GAME" "$RUN/"

PAK="${DF3_SMOKE_PAK:-$BUILD/assets/shaders.pak}"
if [ -f "$PAK" ]; then
    cp "$PAK" "$RUN/assets/shaders.pak"
else
    python3 "$ROOT/tools/shadergen/shadergen.py" build --out "$WORK/spv" >/dev/null
    python3 "$ROOT/tools/shadergen/shadergen.py" pack --spv-dir "$WORK/spv" \
        --out "$RUN/assets/shaders.pak" >/dev/null
fi
python3 "$ROOT/tools/package/manifest.py" "$RUN/assets" >/dev/null

# Generate 6-face test sky cubemap + PBR material maps (zero retail).
python3 "$HERE/make_test_sky.py" "$RUN/data/ja/textures/df3" sky >/dev/null
python3 "$HERE/make_test_material.py" "$RUN/data/ja/textures/df3" >/dev/null

# Character model with stripped base shader so df3pbr uses our PBR VARS variant.
python3 "$HERE/make_test_dfo.py" character \
    "$RUN/data/ja/models/players/df3pbr/model.dfo" \
    --strip-base --variant "default=df3/pbr_body" >/dev/null

# Generate procedural checkered stone albedo + flat liquid base PNG via stdlib.
python3 -c '
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import png_compare

# 64x64 warm stone checker for world room and pool bottom (shows refraction clearly).
w, h = 64, 64
stone = bytearray(w * h * 3)
for y in range(h):
    for x in range(w):
        chk = ((x // 16) + (y // 16)) & 1
        i = (y * w + x) * 3
        if chk:
            stone[i:i+3] = bytes((168, 152, 132))
        else:
            stone[i:i+3] = bytes((108, 100, 92))
png_compare.write_png_rgb(Path(sys.argv[2]), w, h, stone)

base = bytearray([200, 200, 200] * (32 * 32))
png_compare.write_png_rgb(Path(sys.argv[3]), 32, 32, base)
' "$HERE" "$RUN/data/ja/texture/df3/ref_stone.png" "$RUN/data/ja/texture/df3/liquid_base.png"

# Typed .dfm materials (stone PBR room, water, lava, slime).
cat > "$RUN/data/ja/texture/df3/ref_stone.dfm" <<'EOF'
@version 2
@kind dfm
material {
  albedo: texture/df3/ref_stone.png
  normal: textures/df3/normal.tga
}
EOF

cat > "$RUN/data/ja/texture/df3/ref_water.dfm" <<'EOF'
@version 2
@kind dfm
material {
  surface: water, trans
  liquid: water
  liquid_clarity: 120
  liquid_foam: 20
  liquid_refract: 20
  stage0 {
    map: texture/df3/liquid_base.png
    blend: src_alpha one_minus_src_alpha
    rgb: identity
  }
}
EOF

cat > "$RUN/data/ja/texture/df3/ref_lava.dfm" <<'EOF'
@version 2
@kind dfm
material {
  surface: lava, trans
  liquid: lava
  stage0 {
    map: texture/df3/liquid_base.png
    blend: src_alpha one_minus_src_alpha
    rgb: identity
  }
}
EOF

cat > "$RUN/data/ja/texture/df3/ref_slime.dfm" <<'EOF'
@version 2
@kind dfm
material {
  surface: slime, trans
  liquid: slime
  stage0 {
    map: texture/df3/liquid_base.png
    blend: src_alpha one_minus_src_alpha
    rgb: identity
  }
}
EOF

# Build 5 tiny deterministic zero-retail test DFW maps (+ .dfl):
#  - df3_ref_world: enclosed PBR lightmapped room (world + AO + tonemap + character in 3p)
#  - df3_ref_sky:   open fullscreen cubemap sky (SKY-01)
#  - df3_ref_water: open sky + clear water pool over checkered bottom (VOL-23/05)
#  - df3_ref_lava:  molten lava pool (.dfm VOL-05 + HDR bloom)
#  - df3_ref_slime: toxic slime pool (.dfm VOL-05 soft emission)
python3 "$HERE/make_test_dfw.py" \
    --shader textures/df3/ref_stone --lightmap \
    "$RUN/data/ja/level/df3_ref_world.dfw" >/dev/null

python3 "$HERE/make_test_dfw.py" \
    --shader textures/df3/ref_stone --lightmap --sky textures/df3/sky \
    "$RUN/data/ja/level/df3_ref_sky.dfw" >/dev/null

python3 "$HERE/make_test_dfw.py" \
    --shader textures/df3/ref_stone --lightmap --sky textures/df3/sky \
    --water textures/df3/ref_water \
    "$RUN/data/ja/level/df3_ref_water.dfw" >/dev/null

python3 "$HERE/make_test_dfw.py" \
    --shader textures/df3/ref_stone --lightmap --sky textures/df3/sky \
    --water textures/df3/ref_lava \
    "$RUN/data/ja/level/df3_ref_lava.dfw" >/dev/null

python3 "$HERE/make_test_dfw.py" \
    --shader textures/df3/ref_stone --lightmap --sky textures/df3/sky \
    --water textures/df3/ref_slime \
    "$RUN/data/ja/level/df3_ref_slime.dfw" >/dev/null

# Own Xvfb display at 640x360.
. "$HERE/xvfb_own.sh"
df3_xvfb_own "${DF3_SMOKE_DISPLAY:-:118}" "640x360" || exit 2

# Pick lavapipe ICD + validation layers.
LVP_ICD=""
for p in /usr/share/vulkan/icd.d/lvp_icd.x86_64.json /usr/share/vulkan/icd.d/lvp_icd.json; do
    [ -f "$p" ] && { LVP_ICD="$p"; break; }
done
[ -n "$LVP_ICD" ] || { echo "FAIL: lavapipe ICD not found" >&2; exit 2; }

LOG="$WORK/engine.log"
CFG="$RUN/data/ja/ref_capture.cfg"
cat > "$CFG" <<'EOF'
set r_autoExposure 0
set r_liquidWaveSpeed 0
set r_liquidSsr 1
set r_liquidSkyReflect 0.7
set con_notifytime 0
set r_speeds 0
set cg_draw2D 0
set cg_drawGun 0
set cg_thirdPerson 1
set cg_thirdPersonCameraDamp 1
set cg_thirdPersonTargetDamp 1
set cg_thirdPersonRange 0
set cg_thirdPersonAngle 0
set cg_thirdPersonVertOffset 20
set cg_thirdPersonPitchOffset 8
set cg_bobup 0
set cg_bobpitch 0
set cg_bobroll 0
set cg_runpitch 0
set cg_runroll 0
set g_saberAutoBlocking 0
wait 40
screenshot_png ref_menu
wait 5
devmap df3_ref_world
wait 90
screenshot_png ref_world
wait 5
set cg_thirdPersonRange 55
set cg_thirdPersonAngle 155
set cg_thirdPersonVertOffset -10
set cg_thirdPersonPitchOffset 0
wait 15
screenshot_png ref_character
wait 5
set cg_thirdPersonRange 0
set cg_thirdPersonAngle 0
set cg_thirdPersonVertOffset 20
set cg_thirdPersonPitchOffset -28
devmap df3_ref_sky
wait 75
screenshot_png ref_sky
wait 5
set cg_thirdPersonVertOffset 20
set cg_thirdPersonPitchOffset 14
devmap df3_ref_water
wait 75
screenshot_png ref_water
wait 5
devmap df3_ref_lava
wait 75
screenshot_png ref_lava
wait 5
devmap df3_ref_slime
wait 75
screenshot_png ref_slime
wait 5
quit
EOF

EXTRA_ARGS=()
if [ -n "${DF3_REF_EXTRA_ARGS:-}" ]; then
    # shellcheck disable=SC2206
    EXTRA_ARGS=( $DF3_REF_EXTRA_ARGS )
fi

set +e
DISPLAY="$DISPLAY_NUM" \
XDG_DATA_HOME="$RUN/xdg" \
XDG_CONFIG_HOME="$RUN/xdg" \
VK_ICD_FILENAMES="$LVP_ICD" \
VK_INSTANCE_LAYERS="VK_LAYER_KHRONOS_validation" \
SDL_AUDIODRIVER=dummy \
timeout 120 "$RUN/df3.$ARCH" \
    +set com_game academy \
    +set g_char_model df3pbr \
    +set fixedtime 33 \
    +set fs_basepath "$RUN" \
    +set r_mode -1 \
    +set r_customwidth 640 \
    +set r_customheight 360 \
    +set r_fullscreen 0 \
    +set com_maxfps 30 \
    +set s_initsound 0 \
    +set r_autoExposure 0 \
    +set r_toneMapExposure 1.0 \
    +set r_hdr 1 \
    +set r_bloom 1 \
    +set r_ambientOcclusion 1 \
    +set r_liquids 1 \
    "${EXTRA_ARGS[@]}" \
    +exec ref_capture.cfg >"$LOG" 2>&1
RC=$?
set -e

if [ "$RC" -ne 0 ]; then
    echo "FAIL: df3.$ARCH exited with rc=$RC" >&2
    tail -n 40 "$LOG" >&2
    exit 1
fi

# Zero Vulkan validation errors and zero ERR_DROP errors required.
if grep -E "Validation Error|VUID-|ERROR:" "$LOG" >/dev/null 2>&1; then
    echo "FAIL: engine/Vulkan errors detected:" >&2
    grep -E "Validation Error|VUID-|ERROR:" "$LOG" | head -n 10 >&2
    exit 1
fi

SHOT_DIR="$RUN/user/ja/screenshots"
if [ ! -d "$SHOT_DIR" ]; then
    SHOT_DIR="$(find "$RUN" -type d -name screenshots 2>/dev/null | head -n 1 || true)"
fi

SHOTS=( ref_menu ref_world ref_character ref_sky ref_water ref_lava ref_slime )
for s in "${SHOTS[@]}"; do
    if [ ! -f "$SHOT_DIR/$s.png" ]; then
        echo "FAIL: missing screenshot $s.png in $SHOT_DIR" >&2
        tail -n 30 "$LOG" >&2
        exit 1
    fi
done

if [ "${DF3_REF_UPDATE:-0}" = "1" ]; then
    mkdir -p "$GOLDENS"
    for s in "${SHOTS[@]}"; do
        cp "$SHOT_DIR/$s.png" "$GOLDENS/$s.png"
        chmod 644 "$GOLDENS/$s.png"
    done
    echo "UPDATED ${#SHOTS[@]} reference frames in $GOLDENS"
    exit 0
fi

FAILS=0
DIFF_DIR="${DF3_LOCAL_LOG_DIR:-$WORK}/ref_diffs"
for s in "${SHOTS[@]}"; do
    if [ ! -f "$GOLDENS/$s.png" ]; then
        echo "FAIL: missing golden $GOLDENS/$s.png (run DF3_REF_UPDATE=1)" >&2
        FAILS=$((FAILS + 1))
        continue
    fi
    if ! python3 "$HERE/png_compare.py" \
            "$GOLDENS/$s.png" "$SHOT_DIR/$s.png" \
            --max-mae 2.5 --max-rmse 5.0 --max-frac 0.015 --pixel-thresh 12 \
            --diff-out "$DIFF_DIR/${s}_diff.png"; then
        FAILS=$((FAILS + 1))
    fi
done

if [ "$FAILS" -ne 0 ]; then
    echo "FAIL: $FAILS/${#SHOTS[@]} reference frame(s) diverged beyond tolerance" >&2
    exit 1
fi

echo "PASS: all ${#SHOTS[@]} lavapipe reference frames within tolerance (0 validation errors)"
