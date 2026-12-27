#!/usr/bin/env bash
# Run what CI runs, here, before pushing.
#
# This exists because the alternative was discovered the expensive way: a fix
# pushed, fifteen minutes of waiting, a failure in a configuration nobody built
# locally, another fix. Release built here and Debug only in CI is how the
# ragdoll debug callbacks - dead code in every build anyone had run - stayed
# broken across three pushes.
#
# TWO RUNS, NOT ONE.
#
#   local.sh          the lanes: the whole tree in Release, the unit tests, the
#                     policy gates and every headless engine run
#   local.sh full     all of that plus the heavy builds - Debug, the MinGW
#                     cross-build, the sanitizer build and its run
#
# Split after measuring: those four cost 1446 s of an 8070 s run, and not one of
# them is a lane. What they catch is build-level, and it does not change between
# two edits to a lane or to gamecode. The rule for when to run "full" is the same
# as for bundles: before anything is called verified, and when a large theme is
# closed. Named stages still work - "local.sh smokelimbs smokejo" runs those two
# and nothing else, which is the right thing after a small change.
#
# TEST PYRAMID (BEN-111 / BEN-112):
#   1. Pure logic tests live in tests/CMakeLists.txt (ctest -jN, ~3s).
#   2. Behavioural lanes (saves, replays, ICARUS, gamecmd, physics, limbs,
#      strings, config, input, manifest) run under --null-gpu (no Xvfb, no
#      Vulkan/lavapipe, ~0.5-1.5s each; override with DF3_SMOKE_NULL_GPU=0).
#   3. Render and UI lanes run under lavapipe + Vulkan validation (base smoke /
#      smokejo + targeted visual lanes; use --jobs 12 and lane_queue.py affected).
#
# What it covers:
#   policy      the ascii, layering, interface, source-list, string, cvar and
#               per-game-branch gates, the MSVC dialect traps, and actionlint
#   release     the whole tree, Release
#   debug       the whole tree, Debug: different code is compiled, and it is
#               the configuration nobody looks at until it fails
#   windows     a MinGW-w64 cross-build. Not MSVC, but it compiles every
#               #ifdef _WIN32 branch in the tree against real Windows headers -
#               a whole platform's worth of code whose first compiler used to be
#               fifteen minutes away in CI
#   sanitizers  Debug with asan and ubsan, which is what the CI job builds
#   tests       the unit tests, including the font atlas generator's, which
#               redraws its own output and compares it against the bitmap it
#               was built from
#   smoke       the engine drawing frames on the Vulkan renderer, headless,
#               under the validation layer
#   smokeweather the retail weather system, which nothing had ever run
#   smokenoqueue the same run with r_uploadQueue 0, which is the other texture
#               upload path. It used to be a build option and so was compiled
#               and never run; now the bench takes the branch
#   smokelightvolume the hand-built light beam retail maps carry under every
#               lamp: recognised by what the material does, drawn, and dropped
#               by r_fakeLightVolumes without dropping anything else
#   smokeshadowmap the shadow map filled from a dynamic light, read back through
#               the corner debug view
#   smoketonemap the tone curve between the scene and the interface, measured on
#               the one thing in the fixture that goes over one
#   smokewide   the same at 32:9, where the interface's arithmetic is checked
#               against the picture: at 4:3 the fitted frame is the whole window
#               and a wrong mapping looks exactly like a right one
#   smokejo    the same run as Jedi Outcast: the same binary with com_game set
#               and src/game/jo/game beside it. Not a duplicate of the run above:
#               the string packages, the whole of src/game/jo/cgame and every
#               Com_IsOutcast() branch in shared code are only reached here, and
#               the first time it was run it found a new[]/delete mismatch that
#               corrupted the heap on every JK2 shutdown. It reaches the map,
#               which took a generated skeleton: JK2 hard-codes "kyle" as the
#               player model and errors on a missing animation set
#   smokesave   the same run plus a savegame round trip: save in the map, load
#               it back, and check the frame that comes out. Until the Ghoul2
#               serialisers were ported from single-player, saving wrote no
#               chunk and loading dereferenced a null pointer
#   smokereplay the smokesave run recorded with journal 1 and played back
#               with journal 2 in the same folder, and every save the two wrote
#               compared chunk by chunk (tools/verify/smoke_replay.sh). The
#               first run found stack bytes and a pointer half in every save
#   smokejoreplay  the same tape as Jedi Outcast. Waited for save format 17:
#               until then an Outcast chunk was framed differently and the
#               comparison could not walk the file
#   smokesan    the same run against the sanitizer build. Building sanitizers
#               and never running them checks nothing: the first time this was
#               run it reported two misaligned accesses in the zone allocator,
#               on the first allocation the engine makes
#   fog         the fixture with a fog volume in it, drawn with the fog pass off
#               and on from one standing position. RB_FogPass had never run in a
#               headless test; the fog is in its own lane because a global fog
#               repaints the clear colour and moves every other colour check
#   prepass     the fixture drawn twice, with the depth pre-pass off and on, and
#               the two sets of frames compared. It is a change that must not
#               change the picture, and "the map still loads" cannot tell that
#               from a wall that has gone missing behind the camera
#   badbsp      the same fixture with one field of it broken, twenty-two times
#               over, checking that the engine refuses it with a message instead
#               of reading past the end of a lump. The only lane here that asks
#               what happens when the DATA is wrong rather than the code
#
# What it cannot cover: MSVC itself - its dialect and its linker. That used to
# be read as "Windows", which is a much larger thing; the windows stage compiles
# the platform's code here, so what is left to fail remotely is only what is
# specific to Microsoft's compiler.
#
# That remainder is not left to chance either. Every time MSVC rejects a shape
# that every compiler here accepts, the shape goes into check_msvc.py and the
# policy stage catches the next one in two seconds instead of twenty minutes.
#
# Usage:
#   tools/ci/local.sh [stage ...]        default: all of them, in this order

set -uo pipefail

ROOT="${DF3_LOCAL_ROOT:-$(cd "$(dirname "$0")/../.." && pwd)}"

# THIS SCRIPT RUNS FROM A COPY OF ITSELF, for the same reason
# tools/verify/smoke_headless.sh does and with more at stake.
if [ -z "${DF3_LOCAL_SELFCOPY:-}" ]; then
    _self_copy="$( mktemp "${TMPDIR:-/tmp}/df3-local-XXXXXX.sh" )"
    cp "$0" "$_self_copy"
    export DF3_LOCAL_SELFCOPY="$_self_copy"
    export DF3_LOCAL_ROOT="$ROOT"
    bash "$_self_copy" "$@"
    _rc=$?
    rm -f "$_self_copy"
    exit "$_rc"
fi
if [ -n "${DF3_LOCAL_BUILD_ROOT:-}" ]; then
    BUILD_ROOT="$DF3_LOCAL_BUILD_ROOT"
elif [ -n "${CI:-}" ]; then
    BUILD_ROOT="/tmp/df3-local"
else
    BUILD_ROOT="${HOME}/df3build"
fi
if [ -z "${DF3_SMOKE_RUN_ROOT:-}" ] && [ -z "${CI:-}" ]; then
    export DF3_SMOKE_RUN_ROOT="${HOME}/df3work/runs"
    mkdir -p "$DF3_SMOKE_RUN_ROOT"
fi
JOBS="${JOBS:-$(nproc)}"

# One place for what CMake fetches, shared by every build tree here.
#
# Without it each of the five trees clones RmlUi and Vulkan-Headers for itself,
# and any one of those clones can fail on its own. It did: a 502 from the proxy
# took out the sanitizer configure, and with it smokesan, which runs against the
# binary that configure would have built. Two stages lost to one transient
# network error in a run that was otherwise green.
if [ -n "${DF3_DEPS_DIR:-}" ]; then
    export DF3_DEPS_DIR
elif [ -z "${CI:-}" ] && [ -d "${HOME}/df3-deps" ]; then
    export DF3_DEPS_DIR="${HOME}/df3-deps"
else
    export DF3_DEPS_DIR="$BUILD_ROOT/deps"
fi

# AND ONE LOCK OVER IT, BECAUSE A CONFIGURE CAN DELETE WHAT A BUILD IS READING.
DEPS_LOCK="${TMPDIR:-/tmp}/df3-configure.lock"

# Exclusive: this may rewrite the shared dependency sources.
deps_write() {
    if command -v flock >/dev/null 2>&1; then
        flock "$DEPS_LOCK" "$@"
    else
        "$@"
    fi
}

# Shared: this only reads them, and two of these may run at once.
deps_read() {
    if command -v flock >/dev/null 2>&1; then
        flock -s "$DEPS_LOCK" "$@"
    else
        "$@"
    fi
}

# And a way to answer the fetch from a tarball, for a machine whose network
# gave up. Empty on every machine that does not set DF3_DEPS_SEED_DIR, which is
# all of them by default - see tools/ci/seed_deps.py for what it refuses.
#
# Computed once, before any stage runs, because a seed that cannot prove it is
# the pinned version must stop the sweep HERE rather than in the middle of the
# fourth configure with three stages already spent.
SEED_ARGS=( )
if [ -n "${DF3_DEPS_SEED_DIR:-}" ]; then
    seed_out=$( python3 "$ROOT/tools/ci/seed_deps.py" "$DF3_DEPS_DIR" "$ROOT" ) || {
        echo "the dependency seed in $DF3_DEPS_SEED_DIR was refused" >&2
        exit 1
    }
    while IFS= read -r line; do
        [ -n "$line" ] && SEED_ARGS+=( "$line" ) && echo "  seeded: $line"
    done <<< "$seed_out"
fi

# The heavy builds, kept apart from the lanes on purpose.
BUILD_STAGES=( sanitizers debug smokesan )

LANE_STAGES=( policy release windows tests smoke smokedebug smokenoqueue smokelightvolume smoketonemap smokeshadowmap smokewide smokejo smokesave smokejosave smokereplay smokejoreplay smokeskin smokeskinshift smokelightmap smokehdrlightmap smokegamecmd smokecloud smokemapent smokemenumodel smokemenulight smokepbrchar smokevidrestart smokebloom smokescene smokeao smokevsync smokeresize smokemsaa smokepicmip smokecubemap smokealltargets smokedebugviews smokerml smokermlmenu smokermlsettings smokejormlsettings smokefrontmenu smokedatapad smokeicons smokegoggles smokeshield smokescripta smokescriptb smokejoscripta smokejoscriptb smokenav smoketurn smokeminlight smokegridhot smokesun smokelimbs smokejolimbs smokecutscene smokejocutscene smokeskyclouds smokeshipsky smokebackdrop smokesaveleak smokelevelreset smokejolevelreset smokeerrdrop smokejoerrdrop smokeselect smokevertcolor smokemanifest smokenomanifest smokesdlkey smokeconfig smokeoverride smokeoverrideloose smokeoverrideearly smokeoverrideswapped smokesuffixmap smokesuffixnone smoketransparency smokecluster smokeprofile smokesoftparticles smokewater smokewatersoftoff smokewatersky smokewatermirror smokewaterstages smokewaterfall smokewatersteep smokestrings smokeuiloc smokeweather smoketcmod smokedeform smokephys smokephysshaded smokepak smokedfwgeo smokeretailfree smokereference cmake4 internallibs internalpak internalimages move prepass fog noassets )

