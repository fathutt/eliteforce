#!/usr/bin/env bash
# One tape, recorded and played back - DET-03.
#
# The smokesave run is recorded with journal 1: every event the engine was
# given, the configs it read, its random seed and periodic world CRCs go to
# journal.dfr and journaldata.dat. Then the same command line runs again in the
# same folder with journal 2, which verifies the tape header (build hash, game)
# and periodic world CRCs as it plays back, and the saved games the two runs
# wrote are compared chunk by chunk (sav_compare.py, which leaves out only CMTM,
# the wall-clock time of the save).
#
# What passing says: the world the game arrived at depends on the tape and on
# nothing else the machine did - not the frame times the scheduler handed out,
# not the clock, not where the loader put the module. What it does not say:
# retail maps or a tape recorded by a person. Outcast is the same lane with
# DF3_SMOKE_GAME=jo (smokejoreplay), since save format 17 frames its chunks
# the way sav_compare.py walks them.
#
# THE CONTROL. DF3_REPLAY_CONTROL=1 plays the second run back with journal 0,
# i.e. lives it again instead of replaying it, and the lane must then FAIL: if
# a live rerun also matches, the fixture is too quiet for the comparison to
# mean anything. Measured when the lane was written (22 September): the tape
# matched and the live rerun did not.
#
# PLAYED BACK ON A DIFFERENT MACHINE. DF3_REPLAY_SET="name=value ..." changes
# those +set values on the playback's command line - s_initsound=0 plays a
# tape recorded with the sound on back with no sound system at all, which is
# what the bench does with a tape a player sends. The recording is not touched.
#
# ON A MAP THE BENCH DID NOT WRITE. The recording is the smokesave run unless
# DF3_REPLAY_SAVELOAD=0, and then the saves are whatever DF3_SMOKE_MAPSTEPS
# took. DF3_REPLAY_ANY_RECORDING=1 goes on when the recording's own checks
# fail - they are written for the fixture, and on a retail map some of them
# will; what this lane needs from the recording is a tape and saves, not a pass.
#
#   usage: smoke_replay.sh <build dir>      (DF3_SMOKE_* as for smoke_headless.sh)
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD="${1:?usage: smoke_replay.sh <build dir>}"
REPLAY_DISPLAY="${DF3_REPLAY_DISPLAY:-:115}"
MODE=2
[ "${DF3_REPLAY_CONTROL:-0}" = "1" ] && MODE=0

WORK="$(mktemp -d "${DF3_SMOKE_RUN_ROOT:-${TMPDIR:-/tmp}}/df3-replay-XXXXXX")"
cleanup() { [ -n "${XVFB_PID:-}" ] && kill "$XVFB_PID" 2>/dev/null || true; rm -rf "$WORK"; }
trap cleanup EXIT

# The wrapper writes the engine's argv and the environment it ran in next to
# it, so the playback can be the same command line and not a reconstruction.
cat > "$WORK/capture.sh" <<'CAP'
#!/usr/bin/env bash
printf '%s\n' "$@" > "$PWD/replay_argv.txt"
env | grep -E '^(XDG_RUNTIME_DIR|LP_NUM_THREADS|VK_ICD_FILENAMES|SDL_AUDIODRIVER)=' > "$PWD/replay_env.txt" || true
exec "$@"
CAP

echo "=== the recording, with journal 1"
REPLAY_VID_RESTART="${DF3_REPLAY_VID_RESTART:-${DF3_REPLAY_SAVELOAD:-1}}"
DF3_SMOKE_SAVELOAD="${DF3_REPLAY_SAVELOAD:-1}" DF3_SMOKE_KEEP_RUN=1 \
DF3_SMOKE_REPLAY_VID_RESTART="$REPLAY_VID_RESTART" \
DF3_SMOKE_SET="journal=1 sv_compress_saved_games=0 ${DF3_SMOKE_SET:-}" \
DF3_SMOKE_WRAP="bash $WORK/capture.sh" \
    bash "$HERE/smoke_headless.sh" "$BUILD" | tee "$WORK/record.log" || {
        [ "${DF3_REPLAY_ANY_RECORDING:-0}" = "1" ] || { echo "FAIL: the recording itself failed"; exit 1; }
        echo "(the recording's own checks failed; DF3_REPLAY_ANY_RECORDING=1, going on)"
    }

