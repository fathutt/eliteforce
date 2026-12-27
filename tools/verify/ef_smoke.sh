#!/bin/bash
# End-to-end EF2 + EF1 verification harness reusing DF3's existing tools
# (xvfb_own.sh, tga_is_a_picture.py, tga_mean_delta.py, in_pushmouse, ALSOFT wave).

set -u

HERE="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
ROOT="$( cd "$HERE/../.." && pwd )"
BUILD="${1:-/home/ivan/eliteforcebuild}"
BASEPATH="${2:-/home/ivan/eliteforce}"
OUT_DIR="${3:-/tmp/ef_smoke_run}"
ENGINE="$BUILD/df3.x86_64"

[ -x "$ENGINE" ] || { echo "FAIL: engine binary missing: $ENGINE" >&2; exit 2; }

rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR/ef2_16x9/ef2" "$OUT_DIR/ef2_32x9/ef2" "$OUT_DIR/ef1_16x9/ef1"

FAIL=0
note_fail() {
    echo "FAIL: $*" >&2
    FAIL=1
}

check_wav_rms() {
    local wav="$1"
    local label="$2"
    python3 - "$wav" "$label" <<'PY'
import math, os, struct, sys
p, label = sys.argv[1], sys.argv[2]
if not os.path.isfile(p):
    print(f"FAIL [{label}]: wav missing: {p}", file=sys.stderr)
    sys.exit(1)
data = open(p, "rb").read()
pos, bits, pcm = 12, 0, b""
while pos + 8 <= len(data):
    cid = data[pos:pos+4]
    csz = struct.unpack("<I", data[pos+4:pos+8])[0]
    body = data[pos+8:pos+8+csz]
    if cid == b"fmt ":
        bits = struct.unpack("<HHIIHH", body[:16])[5]
    elif cid == b"data":
        pcm = body
        break
    pos += 8 + csz + (csz & 1)
if bits == 32:
    n = len(pcm) // 4
    vals = struct.unpack(f"<{n}f", pcm[:n*4])
elif bits == 16:
    n = len(pcm) // 2
    vals = [x / 32768.0 for x in struct.unpack(f"<{n}h", pcm[:n*2])]
else:
    vals = []
peak = max((abs(x) for x in vals), default=0.0)
rms = math.sqrt(sum(x*x for x in vals) / len(vals)) if vals else 0.0
print(f"  audio [{label}]: samples={len(vals)} peak={peak:.4f} rms={rms:.5f}")
if len(vals) < 4000 or rms < 0.002:
    print(f"FAIL [{label}]: silent or truncated OpenAL wave output", file=sys.stderr)
    sys.exit(1)
PY
}

check_log_clean() {
    local log="$1"
    local label="$2"
    if ! grep -q "census: nothing left alive at vkDestroyDevice" "$log"; then
        note_fail "[$label] Vulkan leak or unclean shutdown (missing census line)"
    fi
    if ! grep -q "OpenAL: pool .*, 0 error(s)" "$log"; then
        note_fail "[$label] OpenAL errors or missing shutdown stats"
    fi
    for bad in \
        "Refusing to load non-power-2-dims" \
        "Unable to find music" \
        "SKY-01: .* skybox disabled" \
        "WARNING: unknown tcMod" \
        "WARNING: unknown deformVertexes" \
        "WARNING: missing scale scroll parms" \
        "File cins/.* not found" \
        "has lightmap but no lightmap stage" \
        "could not find 'textures/sprites/sun'" \
        "could not find 'gfx/misc/sun'" \
        "could not find 'textures/common/70yearjourney'" \
        "could not find 'textures/common/sevenspace'" \
        "could not find 'textures/common/tuvokhazard'" \
        "could not find 'textures/common/fracture_small'" \
        "0 movies)"; do
        if grep -qE "$bad" "$log"; then
            note_fail "[$label] log matched forbidden pattern: $bad"
        fi
    done
}

. "$HERE/xvfb_own.sh"
df3_xvfb_own "${DF3_EF_SMOKE_DISPLAY:-:95}" "2560x720" || exit 2
trap 'kill "$XVFB_PID" 2>/dev/null || true' EXIT

