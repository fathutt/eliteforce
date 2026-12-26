#!/usr/bin/env bash
# ===========================================================================
# Copyright (C) 2026 Elite Force Engine contributors
#
# DF3 Engine / Elite Force Engine is free software; you can redistribute it
# and/or modify it under the terms of the GNU General Public License version 2
# as published by the Free Software Foundation -- version 2 only, not "or any
# later version".
# ===========================================================================
# RET-01: 100% RETAIL-FREE end-to-end verification for EF2 + EF1 (zero .pk3,
# zero legacy script/data formats, native .dfw/.dfnav/.dfl/.dfo/.ktx2/.dfm/
# .dfscript/.def, OpenAL wave output, and save/load round-trip).
#
# Usage:
#   bash tools/verify/smoke_retailfree.sh <build dir> [--ef <basepath>] \
#        [--ef2-map <map>] [--ef1-map <map>]
#   Set DF3_SMOKE_NULL_GPU=0 to run under Xvfb + Vulkan Lavapipe + validation
#   and assert direct KTX2 GPU uploads and non-blank screenshots.
set -euo pipefail

BUILD="${1:?usage: smoke_retailfree.sh <build dir> [--ef <basepath>] [--ef2-map <map>] [--ef1-map <map>]}"
shift

BASEPATH="/home/ivan/eliteforce"
EF2_MAP="m1l1a-borg_sphere"
EF1_MAP="borg1"
while [ "$#" -gt 0 ]; do
    case "$1" in
        --ef) BASEPATH="${2:?missing basepath}"; shift 2 ;;
        --ef2-map) EF2_MAP="${2:?missing ef2 map}"; shift 2 ;;
        --ef1-map) EF1_MAP="${2:?missing ef1 map}"; shift 2 ;;
        *) echo "FAIL: unknown argument: $1" >&2; exit 2 ;;
    esac
done

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ARCH="$(uname -m)"
ENGINE="$BUILD/df3.$ARCH"
DATA_DIR="$BASEPATH/data"

[ -x "$ENGINE" ] || { echo "FAIL: not built: $ENGINE" >&2; exit 2; }
[ -d "$DATA_DIR/ef2" ] || { echo "FAIL: missing $DATA_DIR/ef2" >&2; exit 2; }
[ -d "$DATA_DIR/ef1" ] || { echo "FAIL: missing $DATA_DIR/ef1" >&2; exit 2; }

# 1. Static retail-free + DF3-format audit on data/{ef2,ef1}.
PK3_COUNT="$(find "$DATA_DIR" -iname '*.pk3' 2>/dev/null | wc -l)"
if [ "$PK3_COUNT" -ne 0 ]; then
    echo "FAIL: found $PK3_COUNT .pk3 archive(s) inside $DATA_DIR" >&2
    exit 1
fi
python3 "$HERE/ef_asset_audit.py" --repo "$ROOT" --data "$DATA_DIR"

WORK="$(mktemp -d "${DF3_SMOKE_RUN_ROOT:-${TMPDIR:-/tmp}}/ef-rf-XXXXXX")"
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

USE_NULL_GPU="${DF3_SMOKE_NULL_GPU:-1}"
DISPLAY_NUM=""
LAVAPIPE_ICD=""
if [ "$USE_NULL_GPU" = "0" ]; then
    . "$HERE/xvfb_own.sh"
    df3_xvfb_own "${DF3_SMOKE_DISPLAY:-:96}" "1280x720" || exit 2
    for p in /usr/share/vulkan/icd.d/lvp_icd.x86_64.json /usr/share/vulkan/icd.d/lvp_icd.json; do
        [ -f "$p" ] && { LAVAPIPE_ICD="$p"; break; }
    done
    [ -n "$LAVAPIPE_ICD" ] || { echo "FAIL: missing lavapipe ICD" >&2; exit 2; }
fi

assert_log() {
    local pat="$1" msg="$2" log="$3"
    if ! grep -Eq "$pat" "$log"; then
        echo "FAIL: $msg" >&2
        tail -n 40 "$log" >&2
        exit 1
    fi
}

forbid_log() {
    local pat="$1" msg="$2" log="$3"
    if grep -Eq "$pat" "$log"; then
        echo "FAIL: $msg" >&2
        grep -En "$pat" "$log" | head -n 20 >&2
        exit 1
    fi
}