RUN="$(sed -n 's/.*run directory kept: //p' "$WORK/record.log" | head -1)"
[ -d "$RUN" ] || { echo "FAIL: the recording kept no run folder"; exit 1; }
trap 'cleanup; [ "${DF3_SMOKE_KEEP_RUN:-0}" = "1" ] || rm -rf "$RUN"' EXIT
SAVES="$(dirname "$(find "$RUN/user" -name journal.dfr | head -1)")/saves"
[ -f "$RUN/replay_argv.txt" ] || { echo "FAIL: the recording's command line was not captured"; exit 1; }
[ -d "$SAVES" ] || { echo "FAIL: the recording wrote no journal or no saves"; exit 1; }
# Beside the run, not in $WORK: a kept run has to keep both sides of the
# comparison, or a failure leaves only the half that did not explain itself.
mkdir -p "$RUN/recorded"; cp "$SAVES"/*.sav "$RUN/recorded/"
rm -f "$SAVES"/*.sav
echo "recorded: $(stat -c %s "$(dirname "$SAVES")/journal.dfr") bytes of events, $(ls "$RUN/recorded" | wc -l) save(s)"

echo "=== the playback: the same command line with journal $MODE"
mapfile -t ARGS < "$RUN/replay_argv.txt"
for i in "${!ARGS[@]}"; do
    [ "${ARGS[$i]}" = "journal" ] && ARGS[$((i + 1))]="$MODE"
done
for pair in ${DF3_REPLAY_SET:-}; do
    name="${pair%%=*}" value="${pair#*=}" found=0
    for i in "${!ARGS[@]}"; do
        if [ "${ARGS[$i]}" = "+set" ] && [ "${ARGS[$((i + 1))]:-}" = "$name" ]; then
            ARGS[$((i + 2))]="$value"; found=1
        fi
    done
    [ "$found" = 1 ] || ARGS+=( +set "$name" "$value" )
    echo "playback: $name $value"
done
REPLAY_NULL_GPU=0
for arg in "${ARGS[@]}"; do
    if [ "$arg" = "--null-gpu" ] || [ "$arg" = "r_nullGpu" ]; then
        REPLAY_NULL_GPU=1
        break
    fi
done
if [ "$REPLAY_NULL_GPU" = "1" ]; then
    set +e
    ( cd "$RUN" && set -a && . "$RUN/replay_env.txt" && set +a \
        && env -u DISPLAY VK_ICD_FILENAMES=/nonexistent/null-gpu-forbids-vulkan \
        timeout -k 10 "${DF3_SMOKE_TIMEOUT:-1800}" "${ARGS[@]}" ) > "$RUN/replay.log" 2>&1
    status=$?
    set -e
else
    # Through xvfb_own.sh like every other lane, not a bare Xvfb on a fixed number:
    # with --jobs the Academy and Outcast replays run at the same time, both asked
    # for :115, and the second one's playback drew on the first one's server until
    # that one's cleanup killed it.
    . "$HERE/xvfb_own.sh"
    df3_xvfb_own "$REPLAY_DISPLAY" 1280x720 || { echo "FAIL: no display for the playback"; exit 1; }
    REPLAY_DISPLAY="$DISPLAY_NUM"
    set +e
    ( cd "$RUN" && set -a && . "$RUN/replay_env.txt" && set +a && export DISPLAY="$REPLAY_DISPLAY" \
        && timeout -k 10 "${DF3_SMOKE_TIMEOUT:-1800}" "${ARGS[@]}" ) > "$RUN/replay.log" 2>&1
    status=$?
    set -e
fi
echo "playback exit $status"
[ "$status" = 0 ] || { tail -n 20 "$RUN/replay.log"; echo "FAIL: the playback did not finish"; exit 1; }

# DET-07: verify the game RNG seed is logged on both recording and playback,
# and matches identically when replaying a tape (MODE=2).
REC_SEEDS="$(sed -n 's/.*game random seed: \(-\?[0-9][0-9]*\).*/\1/p' "$RUN/run.log" | tr '\n' ' ' | sed 's/ $//')"
REP_SEEDS="$(sed -n 's/.*game random seed: \(-\?[0-9][0-9]*\).*/\1/p' "$RUN/replay.log" | tr '\n' ' ' | sed 's/ $//')"
[ -n "$REC_SEEDS" ] || { echo "FAIL: recording log has no 'game random seed:' line"; exit 1; }
[ -n "$REP_SEEDS" ] || { echo "FAIL: playback log has no 'game random seed:' line"; exit 1; }
if [ "$MODE" = 2 ] && [ "$REC_SEEDS" != "$REP_SEEDS" ]; then
    echo "FAIL: game random seed mismatch: recorded '$REC_SEEDS' vs replay '$REP_SEEDS'"
    exit 1
