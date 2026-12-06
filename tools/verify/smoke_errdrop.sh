#!/usr/bin/env bash
# BEN-109: ERR_DROP recovery lane (mid-tick G_RunFrame, map load, corrupt save load).
#
# Exercises three real ERR_DROP throw/unwind paths in one process under --null-gpu
# and verifies the engine unwinds cleanly without recursive error, assertion, or
# sanitizer faults, then recovers to a live map and loads a valid save before
# quitting with exit 0:
#   1. Mid-tick G_RunFrame (developer cvar g_debugDropTick=1 throws inside the
#      active entity loop).
#   2. Map load (missing map + truncated 32-byte .bsp header inside CM_LoadMap).
#   3. Corrupt save load (truncated at STRG inside EvaluateFields(GENT) and at
#      GHL2 right after GENT inside ReadGEntities).
#
#   usage: smoke_errdrop.sh <build dir>    (DF3_SMOKE_GAME=ja|jo)
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD="${1:?usage: smoke_errdrop.sh <build dir> [shaders.pak]}"
SHADERS_ARG=("${@:2}")
GAME="${DF3_SMOKE_GAME:-ja}"

WORK="$(mktemp -d "${DF3_SMOKE_RUN_ROOT:-${TMPDIR:-/tmp}}/df3-errdrop-XXXXXX")"
RUN=""
cleanup() {
    rm -rf "$WORK"
    if [ -n "$RUN" ] && [ "${DF3_SMOKE_KEEP_RUN:-0}" != "1" ]; then
        rm -rf "$RUN"
    fi
}
trap cleanup EXIT

cat > "$WORK/capture.sh" <<'CAP'
#!/usr/bin/env bash
printf '%s\n' "$@" > "$PWD/errdrop_argv.txt"
exec "$@"
CAP

echo "=== step 1: build fixture and record clean uncompressed save ($GAME)"
DF3_SMOKE_GAME="$GAME" \
DF3_SMOKE_LEAN=1 \
DF3_SMOKE_NULL_GPU=1 \
DF3_SMOKE_SAVELOAD=1 \
DF3_SMOKE_KEEP_RUN=1 \
DF3_SMOKE_SET="sv_compress_saved_games=0 com_errorDialog=0 ${DF3_SMOKE_SET:-}" \
DF3_SMOKE_WRAP="bash $WORK/capture.sh" \
    bash "$HERE/smoke_headless.sh" "$BUILD" "${SHADERS_ARG[@]}" > "$WORK/setup.log" 2>&1 || {
        tail -n 40 "$WORK/setup.log"
        echo "FAIL: fixture setup run failed"
        exit 1
    }

RUN="$(sed -n 's/.*run directory kept: //p' "$WORK/setup.log" | head -1)"
[ -d "$RUN" ] || { echo "FAIL: fixture setup kept no run directory"; exit 1; }
[ -f "$RUN/errdrop_argv.txt" ] || { echo "FAIL: engine argv was not captured"; exit 1; }

SAV_PATH="$(find "$RUN/user" -name df3_save.sav | head -1)"
[ -f "$SAV_PATH" ] || { tail -n 30 "$RUN/run.log"; echo "FAIL: df3_save.sav was not created"; exit 1; }
SAV_DIR="$(dirname "$SAV_PATH")"
cp "$SAV_PATH" "$SAV_DIR/ben109_good.sav"

echo "=== step 2: synthesize corrupt BSP and mid-ReadGEntities corrupt saves"
python3 - "$RUN" "$SAV_DIR" "$GAME" <<'PY'
import os, struct, sys

run_dir, sav_dir, game_id = sys.argv[1], sys.argv[2], sys.argv[3]

# Corrupt BSP shorter than header (152 bytes) -> CM_LoadMap ERR_DROP
bad_bsp = os.path.join(run_dir, "data", game_id, "maps", "ben109_bad.bsp")
os.makedirs(os.path.dirname(bad_bsp), exist_ok=True)
with open(bad_bsp, "wb") as f:
    f.write(b"NOTABSP\x00" * 4)

good_data = open(os.path.join(sav_dir, "ben109_good.sav"), "rb").read()
tneg_pos = good_data.find(b"TNEG")
if tneg_pos < 0:
    raise SystemExit("FAIL: ben109_good.sav contains no GENT (TNEG) chunk")
tneg_len = struct.unpack_from("<i", good_data, tneg_pos + 4)[0]

# Chunk right after GENT payload + 4-byte checksum is GENT's first sub-chunk
# (STRG = 'GRTS') read inside EvaluateFields(savefields_gEntity) before
# ReadGEntities clears pEnt->ghoul2.
next_chunk = tneg_pos + 8 + tneg_len + 4
if good_data[next_chunk:next_chunk + 4] != b"GRTS":
    raise SystemExit(
        f"FAIL: expected STRG (GRTS) after GENT at {next_chunk}, got {good_data[next_chunk:next_chunk+4]!r}"
    )