# A SLICE OF THE LANES, for a machine that has more than one of itself.
LOCAL_JOBS=""
if [ "${1:-}" = "--jobs" ] && [ -n "${2:-}" ]; then
    LOCAL_JOBS="$2"
    shift 2

    case "$LOCAL_JOBS" in
        [1-9]|[1-9][0-9]) ;;
        *) echo "--jobs wants a number, not $LOCAL_JOBS" >&2; exit 2 ;;
    esac
fi

SHARD_INDEX=""
SHARD_COUNT=""
if [ "${1:-}" = "--shard" ] && [ -n "${2:-}" ]; then
    SHARD_INDEX="${2%%/*}"
    SHARD_COUNT="${2##*/}"
    shift 2

    case "$SHARD_INDEX/$SHARD_COUNT" in
        [0-9]*/[0-9]*) ;;
        *) echo "--shard wants N/M, not $SHARD_INDEX/$SHARD_COUNT" >&2; exit 2 ;;
    esac

    if [ "$SHARD_INDEX" -lt 1 ] || [ "$SHARD_INDEX" -gt "$SHARD_COUNT" ]; then
        echo "--shard $SHARD_INDEX/$SHARD_COUNT is out of range" >&2
        exit 2
    fi
fi

STAGES=( "$@" )
if [ "${#STAGES[@]}" -eq 0 ]; then
    STAGES=( "${LANE_STAGES[@]}" )
elif [ "${#STAGES[@]}" -eq 1 ] && [ "${STAGES[0]}" = "full" ]; then
    STAGES=( "${LANE_STAGES[@]}" "${BUILD_STAGES[@]}" )
fi

# THE BENCH IS SHARED, AND ONLY A RUN THAT USES IT TAKES THE LOCK.
_bench_note=""
for stage in "${STAGES[@]}"; do
    case "$stage" in
        smoke*|noassets|fog|move|prepass|internalpak|internalimages)
            _bench_note="${#STAGES[@]} stage(s), first $stage"
            break
            ;;
    esac
done
# A SHARD OF --jobs RUNS UNDER ITS PARENT'S LOCK, and must not ask for it.
if [ -n "$_bench_note" ]; then
    . "$ROOT/tools/ci/bench_lock.sh"
    if [ -n "${DF3_BENCH_LOCK_PARENT:-}" ] \
       && head -n 1 "$DF3_BENCH_LOCK" 2>/dev/null | grep -q "pid=$DF3_BENCH_LOCK_PARENT "; then
        :
    else
        df3_bench_lock "$_bench_note" || exit 2
    fi
fi

if [ -n "$SHARD_COUNT" ]; then
    SHARD_STAGES=()
    n=0
    for stage in "${STAGES[@]}"; do
        case "$stage" in
            policy|release|tests)
                # Not lanes. The build has to happen on every machine anyway -
                # each one gets a bare checkout - and policy and tests are
                # seconds, so they ride along with the first shard and are not
                # dealt out.
                # DF3_LOCAL_NO_BUILD is set by --jobs, which has already
                # built once for all of the shards. Without it every shard
                # builds, which is right on CI - each shard is a bare machine -
                # and is six ninjas in one directory here.
                if [ "${DF3_LOCAL_NO_BUILD:-0}" = "1" ]; then
                    continue
                fi

                if [ "$SHARD_INDEX" -eq 1 ] || [ "$stage" = "release" ]; then
                    SHARD_STAGES+=( "$stage" )
                fi
                continue
                ;;
        esac

        # STAGES THAT DEPEND ON EACH OTHER ARE DEALT AS ONE CARD.
        case "$stage" in
            internalpak|internalimages)
                continue
                ;;
        esac

        n=$(( n + 1 ))
        if [ $(( ( n - 1 ) % SHARD_COUNT + 1 )) -eq "$SHARD_INDEX" ]; then
            SHARD_STAGES+=( "$stage" )

            if [ "$stage" = "internallibs" ]; then
                for follower in internalpak internalimages; do
                    for wanted in "${STAGES[@]}"; do
                        if [ "$wanted" = "$follower" ]; then
                            SHARD_STAGES+=( "$follower" )
                            break
                        fi
                    done
                done
            fi
        fi
    done

    STAGES=( "${SHARD_STAGES[@]}" )
    printf 'shard %s of %s: %s stage(s)\n' "$SHARD_INDEX" "$SHARD_COUNT" "${#STAGES[@]}"
fi

# The fan-out, and it happens before anything else runs.
#
# Build and the two cheap checks first and once, because every shard would
# otherwise do them and the build cannot be done six times in one directory.
# Then N copies of this script, each with a slice, each writing its own log; the
# logs are printed in order at the end so the output reads like one run rather
# than six interleaved ones.
if [ -n "$LOCAL_JOBS" ]; then
    if ! bash "$0" policy release tests; then
        echo "the build or the checks failed, so no lanes were run" >&2
        exit 1
    fi

    # THE LANES AS ONE QUEUE, the longest first - tools/ci/lane_queue.py, and
    # its header says why.
    if [ "${DF3_QUEUE_CHEAP:-1}" = "1" ]; then
        export DF3_SMOKE_CHEAP=1
    fi
    QUEUE_LOGS="${DF3_LOCAL_LOG_DIR:-$BUILD_ROOT/queue}"
    QUEUE_STAGES=()
    for stage in "${STAGES[@]}"; do
        case "$stage" in
            policy|release|tests) ;;
            *) QUEUE_STAGES+=( "$stage" ) ;;
        esac
    done
    if [ "${#QUEUE_STAGES[@]}" -eq 0 ]; then
        echo "all stages passed (MSVC itself is not among them - see the note at the top)"
        exit 0
    fi

    export DF3_BENCH_LOCK_PARENT=$$
    python3 "$ROOT/tools/ci/lane_queue.py" run \
        --jobs "$LOCAL_JOBS" \
        --local "$0" \
        --log-dir "$QUEUE_LOGS" \
        --times "$BUILD_ROOT/lane_times.tsv" \
        --image-threads "${DF3_QUEUE_IMAGE_THREADS:-2}" \
        ${DF3_LANE_MAP:+--map "$DF3_LANE_MAP"} \
        "${QUEUE_STAGES[@]}"
    exit $?
fi

failed=()
# A stage that RETURNS ZERO WITHOUT CHECKING ANYTHING appends here, and the
# last line of the run names them. Printing it mid-lane is not enough: the
# workflows skip has now been skimmed past twice, once by CI going red on two
# shellcheck findings nothing local had read, and once by me, in a 4067-line
# log whose final line said "all stages passed". That sentence is the one
# people act on, so that sentence is where the hole has to appear.
unchecked=()
stage_seconds=()
RUN_STARTED=$( date +%s )

# THE BASE RUNS IN ITS OWN LANES, NOT IN EVERY LANE. See DF3_SMOKE_LEAN in
# tools/verify/smoke_headless.sh: every lane from here is lean unless it says
# otherwise, and the lanes that are the base - on this build, on the debug
# build, through a pk3, without the upload queue, on the bundled libraries -
# say otherwise. A caller can set DF3_SMOKE_LEAN=0 to run every lane whole.
export DF3_SMOKE_LEAN="${DF3_SMOKE_LEAN:-1}"
# Cheap drawing by default for targeted runs as well as --jobs queues (BEN-111).
# Lanes whose own checks depend on MSAA/AO/shadows/water/etc. still refuse it
# automatically in smoke_headless.sh; DF3_SMOKE_CHEAP=0 or DF3_QUEUE_CHEAP=0
# restores full drawing.
if [ -z "${DF3_SMOKE_CHEAP:-}" ]; then
    export DF3_SMOKE_CHEAP="${DF3_QUEUE_CHEAP:-1}"
fi
# Every stage says how long it took, and there is a table at the end.
run() {
    local name="$1"; shift
    local start finish

    printf '\n=== %s ===\n' "$name"
    start=$( date +%s )

    if "$@"; then
        finish=$( date +%s )
        printf '  ok (%ss)\n' "$(( finish - start ))"
    else
        finish=$( date +%s )
        printf '  FAILED (%ss)\n' "$(( finish - start ))"
        failed+=( "$name" )
    fi

    stage_seconds+=( "$(( finish - start )) $name" )
}

# ccache, when the machine has it, and it is worth explaining why rather than
# leaving it as a habit.
CACHE_LAUNCHER=()
if command -v ccache >/dev/null; then
    CACHE_LAUNCHER=( -DCMAKE_C_COMPILER_LAUNCHER=ccache
                     -DCMAKE_CXX_COMPILER_LAUNCHER=ccache )
elif command -v sccache >/dev/null; then
    # What CI has. Named here rather than passed in from the workflow so that
    # the workflow and a person run the same command: a build configured
    # differently on the two is a build whose failures do not transfer.
    CACHE_LAUNCHER=( -DCMAKE_C_COMPILER_LAUNCHER=sccache
                     -DCMAKE_CXX_COMPILER_LAUNCHER=sccache )
fi