fi
echo "game random seed(s): recorded=[$REC_SEEDS] playback=[$REP_SEEDS]"

# DET-10: verify periodic world CRCs were recorded and verified on playback.
REC_CRCS="$(sed -n 's/.*journal: \([0-9][0-9]*\) world CRC sample(s) recorded.*/\1/p' "$RUN/run.log" | tail -1)"
[ -n "$REC_CRCS" ] && [ "$REC_CRCS" -ge 1 ] || { echo "FAIL: recording logged no world CRC samples (got '${REC_CRCS:-none}')"; exit 1; }
if [ "$MODE" = 2 ]; then
    REP_CRCS="$(sed -n 's/.*journal: \([0-9][0-9]*\) world CRC sample(s) verified.*/\1/p' "$RUN/replay.log" | tail -1)"
    [ -n "$REP_CRCS" ] && [ "$REP_CRCS" = "$REC_CRCS" ] || {
        echo "FAIL: world CRC count mismatch: recorded=${REC_CRCS} vs verified=${REP_CRCS:-none}"
        exit 1
    }
    echo "world CRC samples: recorded=${REC_CRCS} verified=${REP_CRCS}"
fi

# DET-06: verify mid-tape vid_restart actually tore down and re-initialized
# the renderer in both recording and playback, and produced the post-restart save.
if [ "$REPLAY_VID_RESTART" = "1" ]; then
    REC_RINITS="$(grep -c -- '----- R_Init -----' "$RUN/run.log" || true)"
    REP_RINITS="$(grep -c -- '----- R_Init -----' "$RUN/replay.log" || true)"
    [ "${REC_RINITS:-0}" -ge 2 ] || { echo "FAIL: recording logged only ${REC_RINITS:-0} R_Init(s) (expected >= 2 for mid-tape vid_restart)"; exit 1; }
    [ "${REP_RINITS:-0}" -ge 2 ] || { echo "FAIL: playback logged only ${REP_RINITS:-0} R_Init(s) (expected >= 2 for mid-tape vid_restart)"; exit 1; }
    [ -f "$RUN/recorded/df3_after_vid.sav" ] || { echo "FAIL: recording did not write df3_after_vid.sav after vid_restart"; exit 1; }
    echo "mid-tape vid_restart R_Init count: recorded=${REC_RINITS} playback=${REP_RINITS}"
fi

fail=0
for f in "$RUN/recorded"/*.sav; do
    name="$(basename "$f")"
    if [ ! -f "$SAVES/$name" ]; then
        echo "FAIL: the playback wrote no $name"; fail=1; continue
    fi
    echo "--- $name"
    python3 "$HERE/sav_compare.py" "$f" "$SAVES/$name" || fail=1
done
if [ "$MODE" = 0 ]; then
    [ "$fail" = 1 ] && { echo "OK: the control lived the run again and the saves differ, as they must"; exit 0; }
    echo "FAIL: a live rerun wrote the same saves as the recording, so matching says nothing"; exit 1
fi
[ "$fail" = 0 ] || { echo "FAIL: the playback arrived at a different world from the same tape"; exit 1; }
echo "OK: one tape, the same world: every save the playback wrote matches the recording's"