# 1a. EF2 16:9 gameplay + mouse-look delta + save/load + OpenAL wave audio
printf '[general]\ndrivers = wave\n[wave]\nfile = %s\n' "$OUT_DIR/ef2.wav" > "$OUT_DIR/alsoft_ef2.conf"
cat > "$OUT_DIR/ef2_16x9/ef2/smoke.cfg" <<'CFG'
devmap s02e07_drull_ruins2
wait 30
skipcinematic
wait 30
screenshot_tga ef2_before_mouse
in_pushmouse 260 0
wait 10
screenshot_tga ef2_after_mouse
weapnext
wait 5
save smoke_test
wait 5
load smoke_test
wait 10
devmap uss_enterprise_e
wait 30
screenshot_tga ef2_bridge
wait 5
quit
CFG
DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="$OUT_DIR" \
VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
ALSOFT_CONF="$OUT_DIR/alsoft_ef2.conf" ALSOFT_DRIVERS=wave \
timeout -k 5 240 "$ENGINE" \
    +set fs_basepath "$BASEPATH" \
    +set fs_homepath "$OUT_DIR/ef2_16x9" \
    +set com_game ef2 +set r_fullscreen 0 +set r_mode -1 \
    +set r_customwidth 1280 +set r_customheight 720 \
    +set s_initsound 1 +set s_volume 0.8 +set s_musicvolume 0.5 \
    +set com_errorDialog 0 \
    +exec smoke.cfg > "$OUT_DIR/ef2_16x9.log" 2>&1 || note_fail "[ef2_16x9] non-zero exit"

# 1b. EF2 16:9 second pair of stitched worlds (split to stay well under Lavapipe timeout)
cat > "$OUT_DIR/ef2_16x9/ef2/smoke_b.cfg" <<'CFG'
devmap s02e01_sfa
wait 80
skipcinematic
wait 40
skipcinematic
wait 40
screenshot_tga ef2_sfa
wait 5
devmap s02e05_enterprise_siege
wait 30
skipcinematic
wait 30
screenshot_tga ef2_siege
wait 5
quit
CFG
DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="$OUT_DIR" \
VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
ALSOFT_DRIVERS=null \
timeout -k 5 240 "$ENGINE" \
    +set fs_basepath "$BASEPATH" \
    +set fs_homepath "$OUT_DIR/ef2_16x9" \
    +set com_game ef2 +set r_fullscreen 0 +set r_mode -1 \
    +set r_customwidth 1280 +set r_customheight 720 \
    +set s_initsound 1 +set s_volume 0.8 +set s_musicvolume 0.5 \
    +set com_errorDialog 0 \
    +exec smoke_b.cfg > "$OUT_DIR/ef2_16x9_b.log" 2>&1 || note_fail "[ef2_16x9_b] non-zero exit"

# 2. EF2 32:9 ultrawide Hor+ FOV check (2560x720 == 5120x1440 aspect 3.556)
mkdir -p "$OUT_DIR/ef2_32x9/ef2"
cat > "$OUT_DIR/ef2_32x9/ef2/smoke.cfg" <<'CFG'
devmap s02e07_drull_ruins2
wait 30
skipcinematic
wait 20
screenshot_tga ef2_32x9
wait 5
quit
CFG
DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="$OUT_DIR" \
VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
timeout -k 5 120 "$ENGINE" \
    +set fs_basepath "$BASEPATH" \
    +set fs_homepath "$OUT_DIR/ef2_32x9" \
    +set com_game ef2 +set r_fullscreen 0 +set r_mode -1 \
    +set r_customwidth 2560 +set r_customheight 720 \
    +set s_initsound 0 +set com_errorDialog 0 \
    +exec smoke.cfg > "$OUT_DIR/ef2_32x9.log" 2>&1 || note_fail "[ef2_32x9] non-zero exit"