configure() {
    local dir="$1"; shift

    # A CACHE THAT DOES NOT MATCH WHAT WE ARE ASKING FOR IS THROWN AWAY.
    if [ -f "$dir/CMakeCache.txt" ]; then
        local cached gen why=""
        cached=$( sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$dir/CMakeCache.txt" )
        gen=$( sed -n 's/^CMAKE_GENERATOR:INTERNAL=//p' "$dir/CMakeCache.txt" )

        if [ -n "$cached" ] && [ "$cached" != "$ROOT" ]; then
            why="it was configured from $cached, not $ROOT"
        elif [ -n "$gen" ] && [ "$gen" != "Ninja" ]; then
            why="it was configured with $gen, not Ninja"
        fi

        if [ -n "$why" ]; then
            echo "  the build tree in $dir is being started again: $why"
            rm -rf "$dir"
        fi
    fi

    # HOW OLD IS THIS TREE - three dates in the log header, and nothing else.
    if [ -f "$dir/CMakeCache.txt" ]; then
        local cache_when objects_all oldest newest
        cache_when=$( date -u -r "$dir/CMakeCache.txt" '+%Y-%m-%d %H:%M' 2>/dev/null || echo "unknown" )
        objects_all=$( find "$dir" -name '*.o' 2>/dev/null | wc -l )

        if [ "$objects_all" -gt 0 ]; then
            oldest=$( find "$dir" -name '*.o' -printf '%T@\n' 2>/dev/null | sort -n | head -1 | cut -d. -f1 )
            newest=$( find "$dir" -name '*.o' -printf '%T@\n' 2>/dev/null | sort -n | tail -1 | cut -d. -f1 )
            oldest=$( date -u -d "@$oldest" '+%Y-%m-%d %H:%M' 2>/dev/null || echo "unknown" )
            newest=$( date -u -d "@$newest" '+%Y-%m-%d %H:%M' 2>/dev/null || echo "unknown" )
            echo "  build tree: configured $cache_when UTC, $objects_all object(s), oldest $oldest, newest $newest"
        else
            echo "  build tree: configured $cache_when UTC, no objects yet"
        fi
    else
        echo "  build tree: none yet, this one is cold"
    fi

    # ONE CONFIGURE AT A TIME, AND THE REASON IS A DIRECTORY THEY ALL SHARE.
    deps_write cmake -S "$ROOT" -B "$dir" -G Ninja \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON "${CACHE_LAUNCHER[@]}" \
        "${SEED_ARGS[@]}" "$@" >/dev/null
}

stage_policy() {
    # The self-test of the damaged-file check first, because a build tree it
    # cannot judge is worse than no check: it prints a zero and the zero is
    # believed. --check damages a real object on purpose and refuses to pass
    # unless both judges go red on it.
    python3 "$ROOT/tools/verify/check_toolchain_noise.py" --check &&
    python3 "$ROOT/tools/ci/check_ascii.py" "$ROOT" &&
    # Line endings before content. When a Windows git rewrote the whole
    # checkout to CRLF, check_retail went red on thirty "this file grew"
    # lines and the repair it names - update the baseline - would have
    # blessed the conversion. This one says what actually happened.
    python3 "$ROOT/tools/ci/check_eol.py" &&
    python3 "$ROOT/tools/ci/check_filemodes.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_dfscript.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_dfscripts.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_retail.py" &&
    python3 "$ROOT/tools/ci/check_layering.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_game_shared.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_anim_table.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_shared_includes.py" &&
    python3 "$ROOT/tools/ci/check_bind_defaults.py" &&
    python3 "$ROOT/tools/ci/check_itemlist_scans.py" &&
    python3 "$ROOT/tools/ci/check_tool_paths.py" &&
    python3 "$ROOT/tools/ci/check_eflags.py" &&
    python3 "$ROOT/tools/ci/check_weapon_tables.py" "$ROOT" &&
    ( cd "$ROOT" && python3 "$ROOT/tools/shadergen/shadergen.py" verify --strict ) &&
    python3 "$ROOT/tools/ci/check_interface.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_sources.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_case_collisions.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_names.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_strings.py" "$ROOT" &&

    # The four .dat loaders, where a bound written as a number guarded nothing
    # twelve times and guarded by coincidence thirty-six times. Its own file
    # rather than a fifth family in check_strings.py: that one is a ratchet
    # over the whole tree and this is an absolute rule over four files.
    python3 "$ROOT/tools/ci/check_dat_bounds.py" "$ROOT" &&

    # And the two shapes of the same mistake that do not look like a number:
    # a write at an offset bounded by the whole buffer, and a size taken from
    # the field next door. One of each in the tree when this was written; the
    # first was writing past a 256-byte buffer on every failed savegame open.
    python3 "$ROOT/tools/ci/check_bound_offset.py" "$ROOT" &&

    # And the lock over the one directory every build tree shares. Its own file
    # rather than a family in another check: this one judges the bench scripts
    # themselves, not the engine.
    python3 "$ROOT/tools/ci/check_deps_lock.py" "$ROOT" &&

    # The sixteen Force powers, named the same way in the enum, in the
    # classification and in the test that compiles against a stand-in of it.
    python3 "$ROOT/tools/ci/check_force_side.py" "$ROOT" &&

    # And that a decoded picture never touches the zone - in either direction.
    # The decoders are being moved onto worker threads (LOAD-01) and the zone is
    # one global free list with no lock, so a picture allocated or freed through
    # it is a corrupted heap on the path every texture takes.
    python3 "$ROOT/tools/ci/check_image_pixels.py" "$ROOT" &&

    # And that the settings file is replaced atomically rather than truncated
    # and rewritten in place - CFG-01. The lane beside it proves the settings
    # survive the RENAME of the file; only the source can say the write itself
    # cannot lose them.
    python3 "$ROOT/tools/ci/check_config_write.py" "$ROOT" &&

    # And that every walk of the image pool expects a hole - LOAD-07. A map
    # change keeps the pictures that came from a file and leaves a null where a
    # generated one was; a loop that does not look is a null dereference on the
    # second map of every session.
    python3 "$ROOT/tools/ci/check_image_pool.py" "$ROOT" &&

    # And that the engine draws its random numbers from its own generator -
    # DET-01. rand() is one generator per PROCESS and the game modules are
    # loaded into ours, so the renderer's noise table and its weather were
    # moving the dice an NPC dodges with, one of them from the wall clock.
    python3 "$ROOT/tools/ci/check_rng.py" &&

    # And that every file this engine creates is put into the loose-file index -
    # LOAD-06. The index is only allowed to be a SUPERSET of what is on disk: a
    # name too many costs one failing open, a name missing is a file the engine
    # cannot see, and nothing anywhere says so.
    python3 "$ROOT/tools/ci/check_loose_index.py" &&
    python3 "$ROOT/tools/ci/check_cvars.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_diagnostics.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_cvar_strings.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_savegame_cvars.py" &&
    # And that a function defined inside a #ifdef is not called outside it -
    # RG-14 found four of those in one #ifdef that a dead "#if 0" had stolen
    # the #endif from. Nothing showed, because the symbol is defined
    # unconditionally; what it cost was the switch, since USE_VBO turns
    # USE_VBO_GHOUL2 off with it and the build then loses definitions it keeps
    # the calls to. Baselined, because eighteen of these were already here.
    # And that every pointer in a saved struct is converted by its save table.
    # The source ASKS for this in a comment over gNPC_t - "if you add any ptr
    # fields could you please tell me so I can update the load/save code" -
    # and somebody did not: watchTarget went through a 32-bit slot and came
    # back as garbage on a 64-bit build. A note asking a human to remember is
    # not a check.
    python3 "$ROOT/tools/ci/check_savefields.py" "$ROOT" &&

    # And that the format's VERSION moved when the format did. The version
    # exists so a file this build cannot read is refused by name; a version
    # nobody bumps is worse than none, because it is a promise the file makes
    # and the code does not keep. The layout changed twice on one day in
    # September and neither change left a mark.
    python3 "$ROOT/tools/ci/check_saveformat.py" &&

    # And that no reader in the bench can go blind by capturing nothing. Three
    # checks failed that way on one day: a capture that can match the empty
    # string, with a greedy .* in front of it, silently hands back "" and the
    # script decides the line was absent.
    python3 "$ROOT/tools/ci/check_capture.py" &&

    python3 "$ROOT/tools/ci/check_guards.py" "$ROOT" &&

    python3 "$ROOT/tools/ci/check_lanes.py" &&
    python3 "$ROOT/tools/ci/check_shell_dead_continuation.py" &&

    # A name the bench issues that nothing in the tree answers, and a config
    # exec'd before the client that has to answer it. Both are silent at run
    # time - the lane goes on to judge frames it never took under the
    # conditions it thinks it set - and both are readable off the tree in a
    # second, against seven hours of lane runs to find them by running.
    python3 "$ROOT/tools/ci/check_console_vocab.py" "$ROOT" &&

    # And the other end of the same lane: a frame the bench photographs that no
    # check ever opens. A ratchet with a reason per entry, because a frame taken
    # and not read is sometimes right and a frame taken and not read that nobody
    # DECIDED was right is the defect.
    python3 "$ROOT/tools/ci/check_shots.py" "$ROOT" &&

    # Every Vulkan object the renderer creates, against something that destroys
    # it. An object alive at vkDestroyDevice is a defect no compiler sees and a
    # software rasteriser does not complain about; the hardware does.
    python3 "$ROOT/tools/ci/check_vk_objects.py" "$ROOT" || return 1
    python3 "$ROOT/tools/ci/check_debugviews.py" "$ROOT" || return 1
    python3 "$ROOT/tools/ci/check_jk2mode.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_game_names.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_game_keys.py" &&
    python3 "$ROOT/tools/ci/check_msvc.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_commits.py" &&
    python3 "$ROOT/tools/registry/taskops.py" --check &&
    python3 "$ROOT/tools/registry/test_taskops.py" &&
    stage_workflows
}

# An invalid workflow file fails with no log to read, so it is worth catching
# here. Skipped rather than failed when actionlint is not installed: this script
# should not need the network.
stage_workflows() {
    local lint
    lint="$(command -v actionlint || true)"
    if [ -z "$lint" ]; then
        echo "  SKIPPED: actionlint is not installed, so nothing here has read"
        echo "           the workflow files. CI will, and it can go red on shell"
        echo "           inside them. Install it with:"
        echo "             curl -sSfL https://github.com/rhysd/actionlint/releases/download/v1.7.7/actionlint_1.7.7_linux_amd64.tar.gz | tar xz actionlint"
        unchecked+=( "workflows (no actionlint: the workflow files were not read at all)" )
        return 0
    fi
    # actionlint without shellcheck is not a smaller check, it is a different
    # one: the YAML is read and the shell inside "run:" is not.
    if ! command -v shellcheck >/dev/null; then
        echo "  WARNING: shellcheck is not installed, so actionlint has read the"
        echo "           YAML and skipped every run: block in it. That is where"
        echo "           the last two workflow failures were. Install it with:"
        echo "             apt-get install -y shellcheck"
        unchecked+=( "workflows (no shellcheck: the YAML was read, every run: block was not)" )
    fi
    ( cd "$ROOT" && "$lint" -no-color )
}

stage_release() {
    configure "$BUILD_ROOT/release" -DCMAKE_BUILD_TYPE=Release -DBuildTests=ON || return 1

    local rc=0
    deps_read cmake --build "$BUILD_ROOT/release" --parallel "$JOBS" || rc=$?

    # AND THAT WHAT WAS JUST BUILT IS STILL THERE.
    python3 "$ROOT/tools/verify/check_toolchain_noise.py" \
        --objects "$BUILD_ROOT/release" || rc=1

    return $rc
}

# EVERY CMakeLists IN THE TREE, CONFIGURED BY A CURRENT CMake.
stage_cmake4() {
    local venv="$BUILD_ROOT/cmake4-venv"
    local cm="$venv/bin/cmake"

    if [ ! -x "$cm" ]; then
        python3 -m venv "$venv" &&
        "$venv/bin/pip" install --quiet --upgrade cmake || return 1
    fi

    echo "  $( "$cm" --version | head -1 )"

    # UNDER THE SAME LOCK AS EVERY OTHER CONFIGURE, and this stage was outside
    # it.
    deps_write "$cm" -S "$ROOT" -B "$BUILD_ROOT/cmake4" -G Ninja \
        "${SEED_ARGS[@]}" >/dev/null &&
    deps_write "$cm" -S "$ROOT/tools/winsymbol" -B "$BUILD_ROOT/cmake4-winsymbol" -G Ninja >/dev/null
}

# THE SAME TREE ON OUR OWN COPIES OF zlib, libpng AND libjpeg.
stage_internallibs() {
    configure "$BUILD_ROOT/internal" -DCMAKE_BUILD_TYPE=Release \
        -DUseInternalLibs=ON &&
    deps_read cmake --build "$BUILD_ROOT/internal" --parallel "$JOBS" &&
    python3 "$ROOT/tools/ci/check_jpeg_simd.py" "$BUILD_ROOT/internal"
}

# And the pictures, taken with that binary.
#
# One lane rather than the whole set, and the one chosen reads a .pk3 - which is
# minizip, which is the bundled copy on EVERY platform including this one, and
# the one piece of this whole family with a security case attached to it.
stage_internalpak() {
    DF3_SMOKE_LEAN=0 \
    DF3_SMOKE_PK3=1 \
    DF3_SMOKE_SOUND=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_INTERNALPAK_DISPLAY:-:98}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/internal"
}