check_wav() {
    local wav="$1" label="$2"
    python3 - "$wav" "$label" <<'PY'
import math, os, struct, sys
p, label = sys.argv[1], sys.argv[2]
if not os.path.isfile(p) or os.path.getsize(p) < 2048:
    print(f"FAIL [{label}]: missing or tiny OpenAL wav: {p}", file=sys.stderr)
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
vals = struct.unpack(f"<{len(pcm)//4}f", pcm[:(len(pcm)//4)*4]) if bits == 32 else \
       [x / 32768.0 for x in struct.unpack(f"<{len(pcm)//2}h", pcm[:(len(pcm)//2)*2])] if bits == 16 else []
rms = math.sqrt(sum(x*x for x in vals) / len(vals)) if vals else 0.0
print(f"  [{label}] OpenAL wav={len(vals)} samples rms={rms:.5f}")
if len(vals) < 4000 or rms < 0.001:
    print(f"FAIL [{label}]: silent OpenAL audio output", file=sys.stderr)
    sys.exit(1)
PY
}

run_game() {
    local game="$1" map="$2"
    local home="$WORK/home_$game"
    local wav="$WORK/${game}.wav"
    local log="$WORK/${game}.log"
    mkdir -p "$home/$game" "$WORK/xdg"
    printf '[general]\ndrivers = wave\n[wave]\nfile = %s\n' "$wav" > "$WORK/alsoft_${game}.conf"

    local shot_cmd=""
    if [ "$USE_NULL_GPU" = "0" ]; then
        if [ "$game" = "ef2" ]; then
            shot_cmd=$'wait 10\nscript thread cinematic_intro_skipthread\nskipcinematic\nwait 20\nscreenshot_tga rf_ef2'
        else
            shot_cmd=$'wait 10\nskipcinematic\nwait 15\nscreenshot_tga rf_ef1'
        fi
    fi
    cat > "$home/$game/rf.cfg" <<CFG
devmap $map
wait 25
$shot_cmd
save rf_roundtrip
wait 8
load rf_roundtrip
wait 15
quit
CFG

    local extra=()
    local run_env=()
    if [ "$USE_NULL_GPU" = "1" ]; then
        extra+=( --null-gpu )
        run_env=( env -u DISPLAY XDG_RUNTIME_DIR="$WORK/xdg"
                  VK_ICD_FILENAMES=/nonexistent/null-gpu-forbids-vulkan
                  ALSOFT_CONF="$WORK/alsoft_${game}.conf" ALSOFT_DRIVERS=wave )
    else
        extra+=( +set r_mode -1 +set r_customwidth 640 +set r_customheight 360 +set r_fullscreen 0 )
        run_env=( env DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="$WORK/xdg"
                  VK_ICD_FILENAMES="$LAVAPIPE_ICD"
                  ALSOFT_CONF="$WORK/alsoft_${game}.conf" ALSOFT_DRIVERS=wave )
    fi

    set +e
    "${run_env[@]}" timeout -k 10 120 "$ENGINE" "${extra[@]}" \
        +set fs_basepath "$BASEPATH" +set fs_homepath "$home" \
        +set com_game "$game" +set s_initsound 1 +set s_volume 0.8 +set s_musicvolume 0.5 \
        +set com_errorDialog 0 +set con_notifytime 0 \
        +exec rf.cfg > "$log" 2>&1
    local rc=$?
    set -e
    if [ "$rc" -ne 0 ]; then
        echo "FAIL [$game/$map]: engine exited $rc" >&2
        tail -n 40 "$log" >&2
        exit 1
    fi

    forbid_log "\.pk3" "[$game] unexpected .pk3 reference in log" "$log"
    assert_log "paths[[:space:]]+[01] pack\(s\)" "[$game] expected <=1 pack (embedded assets.zip only)" "$log"
    assert_log "Map: ${map} \(data:" "[$game] Ef2Server did not load map ${map}" "$log"
    assert_log "Saved EF2 game to saves/rf_roundtrip\.sav \(map=${map}\)" "[$game] savegame failed" "$log"
    assert_log "Loaded EF2 game from saves/rf_roundtrip\.sav" "[$game] loadgame round-trip failed" "$log"
    assert_log "OpenAL: pool .*, 0 error\(s\)" "[$game] OpenAL errors or missing shutdown" "$log"
    forbid_log "Failed to open savegame|Ef2Server::LoadMap.*failed|Assertion .* failed|AddressSanitizer|LeakSanitizer|runtime error:|VUID-" \
        "[$game] save/load or runtime error detected" "$log"
    check_wav "$wav" "$game/$map"

    if [ "$USE_NULL_GPU" = "0" ]; then
        assert_log "R_LoadWorldMap: loaded level/${map}\.dfw" "[$game] Vulkan renderer did not load level/${map}.dfw" "$log"
        assert_log "ktx2 direct" "[$game] expected direct KTX2 GPU uploads" "$log"
        assert_log "census: nothing left alive at vkDestroyDevice" "[$game] Vulkan resource leak" "$log"
        local shot="$home/$game/screenshots/rf_${game}.tga"
        [ -s "$shot" ] || { echo "FAIL [$game]: missing screenshot $shot" >&2; exit 1; }
        python3 "$HERE/tga_is_a_picture.py" "$shot" 4 >/dev/null
    fi
    echo "  [$game/$map] OK (0 pk3, .dfw+.dfnav+.dfl+.dfscript+.def+save/load+OpenAL)"
}

run_game ef2 "$EF2_MAP"
run_game ef1 "$EF1_MAP"

echo "smoke_retailfree (ef2=$EF2_MAP, ef1=$EF1_MAP, null_gpu=$USE_NULL_GPU): PASS"