# 3. EF1 16:9 stitched worlds + OpenAL wave audio
printf '[general]\ndrivers = wave\n[wave]\nfile = %s\n' "$OUT_DIR/ef1.wav" > "$OUT_DIR/alsoft_ef1.conf"
mkdir -p "$OUT_DIR/ef1_16x9/ef1"
cat > "$OUT_DIR/ef1_16x9/ef1/smoke.cfg" <<'CFG'
devmap s01e09_borg_sphere
wait 35
script thread cinematic_intro_skipthread
wait 20
screenshot_tga ef1_borg_sphere
wait 5
devmap s01e01_borg_prologue
wait 20
screenshot_tga ef1_prologue
wait 5
devmap uss_voyager
wait 30
screenshot_tga ef1_voyager
wait 5
quit
CFG
DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="$OUT_DIR" \
VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
ALSOFT_CONF="$OUT_DIR/alsoft_ef1.conf" ALSOFT_DRIVERS=wave \
timeout -k 5 240 "$ENGINE" \
    +set fs_basepath "$BASEPATH" \
    +set fs_homepath "$OUT_DIR/ef1_16x9" \
    +set com_game ef1 +set r_fullscreen 0 +set r_mode -1 \
    +set r_customwidth 1280 +set r_customheight 720 \
    +set s_initsound 1 +set s_volume 0.8 +set s_musicvolume 0.5 \
    +set com_errorDialog 0 \
    +exec smoke.cfg > "$OUT_DIR/ef1_16x9.log" 2>&1 || note_fail "[ef1_16x9] non-zero exit"

# Validate screenshots with DF3's existing tga_*.py tools
SHOT_BEFORE="$OUT_DIR/ef2_16x9/ef2/screenshots/ef2_before_mouse.tga"
SHOT_AFTER="$OUT_DIR/ef2_16x9/ef2/screenshots/ef2_after_mouse.tga"
SHOT_BRIDGE="$OUT_DIR/ef2_16x9/ef2/screenshots/ef2_bridge.tga"
SHOT_SFA="$OUT_DIR/ef2_16x9/ef2/screenshots/ef2_sfa.tga"
SHOT_SIEGE="$OUT_DIR/ef2_16x9/ef2/screenshots/ef2_siege.tga"
SHOT_UW="$OUT_DIR/ef2_32x9/ef2/screenshots/ef2_32x9.tga"
SHOT_SPHERE="$OUT_DIR/ef1_16x9/ef1/screenshots/ef1_borg_sphere.tga"
SHOT_EF1="$OUT_DIR/ef1_16x9/ef1/screenshots/ef1_prologue.tga"
SHOT_VOY="$OUT_DIR/ef1_16x9/ef1/screenshots/ef1_voyager.tga"

for s in "$SHOT_BEFORE" "$SHOT_AFTER" "$SHOT_BRIDGE" "$SHOT_SFA" "$SHOT_SIEGE" "$SHOT_UW" "$SHOT_SPHERE" "$SHOT_EF1" "$SHOT_VOY"; do
    if [ ! -f "$s" ]; then
        note_fail "missing screenshot: $s"
    elif ! python3 "$HERE/tga_is_a_picture.py" "$s" 4 >/dev/null; then
        note_fail "screenshot is blank/flat: $s"
    fi
done

if [ -f "$SHOT_BEFORE" ] && [ -f "$SHOT_AFTER" ]; then
    echo "  checking camera rotation pixel delta (in_pushmouse 260 0)..."
    if ! python3 - "$SHOT_BEFORE" "$SHOT_AFTER" <<'PY'
import sys
from PIL import Image
a = Image.open(sys.argv[1]).convert("RGB")
b = Image.open(sys.argv[2]).convert("RGB")
assert a.size == b.size
w, h = a.size
box = (int(w*0.1), int(h*0.1), int(w*0.9), int(h*0.9))
pa = a.crop(box).tobytes()
pb = b.crop(box).tobytes()
mad = sum(abs(x - y) for x, y in zip(pa, pb)) / len(pa)
print(f"  camera pixel MAD={mad:.2f} (min=5.00)")
sys.exit(0 if mad >= 5.0 else 1)
PY
    then
        note_fail "[ef2_16x9] mouse look did not rotate camera!"
    fi
fi

check_wav_rms "$OUT_DIR/ef2.wav" "ef2" || FAIL=1
check_wav_rms "$OUT_DIR/ef1.wav" "ef1" || FAIL=1
check_log_clean "$OUT_DIR/ef2_16x9.log" "ef2_16x9"
check_log_clean "$OUT_DIR/ef2_16x9_b.log" "ef2_16x9_b"
check_log_clean "$OUT_DIR/ef1_16x9.log" "ef1_16x9"

if [ "$FAIL" -ne 0 ]; then
    echo "EF SMOKE HARNESS: FAILED (artifacts in $OUT_DIR)"
    exit 1
fi
echo "EF SMOKE HARNESS: PASS"