# And the pictures that go through the other two libraries.
#
# The mirror lane, because its fixture is the one that reads both: the water
# bands are PNG and its wall is a JPEG - the only JPEG this bench decodes, and it
# exists because libjpeg came up for replacement with no check over it at all.
# See write_block_jpeg in tools/verify/make_test_material.py.
stage_internalimages() {
    DF3_SMOKE_LEAN=0 \
    DF3_SMOKE_WATERMIRROR=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_INTERNALIMAGES_DISPLAY:-:97}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/internal"
}

# The whole tree, Debug: different code is compiled and it is the configuration
# nobody looks at until it fails.
stage_debug() {
    configure "$BUILD_ROOT/debug" -DCMAKE_BUILD_TYPE=Debug \
        -DDF3_BUILD_SHADERS=OFF &&
    deps_read cmake --build "$BUILD_ROOT/debug" --parallel "$JOBS"
}

# Every option that compiles code OUT has to be compiled by somebody. Release,
# because the point is that the branch exists and builds, not that it is fast.
# And the one that matters, because it is the copy a player's machine runs: the
# cross-build has no system libjpeg to find, so the archive it links is ours, and
# whether the assembly is in it is invisible from any Linux lane. DEP-13.
stage_windows() {
    bash "$ROOT/tools/ci/win_cross.sh" "$BUILD_ROOT/win" &&
    python3 "$ROOT/tools/ci/check_jpeg_simd.py" "$BUILD_ROOT/win"
}

stage_sanitizers() {
    configure "$BUILD_ROOT/san" -DCMAKE_BUILD_TYPE=Debug \
        -DDF3_ENABLE_ASAN=ON -DDF3_ENABLE_UBSAN=ON -DBuildTests=ON &&
    deps_read cmake --build "$BUILD_ROOT/san" --parallel "$JOBS" &&
    ctest --test-dir "$BUILD_ROOT/san/tests" --output-on-failure --parallel "$JOBS"
}

stage_tests() {
    python3 "$ROOT/tools/verify/selftest.py" &&
    python3 "$ROOT/tools/fontgen/selftest.py" &&
    python3 "$ROOT/tools/fontgen/build_fonts.py" --check &&
    python3 "$ROOT/tools/iconsgen/icons.py" --selftest &&
    python3 "$ROOT/tools/iconsgen/icons.py" --check &&
    python3 "$ROOT/tools/verify/make_test_dfw.py" --check &&
    python3 "$ROOT/tools/verify/make_test_material.py" --check &&
    python3 "$ROOT/tools/verify/make_test_dfo.py" --check &&
    python3 "$ROOT/tools/ui/menu2rml.py" --selftest &&
    python3 "$ROOT/tools/verify/tga_colour_where.py" --selftest &&
    python3 "$ROOT/tools/verify/tga_roughness.py" --selftest &&
    python3 "$ROOT/tools/texgen/packmaps.py" --selftest &&
    python3 "$ROOT/tools/texgen/check_albedo.py" --selftest &&
    python3 "$ROOT/tools/texgen/coverage_80_20.py" --selftest &&
    python3 "$ROOT/tools/lipsync/voice_pipeline.py" --selftest &&
    python3 "$ROOT/tools/watergen/oceanfft.py" --selftest &&
    python3 "$ROOT/tools/watergen/build_water.py" --check &&
    python3 "$ROOT/tools/verify/tga_fade_sequence.py" --selftest &&
    python3 "$ROOT/tools/verify/tone.py" --selftest &&
    python3 "$ROOT/tools/verify/check_sav_codecs.py" --quick &&
    python3 "$ROOT/tools/shadergen/shadergen.py" selftest &&
    python3 "$ROOT/tools/skygen/make_clouds.py" --check &&
    python3 "$ROOT/tools/skygen/make_stars.py" --check &&
    python3 "$ROOT/tools/audit/cvar_reach.py" --selftest &&
    python3 "$ROOT/tools/audit/cvar_inventory.py" --selftest &&
    python3 "$ROOT/tools/package/assemble.py" --selftest &&
    stage_package &&
    stage_tests_cxx
}