with open(os.path.join(sav_dir, "ben109_corrupt_mid_eval.sav"), "wb") as f:
    f.write(good_data[:next_chunk + 4])

ghl2_pos = good_data.find(b"2LHG", tneg_pos)
if ghl2_pos < 0:
    raise SystemExit("FAIL: ben109_good.sav contains no GHL2 (2LHG) chunk after GENT")
with open(os.path.join(sav_dir, "ben109_corrupt_bad_ghl2.sav"), "wb") as f:
    f.write(good_data[:ghl2_pos + 4])
PY

cat > "$RUN/data/$GAME/ben109_run.cfg" <<'CFG'
devmap df3_room
wait 15
set g_debugDropTick 1
wait 15
echo BEN109_AFTER_TICK
devmap df3_room
wait 15
echo BEN109_RECOVERED_TICK
devmap ben109_missing_map
wait 15
echo BEN109_AFTER_MISSING_MAP
devmap ben109_bad
wait 15
echo BEN109_AFTER_BAD_BSP
devmap df3_room
wait 15
echo BEN109_RECOVERED_MAP
load ben109_corrupt_mid_eval
wait 15
echo BEN109_AFTER_SAVE_EVAL
devmap df3_room
wait 15
load ben109_corrupt_bad_ghl2
wait 15
echo BEN109_AFTER_SAVE_GHL2
devmap df3_room
wait 15
load ben109_good
wait 15
echo BEN109_RECOVERED_SAVE
quit
CFG

# Rebuild a clean invocation from the captured setup command line: keep the
# executable, --null-gpu, and +set pairs, drop the setup map/quit commands.
mapfile -t LAUNCH < <(python3 - "$RUN/errdrop_argv.txt" <<'PY'
import sys
argv = [l.rstrip("\n") for l in open(sys.argv[1])]
out = [argv[0]]
i = 1
while i < len(argv):
    a = argv[i]
    if a == "--null-gpu":
        out.append(a)
        i += 1
    elif a == "+set" and i + 2 < len(argv):
        if argv[i + 1] not in ("developer", "com_maxfps"):
            out.extend(argv[i:i + 3])
        i += 3
    else:
        i += 1
# Cap frame rate at 100 Hz (10 ms/frame) so each 'wait 15' (~150 ms) clears
# Com_Error's 100 ms rapid-error escalation window on fast --null-gpu release
# builds while keeping the whole cascade around 1.5 s.
out.extend(["+set", "developer", "1", "+set", "com_maxfps", "100", "+set", "com_errorDialog", "0", "+exec", "ben109_run.cfg"])
for x in out:
    print(x)
PY
)

echo "=== step 3: run mid-tick, map-load, and corrupt-save ERR_DROP cascade"
set +e
(
    cd "$RUN" && \
    env -u DISPLAY -u WAYLAND_DISPLAY \
        VK_ICD_FILENAMES=/nonexistent/null-gpu-forbids-vulkan \
        timeout -k 10 "${DF3_SMOKE_TIMEOUT:-120}" "${LAUNCH[@]}"
) > "$RUN/errdrop.log" 2>&1
rc=$?
set -e

echo "errdrop run exit $rc"
if [ "$rc" != "0" ]; then
    tail -n 50 "$RUN/errdrop.log"
    echo "FAIL: engine exited with $rc during ERR_DROP cascade"
    exit 1
fi

python3 - "$RUN/errdrop.log" <<'PY'
import sys

log = open(sys.argv[1], errors="replace").read()

required = [
    ("mid-tick ERR_DROP", "ERROR: g_debugDropTick: simulated mid-tick ERR_DROP"),
    ("post-tick recovery", "BEN109_RECOVERED_TICK"),
    ("missing-map recovery", "BEN109_AFTER_MISSING_MAP"),
    ("corrupt-BSP ERR_DROP", "ERROR: CM_LoadMap: maps/ben109_bad.bsp is 32 bytes"),
    ("post-map recovery", "BEN109_RECOVERED_MAP"),
    ("corrupt-save mid-EvaluateFields ERR_DROP", "ERROR: SG: Chunk (STRG) declares more than the file holds"),
    ("corrupt-save GHL2 ERR_DROP", "ERROR: SG: Chunk (GHL2) declares more than the file holds"),
    ("post-save recovery + clean reload", "BEN109_RECOVERED_SAVE"),
]
forbidden = [
    "recursive error",
    "Sys_Error",
    "AddressSanitizer",
    "UndefinedBehaviorSanitizer",
    "Assertion `",
]

fail = 0
for label, needle in required:
    if needle not in log:
        print(f"FAIL: missing {label}: {needle!r}")
        fail = 1
for needle in forbidden:
    if needle in log:
        print(f"FAIL: forbidden diagnostic in log: {needle!r}")
        fail = 1

if fail:
    print("--- log tail ---")
    print("\n".join(log.splitlines()[-40:]))
    sys.exit(1)

print("OK: ERR_DROP recovered cleanly from mid-tick, map-load (missing + bad BSP), and corrupt-save (STRG + GHL2)")
PY