# The one command that turns a build directory into a folder somebody can run
# the game from, run for real against the release build.
stage_package() {
    local out="$BUILD_ROOT/dist"

    rm -rf "$out" || return 1
    python3 "$ROOT/tools/package/manifest.py" --check "$BUILD_ROOT/release/assets" || return 1
    python3 "$ROOT/tools/package/assemble.py" \
        --build "$BUILD_ROOT/release" --out "$out" --quiet || return 1

    # And what came out is a complete install by the manifest's own reckoning.
    python3 "$ROOT/tools/package/manifest.py" --check "$out/assets" || return 1

    # The engine and game modules sit at the install root; per-game descriptions
    # live under data/<id>/game.dfscript.
    [ -f "$out/df3.$(uname -m)" ] || {
        echo "assemble: no engine in $out" >&2; return 1; }
    ls "$out"/*game*.so >/dev/null 2>&1 || {
        echo "assemble: no game module in $out" >&2; return 1; }
    [ -f "$out/data/ef1/game.dfscript" ] && [ -f "$out/data/ef2/game.dfscript" ] || {
        echo "assemble: missing data/{ef1,ef2}/game.dfscript in $out" >&2; return 1; }

    # AND A BUILD WITH NO SHADERS IS REFUSED.
    local bare="$BUILD_ROOT/dist-noshaders"

    rm -rf "$bare" "$BUILD_ROOT/dist-bare" || return 1
    mkdir -p "$bare/assets" || return 1
    cp -al "$BUILD_ROOT/release/assets/." "$bare/assets/" 2>/dev/null \
        || cp -a "$BUILD_ROOT/release/assets/." "$bare/assets/" || return 1
    rm -f "$bare/assets/shaders.pak" || return 1
    if [ -d "$BUILD_ROOT/release/data" ]; then
        mkdir -p "$bare/data" || return 1
        cp -al "$BUILD_ROOT/release/data/." "$bare/data/" 2>/dev/null \
            || cp -a "$BUILD_ROOT/release/data/." "$bare/data/" || return 1
    fi
    local _f _rel _sub
    for _f in "$BUILD_ROOT/release"/*; do
        [ -L "$_f" ] && { cp -a "$_f" "$bare/$(basename "$_f")" || return 1; continue; }
        [ -f "$_f" ] || continue
        ln "$_f" "$bare/$(basename "$_f")" 2>/dev/null \
            || cp -a "$_f" "$bare/$(basename "$_f")" || return 1
    done
    for _sub in src/game src/render/vulkan; do
        [ -d "$BUILD_ROOT/release/$_sub" ] || continue
        while IFS= read -r -d '' _rel; do
            mkdir -p "$bare/$(dirname "$_rel")" || return 1
            ln "$BUILD_ROOT/release/$_rel" "$bare/$_rel" 2>/dev/null \
                || cp -a "$BUILD_ROOT/release/$_rel" "$bare/$_rel" || return 1
        done < <( cd "$BUILD_ROOT/release" && find "$_sub" -type f \
            \( -name '*.so' -o -name '*.so.*' -o -name '*.dll' -o -name '*.dylib' -o -name '*.pdb' \) -print0 )
    done

    if python3 "$ROOT/tools/package/assemble.py" \
            --build "$bare" --out "$BUILD_ROOT/dist-bare" --quiet >/dev/null 2>&1; then
        echo "assemble: a build with no shaders.pak was packaged anyway, and" >&2
        echo "that package cannot start - the renderer needs that file and" >&2
        echo "compiles nothing at runtime" >&2
        return 1
    fi

    rm -rf "$BUILD_ROOT/dist-bare" || return 1
    python3 "$ROOT/tools/package/assemble.py" \
        --build "$bare" --out "$BUILD_ROOT/dist-bare" --quiet \
        --shaders "$BUILD_ROOT/release/assets/shaders.pak" || return 1

    python3 "$ROOT/tools/package/manifest.py" --check "$BUILD_ROOT/dist-bare/assets" \
        || return 1

    rm -rf "$bare" "$BUILD_ROOT/dist-bare" || return 1
}

# The C++ unit tests that need no renderer, built incrementally via CMake/Ninja
# under -DBuildTests=ON (tests/CMakeLists.txt) and run in parallel with ctest.
# Previously compiled serially in a bash loop (~65-80s per run); Ninja + ctest
# brings an incremental run to ~3-4s while keeping every test's exact warning
# and sanitiser flags (BEN-111).
stage_tests_cxx() {
    if ! grep -q '^BuildTests:BOOL=ON$' "$BUILD_ROOT/release/CMakeCache.txt" 2>/dev/null; then
        configure "$BUILD_ROOT/release" -DCMAKE_BUILD_TYPE=Release -DBuildTests=ON || return 1
    fi

    deps_read cmake --build "$BUILD_ROOT/release" --target df3_unit_tests --parallel "$JOBS" || return 1
    ctest --test-dir "$BUILD_ROOT/release/tests" --output-on-failure --parallel "$JOBS" || return 1
}

# Every smoke lane below this line runs under the Vulkan validation layer, and
# until today only this one did.
stage_smoke() {
    DF3_SMOKE_LEAN=0 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE DEBUG BUILD WAS COMPILED AND NEVER RUN, for as long as there has been a
# debug stage. stage_debug configures and builds and stops; every smoke stage
# above and below runs "$BUILD_ROOT/release".
stage_smokedebug() {
    if [ ! -f "$BUILD_ROOT/release/assets/shaders.pak" ]; then
        echo "  no shaders.pak in the release tree - the release stage builds it"
        return 1
    fi

    stage_debug &&
    mkdir -p "$BUILD_ROOT/debug/assets" &&
    cp "$BUILD_ROOT/release/assets/shaders.pak" "$BUILD_ROOT/debug/assets/shaders.pak" &&
    DF3_SMOKE_LEAN=0 bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/debug"
}

# The depth pre-pass, checked the only way it can honestly be checked: it is a
# change that is supposed to draw exactly the same picture.

stage_prepass() {
    local a b rc
    a="$(mktemp -d)"
    b="$(mktemp -d)"
    rc=0

    prepass_run() {
        DF3_SMOKE_SET="r_depthPrepass=$1 r_ext_multisample=0" \
        DF3_SMOKE_PLAIN=1 \
        DF3_SMOKE_DISPLAY="$2" \
        DF3_SMOKE_SHOT_DIR="$3" \
            bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release" >/dev/null
    }

    prepass_run 0 "${DF3_SMOKE_PREPASS_DISPLAY_A:-:94}" "$a" || rc=1
    prepass_run 1 "${DF3_SMOKE_PREPASS_DISPLAY_B:-:93}" "$b" || rc=1

    if [ "$rc" -eq 0 ]; then
        python3 "$ROOT/tools/verify/ab_frames.py" "$a" "$b" --max-pixels 16 \
            --skip df3_sky.tga || rc=1
    else
        echo "  one of the runs failed on its own terms; see it alone first"
    fi

    rm -rf "$a" "$b"
    return "$rc"
}

# The fog, in its own lane because a global fog repaints the clear colour and
# would move every colour check in the shared fixture.
stage_fog() {
    DF3_SMOKE_FOG=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_FOG_DISPLAY:-:91}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The engine with no material definitions at all - which is what an installation
# with its game data in the wrong place looks like. It was a three-word fatal
# error until now, so this stage is asserting that starting and explaining is
# possible, not that the picture is right. Sound is on here for the same reason:
# the fixture has no sound/sound.txt either, and that used to be ERR_FATAL.
stage_noassets() {
    DF3_SMOKE_NO_SHADERS=1 \
    DF3_SMOKE_SOUND=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_NOASSETS_DISPLAY:-:90}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The map the engine should REFUSE, twenty-two times, one broken field each.
stage_smokenoqueue() {
    DF3_SMOKE_LEAN=0 \
    DF3_SMOKE_NO_UPLOAD_QUEUE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_NOQUEUE_DISPLAY:-:94}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The hand-built light beams retail maps carry as geometry, recognised and
# dropped. See R_IsFakeLightVolume: the classifier reads what the material does,
# and this is where that reading is checked against a picture.
stage_smokelightvolume() {
    DF3_SMOKE_LIGHTVOLUME=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_LIGHTVOLUME_DISPLAY:-:93}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The tone curve, on the one thing in the fixture that goes over one: the
# additive beam where it crosses a white band of the floor. See tonemap.frag for
# why the curve runs between the scene and the interface rather than at the
# final blit - and for the finding that made that not optional.
stage_smoketonemap() {
    DF3_SMOKE_TONEMAP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_TONEMAP_DISPLAY:-:92}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The shadow map: filled from a light, and photographed through the debug view
# that exists because a depth attachment is invisible to a screenshot. The lane
# also owns the only dynamic light this bench has - r_headlight - without which
# the per-pixel light path runs in no automated test at all.
stage_smokeshadowmap() {
    DF3_SMOKE_SHADOWMAP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SHADOWMAP_DISPLAY:-:91}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokewide() {
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WIDE_DISPLAY:-:97}" \
    DF3_SMOKE_SCREEN=2560x720 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The other game. Same binary, +set com_game outcast, src/game/jo/game beside it -
# so this is a second configuration of one engine rather than a second copy of
stage_smokegridhot() {
    DF3_SMOKE_GRIDHOT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_GRIDHOT_DISPLAY:-:101}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokeminlight() {
    DF3_SMOKE_MINLIGHT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MINLIGHT_DISPLAY:-:88}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE SUN THE MAP DECLARES, REACHING A MODEL - PBR-37.
#
# Its own map and its own sky material, because the sun is global state - one
# tr.sunLight for the renderer, set by whichever material with a q3map_sun line
# got parsed - and a fixture that always had a sun would change every lane that
# draws a model, silently.
stage_smokesun() {
    DF3_SMOKE_SUN=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SUN_DISPLAY:-:87}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokejo() {
    DF3_SMOKE_LEAN=0 \
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JO_DISPLAY:-:96}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The savegame round trip. Its own stage because the run is long enough without
# it: the level counter's second map and a save-load round trip in one pass push
# a software rasteriser past the timeout.
stage_smokereplay() {
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_REPLAY_REC_DISPLAY:-:114}" \
    DF3_REPLAY_DISPLAY="${DF3_SMOKE_REPLAY_DISPLAY:-:115}" \
        bash "$ROOT/tools/verify/smoke_replay.sh" "$BUILD_ROOT/release"
}

stage_smokejoreplay() {
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JOREPLAY_REC_DISPLAY:-:116}" \
    DF3_REPLAY_DISPLAY="${DF3_SMOKE_JOREPLAY_DISPLAY:-:117}" \
        bash "$ROOT/tools/verify/smoke_replay.sh" "$BUILD_ROOT/release"
}

stage_smokesave() {
    DF3_SMOKE_SAVELOAD=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SAVE_DISPLAY:-:95}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The player falls, and then jumps.
stage_move() {
    DF3_SMOKE_MOVE=1 \
    DF3_SMOKE_PLAIN=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MOVE_DISPLAY:-:87}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same fixture, out of a pk3.
stage_smokepak() {
    DF3_SMOKE_LEAN=0 \
    DF3_SMOKE_PK3=1 \
    DF3_SMOKE_SOUND=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PAK_DISPLAY:-:89}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Leak detection is off: the engine frees its zone in one go at exit and
# reports what it freed, which is a different accounting from the one
# LeakSanitizer does, and the noise would bury the errors worth reading.
stage_smokejosave() {
    DF3_SMOKE_SAVELOAD=1 \
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JOSAVE_DISPLAY:-:96}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokeskin() {
    DF3_SMOKE_SKINFALL=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SKIN_DISPLAY:-:88}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The character-skin handle offset, reproduced rather than fixed.
#
# The gamecode stores a skin's CONFIGSTRING INDEX in mCustomSkin and the
# renderer resolves mCustomSkin as a HANDLE. Two numbering spaces for one thing,
# and characters have textures only while they happen to agree - which they do
# whenever the map's skins are the first skins anybody registers. On a real
# installation they are not: the loading screen shows a character, four handles
# go before the map asks for its first, and from there every character wears the
# skin four places earlier or none at all.
#
# THIS BENCH COULD NOT PRODUCE THAT NUMBER. The fixture had no loading screen -
# "Menus_ActivateByName: Unable to find menu loadscreen" is in every run log in
# this repository - so index and handle agreed exactly and the diagnostic that
# compares them had never once fired. Both halves of the fix underneath were
# being exercised against a case that never arose.
#
# What it took, and each of the three was learned by getting it wrong:
#
#   a character THE MAP OWNS. DF3_SMOKE_CHAR is not enough - the player connects
#   after cgame has initialised and his skin reaches the configstrings too late
#   for the loop that compares them. make_test_bsp.py --npc writes NPC_spawner
#   entities and ext_data/npcs/df3.npc says what they wear;
#
#   a loading screen in ui/ingame.txt and not in ui_menuFiles. Single player
#   tears the renderer down between the menu and the map, and R_InitSkins puts
#   tr.numSkins back to one, so anything the main menu registered is thrown away
#   before the map registers anything. ui/ingame.txt is the only set loaded after
#   that point;
#
#   four skins that REGISTER and that no map uses. A failed registration used to
#   take a handle and no longer does - tr_skin.cpp releases the slot, which was
#   the DF3_SMOKE_SKINFALL fix - so four missing files shift nothing. And a name
#   already registered hands back its existing handle, so a loading screen
#   wearing the map's own skin shifts nothing either. Both were measured as zero
#   before the third version worked.
#
# It now reports exactly what the log from real hardware reported:
#
#   skin 1 is handle 5   skin 2 is handle 6
#   2 model skin(s) renumbered from configstring indexes to renderer handles
#
# The lane asserts that the offset HAPPENS. An offset that quietly stops
# happening here means the fix has stopped being tested, not that the defect is
# gone.
stage_smokeskinshift() {
    DF3_SMOKE_SKINSHIFT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SKINSHIFT_DISPLAY:-:94}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The world lit by a real lightmap, which had never happened here.
stage_smokelightmap() {
    DF3_SMOKE_LIGHTMAP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_LIGHTMAP_DISPLAY:-:92}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The other half of the lightmap fork: an EXTERNAL HDR page.
stage_smokehdrlightmap() {
    DF3_SMOKE_HDRLIGHTMAP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_HDRLIGHTMAP_DISPLAY:-:74}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A console command that reaches the GAME, which is a wire nothing here has ever
# tested.
stage_smokeretailitems() {
    local retail="${DF3_RETAIL_JA:-/opt/retail/ja/GameData/base}"
    # retail_cache.sh env exports DF3_RETAIL_JA=/opt/retail/ja (the install
    # root); accept both the root and its GameData/base directory.
    if [ -d "$retail/GameData/base" ]; then
        retail="$retail/GameData/base"
    fi
    if [ ! -d "$retail" ]; then
        echo "  SKIPPED: no retail Academy at $retail (set DF3_RETAIL_JA)"
        return 0
    fi
    DF3_SMOKE_RETAILITEMS=1 \
    DF3_SMOKE_EXTRA_BASE="$retail" \
    DF3_SMOKE_MAP=df3_room \
    DF3_SMOKE_MAPSTEPS="wait 60;screenshot_tga df3_items_none;wait 10;spawn ammo_thermal;wait 60;spawn item_medpak_instant;wait 120;screenshot_tga df3_items;wait 10" \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_RETAILITEMS_DISPLAY:-:122}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# RG-26 (OpenJK#908): A PROJECTILE'S TRAIL IS THE SAME NUMBER OF PRIMITIVES
# HOWEVER SHORT THE FRAME.
stage_smokeretailfx() {
    local retail="${DF3_RETAIL_JA_ROOT:-/opt/retail/ja/GameData}"
    if [ ! -d "$retail/base" ]; then
        echo "  SKIPPED: no retail Academy under $retail (set DF3_RETAIL_JA_ROOT)"
        return 0
    fi
    local trails frame pace out kept n bad=0 samples="" i
    declare -A count
    # Sample 30 frames after firing: at com_maxfps 30 + timescale 0.1 (~3.3 ms
    # game time per frame), the first 20 Hz server snapshot carrying the bolt
    # arrives around sample 17 (~55 ms), so 16 samples sat right on the edge.
    for i in $(seq 1 30); do
        samples="$samples;wait 2;fx_census repeater/projectile"
    done
    for trails in 1 0; do
        for frame in long short; do
            if [ "$frame" = long ]; then pace="set com_maxfps 20;set timescale 1"
            else pace="set com_maxfps 30;set timescale 0.1"; fi
            out=$(mktemp)
            DF3_SMOKE_NULL_GPU=1 DF3_SMOKE_KEEP_RUN=1 DF3_SMOKE_CDPATH="$retail" DF3_SMOKE_MAP=df3_room \
            DF3_SMOKE_MAPSTEPS="wait 1;give all;wait 5;weapon 6;wait 150;set fx_oneFrameTrails $trails;$pace;wait 10;+attack;wait 1;-attack$samples;set timescale 1;wait 10" \
            DF3_SMOKE_DISPLAY="${DF3_SMOKE_RETAILFX_DISPLAY:-:124}" \
                bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release" > "$out" 2>&1 || bad=1
            kept=$(grep -o 'run directory kept: .*' "$out" | sed 's/run directory kept: //' | tail -1)
            n=""
            if [ -n "$kept" ] && [ -f "$kept/run.log" ]; then
                n=$(grep -o 'fx_census: repeater/projectile [0-9]*' "$kept/run.log" | awk '{print $3}' | sort -n | tail -1)
                rm -rf "$kept"
            else
                echo "  no run directory from the run:"; tail -5 "$out"
            fi
            rm -f "$out"
            count[$trails,$frame]="${n:-none}"
            echo "  fx_oneFrameTrails $trails, $frame frame: at most ${n:-no census} live primitive(s) of repeater/projectile"
        done
    done
    local onl="${count[1,long]}" ons="${count[1,short]}" offl="${count[0,long]}" offs="${count[0,short]}"
    for n in "$onl" "$ons" "$offl" "$offs"; do
        case "$n" in ''|none|0) echo "  FAIL: a run counted nothing - no bolt was in flight"; return 1;; esac
    done
    if [ "$onl" -lt 3 ] || [ "$onl" -gt 4 ] || [ "$ons" -lt 3 ] || [ "$ons" -gt 4 ]; then
        echo "  FAIL: one-frame trails should be what the .efx spawns, three or four, in either frame"
        bad=1
    fi
    if [ "$offs" -le "$offl" ] || [ "$offs" -le 4 ]; then
        echo "  FAIL: the control shows no dependence on the frame ($offl long, $offs short) - the lane cannot tell the fix from its absence"
        bad=1
    fi
    [ $bad -eq 0 ] && echo "  ok: $onl and $ons with the fix; $offl and $offs without"
    return $bad
}

stage_smokegamecmd() {
    DF3_SMOKE_GAMECMD=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_GAMECMD_DISPLAY:-:73}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The player's blob shadow asks for a material and gets one.
stage_smokecloud() {
    DF3_SMOKE_CLOUD=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_CLOUD_DISPLAY:-:71}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A model the MAP owns, which is a path this bench had never taken.
stage_smokemapent() {
    DF3_SMOKE_MAPENT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MAPENT_DISPLAY:-:86}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A Ghoul2 model drawn by the menu system.
stage_smokemenumodel() {
    DF3_SMOKE_MENUMODEL=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MENUMODEL_DISPLAY:-:85}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same model, LIT rather than painted.
stage_smokemenulight() {
    DF3_SMOKE_MENULIGHT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MENULIGHT_DISPLAY:-:82}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The physically-based renderer, actually drawing something.
#
# This bench had a PBR lane for weeks and it never issued a single PBR draw. A
# shader permutation is generated from what a material asks for; no material in
# the fixture asked for a normal map, so the permutation that reads descriptor
# set five was never generated and the code that binds set five never ran. It
# was wrong in three separate ways, and all three were found the day a retail
# model with real maps was put in front of it:
#
#   the DrawItem path bound sets zero to four and pushed nothing into five, so
#   any Ghoul2 mesh with a normal map ran a pipeline that reads an unbound set;
#
#   the push checked an image's view and not its sampler, and a combined image
#   sampler needs both;
#
#   and the five images were remembered across map loads as pointers, which
#   R_Init frees underneath.
#
# The lane needs no retail data: two flat maps from make_test_material.py and
# the df3/pbr_body material that names them, on the fixture's own character.
# Mutation tested against each of the three - the lane segfaults without any one
# of them.
stage_smokepbrchar() {
    DF3_SMOKE_PBRCHAR=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PBRCHAR_DISPLAY:-:84}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Tearing the renderer down with a map loaded and building it again.
stage_smokevidrestart() {
    DF3_SMOKE_VIDRESTART=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_VIDRESTART_DISPLAY:-:83}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Bloom switched on and off in a running game.
stage_smokebloom() {
    DF3_SMOKE_BLOOM=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_BLOOM_DISPLAY:-:102}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The scene's own attachments, switched in a running game.
stage_smokescene() {
    DF3_SMOKE_SCENE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SCENE_DISPLAY:-:103}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE OCCLUSION TERM, and the number the whole technique rests on.
#
# An unoccluded surface has to give exactly one, at any orientation. Every
# mistake this invites - a normal that disagrees with the depth, the slice
# weight left out, a horizon clamped on the wrong side of the surface - draws a
# convincing picture with dark corners and a floor that is quietly nine tenths
# lit, and only the term on its own says which.
stage_smokeao() {
    DF3_SMOKE_AO=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_AO_DISPLAY:-:104}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Vertical sync changed while the game runs, without restarting the renderer.
stage_smokevsync() {
    DF3_SMOKE_VSYNC=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_VSYNC_DISPLAY:-:99}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The window resized while the game runs, without restarting the renderer.
stage_smokeresize() {
    DF3_SMOKE_RESIZE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_RESIZE_DISPLAY:-:76}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The sample count changed while the game runs.
stage_smokemsaa() {
    DF3_SMOKE_MSAA=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MSAA_DISPLAY:-:75}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Texture settings changed while the game runs - the TEXTURES rung, and the last
# one before EVERYTHING.
stage_smokepicmip() {
    DF3_SMOKE_PICMIP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PICMIP_DISPLAY:-:69}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Cubemaps, which had never been generated on this bench.
stage_smokeprofile() {
    DF3_SMOKE_PROFILE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PROFILE_DISPLAY:-:106}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokecluster() {
    DF3_SMOKE_CLUSTER=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_CLUSTER_DISPLAY:-:105}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokesoftparticles() {
    DF3_SMOKE_SOFTPARTICLES=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SOFTPARTICLES_DISPLAY:-:90}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Water. Today the lane photographs what the OLD path draws, and that is
# deliberate: it is the A side of every measurement the water item will need,
# and a lane written after the feature can only agree with it.
stage_smokewater() {
    DF3_SMOKE_WATER=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WATER_DISPLAY:-:91}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The new interface reading its labels out of a file, and one of them longer
# than the row it goes in.
stage_smokeuiloc() {
    DF3_SMOKE_RMLSETTINGS=1 \
    DF3_SMOKE_UILOC=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_UILOC_DISPLAY:-:96}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The string table: retail .sp text, a .str file overriding one entry of it, and
# the engine saying which file each answer came from.
stage_smokestrings() {
    DF3_SMOKE_STRINGS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_STRINGS_DISPLAY:-:95}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Water that falls. The pool stood on its end and leaning back, wearing a
# material that carries no water contents at all - which is how retail marks a
# waterfall, and why one had never been through the liquid path.
stage_smokewaterfall() {
    DF3_SMOKE_WATERFALL=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WATERFALL_DISPLAY:-:93}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same steep face wearing an ORDINARY water material - contents, no keyword.
#
# This is the shape retail uses on yavin1, and it is a separate lane because the
# one above cannot cover it: its material says df3Liquid fall outright, so the
# rule that reads the normal can be deleted and that lane stays green. Measured.
stage_smokewatersteep() {
    DF3_SMOKE_WATERFALL=1 \
    DF3_SMOKE_FALL_SHADER=df3/water_steep \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WATERSTEEP_DISPLAY:-:94}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same pool wearing a RETAIL-shaped material: three stages, of which the
# second is the water.
stage_smokewatersky() {
    DF3_SMOKE_WATERSKY=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WATERSKY_DISPLAY:-:92}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE SAME POOL WITH SOFT PARTICLES OFF, and every check in the water lane again.
stage_smokewatersoftoff() {
    DF3_SMOKE_WATER=1 \
    DF3_SMOKE_SET="r_softParticles=0" \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WATERSOFTOFF_DISPLAY:-:96}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The scene reflected in the water, with something standing in it to reflect.
stage_smokewatermirror() {
    DF3_SMOKE_WATERMIRROR=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WATERMIRROR_DISPLAY:-:93}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokewaterstages() {
    DF3_SMOKE_WATERSTAGES=1 \
    DF3_SMOKE_WATER_SHADER=df3/water_layers \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WATERSTAGES_DISPLAY:-:92}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Rain, and the first question about it is not "is it good" but "does it draw".
# tr_WorldEffects.cpp is two thousand lines of retail weather that nothing in
# this project had ever executed. A count from "r_we stats", a difference
# between two frames, and a third shot after "r_we clear".
#
# Mutation tested: skip the cloud's Render() and the lane reports both halves -
# nought particles drawn, and two identical pictures.
stage_smokeweather() {
    DF3_SMOKE_WEATHER=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WEATHER_DISPLAY:-:92}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Every optional attachment at once, which is the only thing that asks the
# attachment pool for its ceiling. Bloom and dynamic glow are nine images each
# and were never switched on together by anything, so the pool overran before
# the first frame the first time somebody tried. Picture checks step aside here;
# the question is whether the engine reaches a frame at all.
stage_smokealltargets() {
    DF3_SMOKE_ALLTARGETS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_ALLTARGETS_DISPLAY:-:82}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# All twenty-two lighting debug views, on the physical-map fixture, compared to
# each other. One of them was photographed before this; the other twenty-one are
# shader branches that had never run here. The comparison is between the frames
# rather than inside them: a mode that never reaches the shader draws exactly
# what its neighbour draws, and every per-frame check passes on that.
stage_smokedebugviews() {
    DF3_SMOKE_DEBUGVIEWS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_DEBUGVIEWS_DISPLAY:-:83}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A document drawn through RmlUi. Two boxes and a line of text, at sizes and
# positions that are arithmetic rather than observations, so the lane says
# whether the render interface and the font engine both work rather than whether
# the library linked.
stage_smokerml() {
    DF3_SMOKE_RML=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_RML_DISPLAY:-:84}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The old menu and its conversion, photographed and compared.
stage_smokermlsettings() {
    DF3_SMOKE_RMLSETTINGS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_RMLSETTINGS_DISPLAY:-:86}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The front screen, put up by the ENGINE rather than by the lane.
stage_smokeicons() {
    DF3_SMOKE_ICONS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_ICONS_DISPLAY:-:100}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The datapad, which is the first screen whose CONTENTS the engine did not have.
#
# Every other document is laid out from something the client already knows - a
# cvar, a directory, a string table. This one is filled from the client game, by
# one call that answers with what the player is carrying, and the five entry
# points that used to draw it are what it replaces.
stage_smokedatapad() {
    DF3_SMOKE_DATAPAD=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_DATAPAD_DISPLAY:-:99}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokefrontmenu() {
    DF3_SMOKE_FRONTMENU=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_FRONTMENU_DISPLAY:-:98}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same screens as Jedi Outcast, and the main menu is a DIFFERENT FILE.
#
# One binary runs two games whose menus do not look alike, so a document is
# chosen by game.dfscript via unified assets/rml/main.rml (UI-70).
# two agree. A lane that only ever ran one game would pass with the fallback
# hard-wired and nobody would know until the other game shipped.
stage_smokejormlsettings() {
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_RMLSETTINGS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JORMLSETTINGS_DISPLAY:-:97}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The light amplification goggles, which had never executed here.
stage_smoketurn() {
    DF3_SMOKE_TURN=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_TURN_DISPLAY:-:91}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A compiled ICARUS script, which is what every retail level is made of and
# what this bench had never executed one line of.
stage_smokenav() {
    DF3_SMOKE_NAV=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_NAV_DISPLAY:-:91}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same walk, as Jedi Outcast. The two games have DIFFERENT navigation code -
# five of the nine pairs in the tree whose implementations diverge outright are
# navigation - so a reading taken on one of them is a reading about one of them.
stage_smokejonav() {
    DF3_SMOKE_NAV=1 \
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JONAV_DISPLAY:-:92}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokescript() {
    DF3_SMOKE_SCRIPT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SCRIPT_DISPLAY:-:89}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE SAME SCRIPTS, AS JEDI OUTCAST - and this lane is the precondition for
# ARC-07 rather than one more copy of an existing one.
stage_smokejoscript() {
    DF3_SMOKE_SCRIPT=1 \
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JOSCRIPT_DISPLAY:-:108}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE TWO SCRIPT LANES IN HALVES, which is what the sweep runs - BENCH-TIME
# step 3, 24.09. Each whole lane was seventeen short checks in a row and one of
# the four longest lanes of the sweep; the halves are about 200 s each on a
# loaded machine against 478, and the queue runs them side by side. The whole
# lanes above stay for a person to run by hand, and CI runs the whole ones.
# Which check belongs to which half is written beside the checks, in
# smoke_headless.sh.
stage_smokescripta() {
    DF3_SMOKE_SCRIPT=1 \
    DF3_SMOKE_SCRIPT_PART=a \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SCRIPTA_DISPLAY:-:118}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokescriptb() {
    DF3_SMOKE_SCRIPT=1 \
    DF3_SMOKE_SCRIPT_PART=b \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SCRIPTB_DISPLAY:-:119}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokejoscripta() {
    DF3_SMOKE_SCRIPT=1 \
    DF3_SMOKE_SCRIPT_PART=a \
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JOSCRIPTA_DISPLAY:-:120}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokejoscriptb() {
    DF3_SMOKE_SCRIPT=1 \
    DF3_SMOKE_SCRIPT_PART=b \
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JOSCRIPTB_DISPLAY:-:121}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The personal shield, and the cheat that made it reachable.
stage_smokeshield() {
    DF3_SMOKE_SHIELD=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SHIELD_DISPLAY:-:88}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Who the story is going to want back in one piece.
stage_smokelimbs() {
    DF3_SMOKE_LIMBS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_LIMBS_DISPLAY:-:92}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same reading as Jedi Outcast, and this one is not a formality: the two
# games read their NPC definitions out of different files with different class
# spellings, and Outcast is the game whose own scripts say SET_DISMEMBERABLE
# about Tavion and Desann in the first place.
# Ending a cutscene by holding a key instead of tapping one. The cutscene is
# real: cam_enable is the shipped console command that puts the client in the
# same camera mode a scripted scene uses, and +use is the ordinary bind, so
# what reaches the server is a usercmd with the button held. Both halves are
# asserted, and the short press is the one that fails on the behaviour this
# replaces.
# A sky that moves. The engine has always been able to draw a cloud layer on a
# dome above the box - skyParms takes a cloud height and a sky shader with
# stages draws them there - and nothing in this fixture ever asked, so the path
# ran every frame of every run and built nothing. It is also the whole of the
# complaint about Jedi Outcast's sky: twenty-three sky shaders and not a stage
# among them.
# A normal map the renderer has to go looking for: named after the albedo rather
# than by the material. That search is the only way to give a retail surface
# detail without owning its shader, and it had never run here, because every
# material in this fixture names its normal map outright.
stage_smokesuffixmap() {
    DF3_SMOKE_SUFFIXMAP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SUFFIXMAP_DISPLAY:-:97}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same fixture with the file left out. Without this the check above passes
# on a counter that is wrong in the one direction nobody would notice: a report
# that says "found one" whatever is on disk.
stage_smokesuffixnone() {
    DF3_SMOKE_SUFFIXMAP=1 \
    DF3_SMOKE_SUFFIX_NONE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SUFFIXNONE_DISPLAY:-:98}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# GEO-02 / GEO-09: native .dfw collision.glb + normal welding + EVO-01 walk invariance (--null-gpu).
stage_smokedfwgeo() {
    bash "$ROOT/tools/verify/smoke_dfw_geo.sh" "$BUILD_ROOT/release"
}

# PIL-03: 100% retail-free e2e stack (.dfw + .dfnav + .dfo + .dfscript + .def + effect/ + OpenAL/EFX + save/load, 0 pk3).
stage_smokeretailfree() {
    bash "$ROOT/tools/verify/smoke_retailfree.sh" "$BUILD_ROOT/release"
}

# BEN-110: 7 lavapipe reference frames with tolerance (menu, world, character, sky, water, lava, slime).
stage_smokereference() {
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_REFERENCE_DISPLAY:-:118}" \
        bash "$ROOT/tools/verify/smoke_reference.sh" "$BUILD_ROOT/release"
}

# Which definition of a material wins when two files declare the same name.
stage_smokebackdrop() {
    DF3_SMOKE_BACKDROP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_BACKDROP_DISPLAY:-:71}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokeoverride() {
    DF3_SMOKE_OVERRIDE=late \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_OVERRIDE_DISPLAY:-:99}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A KEY THAT REACHED THE ENGINE THROUGH SDL.
#
# The debt of the SDL3 move, and it was named before the move rather than after
# it: every other lane injects input above this layer, so the whole path from an
# SDL event to a bound command could be wrong with the bench entirely green.
# in_pushkey puts the event into SDL's own queue and the lane asks for the
# binding to fire.
stage_smokesdlkey() {
    DF3_SMOKE_SDLKEY=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SDLKEY_DISPLAY:-:75}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE SETTINGS FILE SURVIVES BEING RENAMED, and the write survives being
# interrupted - CFG-01. See the fixture in smoke_headless.sh: a config of the
# OLD name is put where a player's would be, and the lane asks the log and the
# disk between them whether the rename happened, whether the contents came
# through it, and whether the write went via config.cfg.new and was moved over.
stage_smokeconfig() {
    DF3_SMOKE_CONFIG=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_CONFIG_DISPLAY:-:107}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokeoverrideloose() {
    DF3_SMOKE_OVERRIDE=loose \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_OVERRIDELOOSE_DISPLAY:-:79}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE TWO CONTROLS, PROMOTED TO LANES.
stage_smokeoverrideearly() {
    DF3_SMOKE_OVERRIDE=early \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_OVERRIDEEARLY_DISPLAY:-:78}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokeoverrideswapped() {
    DF3_SMOKE_OVERRIDE=swapped \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_OVERRIDESWAPPED_DISPLAY:-:77}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokemanifest() {
    DF3_SMOKE_MANIFEST=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MANIFEST_DISPLAY:-:67}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokenomanifest() {
    DF3_SMOKE_MANIFEST=none \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_NOMANIFEST_DISPLAY:-:66}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# One save file loaded three times, and the zone asked after each - SAV-14.
stage_smokesaveleak() {
    DF3_SMOKE_SAVELEAK=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SAVELEAK_DISPLAY:-:112}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# ARC-85: map A -> map B -> map A in one process without unloading the game
# library (sv_keepGameDll=1), exercising vehicle tables (FND-104) and
# function-local static timers (exitViewDebounce) across level transitions.
stage_smokelevelreset() {
    DF3_SMOKE_LEVELRESET=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_LEVELRESET_DISPLAY:-:113}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokejolevelreset() {
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_LEVELRESET=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JOLEVELRESET_DISPLAY:-:114}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# BEN-109: ERR_DROP mid-tick (G_RunFrame), on map load (missing + bad BSP),
# and on corrupt save load (mid-EvaluateFields GENT + GHL2), verifying clean
# unwind and recovery to a live map under --null-gpu.
stage_smokeerrdrop() {
    bash "$ROOT/tools/verify/smoke_errdrop.sh" "$BUILD_ROOT/release"
}

stage_smokejoerrdrop() {
    DF3_SMOKE_GAME=jo \
        bash "$ROOT/tools/verify/smoke_errdrop.sh" "$BUILD_ROOT/release"
}

# THE THREE SELECTION OVERLAYS, which until UI-89 were drawn by nothing at all.
stage_smokeselect() {
    DF3_SMOKE_SELECT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SELECT_DISPLAY:-:113}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokeshipsky() {
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_SHIPSKY=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SHIPSKY_DISPLAY:-:68}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokeskyclouds() {
    DF3_SMOKE_SKYCLOUDS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SKYCLOUDS_DISPLAY:-:96}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokecutscene() {
    DF3_SMOKE_CUTSCENE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_CUTSCENE_DISPLAY:-:94}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokejocutscene() {
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_CUTSCENE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JOCUTSCENE_DISPLAY:-:95}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokejolimbs() {
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_LIMBS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JOLIMBS_DISPLAY:-:93}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokegoggles() {
    DF3_SMOKE_GOGGLES=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_GOGGLES_DISPLAY:-:87}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The display number is shared with another lane on purpose, as several are.
# Stages run one at a time here and one per step in CI, so a number is only ever
# wanted by one of them; and two at once is not a silent fault either, because
# Xvfb refuses to start twice on one number and the run says which. Renumbering
# thirty lanes to make the list look tidy would buy nothing.
stage_smokermlmenu() {
    DF3_SMOKE_RMLMENU=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_RMLMENU_DISPLAY:-:85}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# RG-14: a model stage whose colour comes from the vertex colour.
stage_smokevertcolor() {
    DF3_SMOKE_VERTCOLOR=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_VERTCOLOR_DISPLAY:-:110}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smoketransparency() {
    DF3_SMOKE_TRANSPARENCY=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_TRANSPARENCY_DISPLAY:-:80}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Texture coordinates over time, which no lane had ever exercised.
#
# Not one tcMod had executed here, and the reason is the shape this bench keeps
# finding: every texture the fixture drew was FLAT, and moving texture
# coordinates across a flat colour changes nothing whatever the keyword does.
#
# Five squares, five colours, one tcMod each, photographed three times. The
# reference square has no tcMod and is the noise floor - built into the lane
# rather than left to somebody remembering to run A against A - and it measures
# exactly zero movement across all three frames in every run so far.
#
# Three frames and slow rates, both of which were paid for. A tcMod is periodic;
# the same scroll measured a hundred pixels of movement in one run and one in
# the next, at the same rate, on the same binary, because the engine's clock
# does not advance in step with the frame counter. Picking an interval that does
# not divide the period does not work. Making the PERIOD long compared with the
# whole sampling window does.
#
# The static one is checked the other way round: tcMod scale changes the picture
# once and then holds still, so it is compared against the reference square in
# the SAME frame - 902 pixels against 1511, two texels across instead of one.
# Geometry that moves, and the path on which it did not.
#
# deformVertexes had never run on this bench. Nothing in the fixture asked for
# one, so RB_DeformTessGeometry and every branch inside it went unexecuted - in a
# renderer where a deform is what makes a flag flap, a plant sway and a force
# effect bulge.
#
# The lane found that move and bulge did nothing, and the experiment that
# located it was one flag on the model generator: the same four materials on a
# TWO-frame MD3 instead of a one-frame one. Two frames go down the batch path
# and one goes down the vertex buffer, and the difference was total:
#
#              vertex buffer       batch
#   wave       spread 23           spread 481
#   bulge      spread 0            spread 1353
#   move       centre unmoved      centre moved 95 thousandths
#   control    0                   0
#
# ShaderRequiresCPUDeforms answered "the processor will do it" for everything
# that was not Ghoul2 - and for a surface drawn from a vertex buffer that means
# nothing does it, because RB_DeformTessGeometry writes tess.xyz and the buffer
# is what gets drawn. Every deformVertexes on every single-frame MD3 in the game
# was silent. The GLSL had been ready the whole time: gen_vert.tmpl calls
# DeformPosition under USE_VBO_MDV exactly as it does for Ghoul2.
#
# After the fix, on the vertex-buffer path: wave 468, move 97 thousandths,
# control still exactly zero.
#
# BULGE IS STILL OPEN and is reported rather than gated, which is why this lane
# can be in the stage list at all: the three that work are guarded and the one
# that does not is printed every run.
#
# CLOSED, and the last step of the diagnosis was the interesting one.
#
# It was located by four probes in the shader rather than by reasoning - the
# reasoning was wrong twice before the probes:
#
#   return pos                                     drawn, 2016 px
#   return pos + normal * 4.0                      drawn, 2464 px
#   return pos + normal * scale(.., 0.0, ..) * 4   drawn AND animating, 392
#   return pos + normal * st.x * 4.0               NOT DRAWN
#
# Which said: st is not a value, it is a poison. The arithmetic comes out
# non-finite and the triangle is discarded. Bulge is the only one of the five
# deforms that touches st, which is why it alone failed.
#
# And then the note here said "the attribute is bound, so it is the data that is
# wrong, look at the vertex input state" - and that was one step short, because
# THE ARGUMENT BEING PASSED WAS NEVER THE ATTRIBUTE. gen_vert.tmpl called
# DeformPosition( position, normal, frag_tex_coord0 ), and frag_tex_coord0 is
# this shader's OUTPUT varying; the first assignment to it is a hundred lines
# further down. Reading an unwritten out variable is undefined in GLSL and
# behaves exactly like a poisoned attribute would.
#
# The tell was sitting in the next file along: refraction.tmpl makes the same
# call with in_tex_coord0. The same value handled two ways in two files is an
# argument on its own, and it points at whichever one disagrees with the CPU
# path - RB_CalcBulgeVertexes reads tess.texCoords[0], the coordinate as it
# arrived. One token, twice.
#
# Setting the height or the width to zero in the fixture did not narrow it down
# and cost two runs. The reason is worth keeping: NAN TIMES ZERO IS NAN. A
# literal 0.0 in the shader removes the term; a zero uniform multiplied by a
# poisoned value does not. A deliberate zero is only a control if it removes the
# operand rather than scaling it.
#
# The bulge check is gated now: 0 pixels and spread 0 before, 504 after, and
# putting frag_tex_coord0 back turns it red on the first frame.
#
# One combination still goes to the CPU rather than the vertex shader, and it is
# not a workaround: an environment-mapped stage has no incoming texture
# coordinate at all - the pipeline does not bind st0 for those types - so there
# is nothing for the phase to be. RB_DeformTessGeometry runs before texture
# coordinates are generated and can read the one the vertex arrived with.
# ShaderRequiresCPUDeforms sends bulge-on-env there.
# The physical map, written six ways.
#
# A physically-based material carries roughness, metalness and occlusion, and
# the industry never agreed which channel holds which, so this renderer takes
# six spellings and turns them all into one order with a Vulkan image view
# swizzle - textureMapTypes[] in vk_local.h. ONE of the six was ever named by a
# fixture asset, rmoMap, so five of those swizzles had never been applied to a
# texel, let alone reached a pixel.
#
# Six squares, six packings, a DIFFERENT roughness in each, and each must come
# back as the exact byte the shader arithmetic predicts - mix(0.01, 1.0, v/255)
# times 255:
#
#   rmo    file R  20  ->  22        mosr   file A 140  -> 141
#   rmos   file R  60  ->  62        orm    file G 180  -> 181
#   moxr   file A 100  -> 102        orms   file G 220  -> 220
#
# All six measured exactly, first time out. So the five unused swizzles are
# right, which is a negative result worth having: this could as easily have been
# five defects.
#
# Six different values rather than six identical ones and a control square: six
# exact numbers cannot come out right by accident, and a renderer that ignored
# the texture would collapse all six onto one level. The control is built into
# the spread rather than standing beside it.
#
# It reads the ROUGHNESS DEBUG VIEW, and the second of the two reasons is the
# one that matters. The first is that the debug view is the value itself, so the
# check is an equality against arithmetic rather than against a shade of grey
# somebody chose. The second is that the shaded picture cannot be used at all:
#
#   A PHYSICALLY-BASED WORLD SURFACE COMES OUT BLACK ON THIS RENDERER.
#
# Measured on this fixture, same map, the only difference being two cvars:
#
#   r_normalMapping 1     11704 pixels of rgb(0, 0, 0)
#   r_normalMapping 0     11704 pixels of rgb(255, 108, 108)
#
# The same count either way, and that is what says they are DRAWN rather than
# skipped - not the vanishing draw the sky and the bulge turned out to be. They
# are shaded to nothing. To see it again: run this lane with r_debugView 0.
#
# Five of the debug views were run against it, one run each, and what they say
# does not add up - which is the most useful thing anyone has on this defect so
# far, so here it is exactly as measured. All five counts are the squares:
#
#   DF3_SMOKE_PHYS_VIEW=0    shaded      11616 pixels of BLACK
#   DF3_SMOKE_PHYS_VIEW=18   nl          11616 pixels of black - NL is zero
#   DF3_SMOKE_PHYS_VIEW=11   ambient     11616 pixels of rgb(185, 63, 63)
#   DF3_SMOKE_PHYS_VIEW=1    diffuse     11700 pixels of WHITE
#   DF3_SMOKE_PHYS_VIEW=3    roughness   six exact levels, all correct
#
# NL being zero is confirmed, so the light vector really does not arrive. But
# the shaded line is
#
#   out_color.rgb  = lightColor * reflectance * ( attenuation * NL );
#   out_color.rgb += ambientColor * diffuse.rgb;
#
# and the second term is ambient times diffuse, which the two views above say is
# rgb(185, 63, 63) times white. That is not black. The sum of a zero and a
# not-zero came out zero.
#
# Var_RenderMode is a VARYING and not a specialization constant - checked - so
# the debug views run in the same fragment shader invocation and the same
# pipeline as the shaded path. They are not reporting a different draw.
#
# So one of these is true and the next run should decide which:
#
#   the squares are not black but INVISIBLE, and what is being counted is
#   whatever is behind them. out_color.a = diffuse.a in the shaded path and the
#   debug branch forces out_color.a = 1.0, which would hide exactly this - so
#   the alpha and the blend state of that pipeline are the first thing to print;
#
#   or something after the two lines above overwrites out_color. There is a
#   dynamic-light block and a fog block below them.
#
# Both are cheap to settle and neither is a guess about lighting, which is what
# makes them the right next step rather than another theory.
#
# It matters well past this fixture: every material in this test has the shape a
# retail PBR texture pack uses to paint a map, and the one PBR lane that passes
# today draws a Ghoul2 character, which is a different path.
stage_smokephys() {
    DF3_SMOKE_PHYS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PHYS_DISPLAY:-:77}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same squares, shaded, which is a different question from the packings and
# needs a different run rather than a second screenshot in the same one: the
stage_smokephysshaded() {
    DF3_SMOKE_PHYS=1 \
    DF3_SMOKE_PHYS_VIEW=0 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PHYSSHADED_DISPLAY:-:93}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokedeform() {
    DF3_SMOKE_DEFORM=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_DEFORM_DISPLAY:-:78}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smoketcmod() {
    DF3_SMOKE_TCMOD=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_TCMOD_DISPLAY:-:79}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokecubemap() {
    DF3_SMOKE_SET="r_cubeMapping=1" \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_CUBEMAP_DISPLAY:-:81}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The one lane that still switches the validation layer off, and the only
# reason is arithmetic: this bench has two cores, the sanitizers already
# multiply the run, and the layer multiplies it again.
stage_smokesan() {
    DF3_SMOKE_LEAN=0 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_DISPLAY:-:98}" \
    DF3_SMOKE_NO_VALIDATION=1 \
    DF3_SMOKE_SOUND=1 \
    DF3_SMOKE_SCRIPT=1 \
    ASAN_OPTIONS=detect_leaks=0 \
    UBSAN_OPTIONS=print_stacktrace=1 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/san"
}

# WHY THE STAGES RUN ONE AT A TIME, since the obvious idea was tried and
# measured and did not work.
stage_text() {
    local seen=" " queue=( "$1" ) name text out=""
    while [ "${#queue[@]}" -gt 0 ]; do
        name="${queue[0]}"
        queue=( "${queue[@]:1}" )
        case "$seen" in *" $name "*) continue ;; esac
        seen="$seen$name "
        declare -F "$name" >/dev/null || continue
        text="$( declare -f "$name" )"
        out="$out
$text"
        while read -r callee; do
            [ -n "$callee" ] && queue+=( "$callee" )
        done <<< "$( printf '%s\n' "$text" | grep -o '\bstage_[a-z0-9_]*\b' )"
    done
    printf '%s\n' "$out"
}

# EVERY directory the stage names, not the first one. The first draft took the
# first and let "tests" run against a failed release build: stage_tests reaches
# stage_tests_cxx, which mkdirs $BUILD_ROOT/tests for its own output, and that
# name came out ahead of the release build stage_package assembles from. A
# stage that touches two build directories has to wait for both.
build_dirs_of() {
    stage_text "stage_$1" | grep -o '\$BUILD_ROOT/[a-z0-9]*' | cut -d/ -f2 | sort -u
}

is_build_stage() {
    case "$1" in
        release|debug|sanitizers|internallibs|windows) return 0 ;;
        *) return 1 ;;
    esac
}

FAILED_BUILD_DIRS=" "

for stage in "${STAGES[@]}"; do
    if ! declare -F "stage_$stage" >/dev/null; then
        echo "no such stage: $stage" >&2
        exit 2
    fi

    blocked=""
    if ! is_build_stage "$stage"; then
        for needs in $( build_dirs_of "$stage" ); do
            case "$FAILED_BUILD_DIRS" in
                *" $needs "*) blocked="$needs" ;;
            esac
        done
    fi

    if [ -n "$blocked" ]; then
        printf '\n=== %s ===\n' "$stage"
        printf '  NOT RUN: the %s build failed, and what is still in\n' "$blocked"
        printf '           %s is the previous tree. A stage against that\n' "$BUILD_ROOT/$blocked"
        printf '           answers about code that is not here.\n'
        failed+=( "$stage (not run: the $blocked build failed)" )
        continue
    fi

    run "$stage" "stage_$stage"

    if is_build_stage "$stage" && [ "${failed[*]: -1}" = "$stage" ]; then
        for needs in $( build_dirs_of "$stage" ); do
            FAILED_BUILD_DIRS="$FAILED_BUILD_DIRS$needs "
        done
    fi
done

printf '\n=== where the time went ===\n'
printf '%s\n' "${stage_seconds[@]}" | sort -rn | awk '{ printf "  %5ss  %s\n", $1, $2 }'
printf '  %5ss  TOTAL\n' "$(( $( date +%s ) - RUN_STARTED ))"

printf '\n'
if [ "${#failed[@]}" -ne 0 ]; then
    printf 'FAILED: %s\n' "${failed[*]}"
    exit 1
fi
if [ "${#unchecked[@]}" -ne 0 ]; then
    printf 'all stages passed, BUT %d CHECKED NOTHING:\n' "${#unchecked[@]}"
    printf '  %s\n' "${unchecked[@]}"
    printf 'A green run that skipped a check is not the same as a green run.\n'
    exit 0
fi
printf 'all stages passed (MSVC itself is not among them - see the note at the top)\n'
