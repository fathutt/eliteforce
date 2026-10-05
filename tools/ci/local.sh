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
#
# "While a run is going, no file that run executes is touched" is the oldest
# rule in DF3-Claude-Rules.md, and bash reads a script as it goes - so a run that starts
# against one version and finishes against another executes a file that never
# existed. This one is the worst case of that: a sweep lives for the better part
# of an hour and dispatches every lane, so an edit landing in the middle of one
# does not fail cleanly, it splits the report - half the lanes measured against
# one set of stages and half against another, and a list of failures that are
# not real. Two sweeps have been lost that way.
#
# Four breaches of the rule say the rule is not enough: it has to be remembered
# by whoever is editing, at the moment they are thinking about something else.
# So the file stops being the thing that is executed. ROOT is passed through
# rather than derived, because the copy does not live under tools/ci and every
# path in here hangs off it.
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
BUILD_ROOT="${DF3_LOCAL_BUILD_ROOT:-/tmp/df3-local}"

# /tmp IS NOT STORAGE ON A SHARED MACHINE, AND THE DEFAULT LANDS THERE.
#
# Every run script on the rig sets DF3_LOCAL_BUILD_ROOT, which is why the build
# tree there survives - convention, not construction. One script written without
# it puts the whole tree, and the shared dependency clones with it, in a
# directory whose whole purpose is being cleared. The other project on this
# machine lost an evening to exactly that on 13 September, and DF3-Claude-Rules.md has
# carried the measurement since 3 September: a cold release lane is 1308 s and
# can fail on the network, against 97 s with a build root that persists.
#
# The default is NOT changed here. In the sandbox and on CI, /tmp is private,
# correct, and what everything expects. What is added is that the one dangerous
# combination says so: defaulting into /tmp on a machine that has the shared
# bench directory means this is the shared machine and nobody set the variable.
if [ -z "${DF3_LOCAL_BUILD_ROOT:-}" ] && [ -d "$( dirname "${DF3_BENCH_LOCK:-/mnt/f/df_remake/temp/bench.lock}" )" ]; then
    echo "WARNING: building into $BUILD_ROOT on a machine that is shared." >&2
    echo "  /tmp is cleared when the distro restarts, and it takes the" >&2
    echo "  dependency clones with it - a cold lane is 1308 s against 97." >&2
    echo "  Set DF3_LOCAL_BUILD_ROOT=/root/jkx-build before running here." >&2
fi
JOBS="${JOBS:-$(nproc)}"

# One place for what CMake fetches, shared by every build tree here.
#
# Without it each of the five trees clones RmlUi and Vulkan-Headers for itself,
# and any one of those clones can fail on its own. It did: a 502 from the proxy
# took out the sanitizer configure, and with it smokesan, which runs against the
# binary that configure would have built. Two stages lost to one transient
# network error in a run that was otherwise green.
export DF3_DEPS_DIR="${DF3_DEPS_DIR:-$BUILD_ROOT/deps}"

# AND ONE LOCK OVER IT, BECAUSE A CONFIGURE CAN DELETE WHAT A BUILD IS READING.
#
# The build trees are separate; the dependency tree above is not, and FetchContent
# does not populate it in place - when a build tree has no populate stamp of its
# own it REMOVES the shared source directory and clones it again. So a configure
# in one shard and a compile in another are a writer and a reader with nothing
# between them.
#
# What that looks like, from sweep 125 on 01.09:
#
#   job 1:  Building CXX .../rmlui_core.dir/StyleSheetNode.cpp.o
#           cc1plus: fatal error: /tmp/df3-local/deps/rmlui-src/Source/Core/
#           StyleSheetNode.cpp: No such file or directory
#   job 12: === cmake4 ===
#           Cloning into 'rmlui-src'...
#
# Three files of RmlUi, and with them internallibs and the two lanes that run
# what it builds. Nothing in the tree was wrong: shard 12 was re-cloning the
# sources shard 1 was compiling.
#
# There WAS a lock before this, and it covered configure against configure only
# - which is the collision of 29.08, a different one. A build takes it SHARED:
# builds only read the dependency sources, so they do not exclude each other,
# and a configure that wants to rewrite them waits for all of them.
#
# tools/ci/check_deps_lock.py refuses any cmake invocation in tools/ci that is
# not under one of the two.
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
#
# Four stages cost 1446 s of a 8070 s run and not one of them is a lane: a
# cross-compile for Windows, a sanitizer build and its run, and a debug build.
# What they catch is build-level - a warning that is an error somewhere else, an
# overflow the sanitizer sees - and none of it changes between two edits to a
# lane or to gamecode. Running them on every check of a screenshot is
# twenty-one minutes spent on a question nobody asked.
#
# So: "local.sh" runs the lanes, "local.sh full" runs everything, and the rule
# is the same one as for bundles - full before anything is called verified, and
# before a large theme is closed.
# WINDOWS IS NOT AN EXTRA, AND IT COST A RED CI TO LEARN THAT.
#
# This list is what a bare `local.sh` does NOT run - `full` adds it. windows sat
# here, so a sweep that reported eighty-six stages green had compiled Linux
# eighty-six times and Windows zero times. The SDL3 migration went out on two
# such sweeps and broke the MSVC build in the one file nothing here had looked
# at: SDL_SysWMinfo and SDL_GetWindowWMInfo are gone in SDL3, and the Win2K
# gamma clamp beside them had been compiling only because SDL_syswm.h dragged
# windows.h in behind it.
#
# The cross-build takes eight minutes and compiles every #ifdef _WIN32 branch in
# the tree. That is cheap next to finding out from a person that the artifact
# they downloaded does not exist, so it runs by default now.
#
# The three below stay opt-in for their own reasons: the sanitizers multiply a
# lane's time by four, debug is a second full build of the same sources, and
# smokesan needs the sanitized build to exist first.
BUILD_STAGES=( sanitizers debug smokesan )

LANE_STAGES=( policy release windows tests smoke smokedebug smokenoqueue smokelightvolume smoketonemap smokeshadowmap smokewide smokejo smokesave smokejosave smokereplay smokejoreplay smokeskin smokeskinshift smokelightmap smokehdrlightmap smokegamecmd smokeshadow smokecloud smokemapent smokemenumodel smokemenulight smokepbrchar smokevidrestart smokebloom smokescene smokeao smokevsync smokeresize smokemsaa smokedglow smokepicmip smokecubemap smokealltargets smokedebugviews smokerml smokermlmenu smokermlsettings smokejormlsettings smokefrontmenu smokedatapad smokeicons smokegoggles smokeshield smokescripta smokescriptb smokejoscripta smokejoscriptb smoketurn smokeminlight smokegridhot smokesun smokelimbs smokejolimbs smokecutscene smokejocutscene smokeskyclouds smokeshipsky smokebackdrop smokepatch smokepatchstitch smokesaveleak smokeselect smokebigface smokevertcolor smokemanifest smokenomanifest smokesdlkey smokeconfig smokeoverride smokeoverrideloose smokeoverrideearly smokeoverrideswapped smokesuffixmap smokesuffixnone smoketransparency smokecluster smokeprofile smokesoftparticles smokewater smokewatersoftoff smokewatersky smokewatermirror smokewaterstages smokewaterfall smokewatersteep smokestrings smokeuiloc smokeweather smoketcmod smokedeform smokephys smokephysshaded smokepak cmake4 internallibs internalpak internalimages move prepass fog noassets badbsp )

# A SLICE OF THE LANES, for a machine that has more than one of itself.
#
#   bash tools/ci/local.sh --shard 2/6
#
# The lanes are independent - each starts its own engine on its own display in
# its own temporary directory - so nothing stops them running on six machines at
# once. Nothing except that they were written as sixty-two steps of one job,
# which is one machine by construction.
#
# It buys nothing HERE and that is worth saying plainly: this bench has two
# cores and a single lane already saturates them, because lavapipe draws with
# the processor. Splitting a run across two cores that are already busy moves
# the same work around. Where it buys everything is CI, which has as many
# machines as you ask for and was using one of them.
#
# Round robin rather than contiguous blocks, deliberately. The lanes are not the
# same length - the cutscene ones wait out real seconds, the corrupt-map one
# exits in three - and consecutive lanes tend to be related and therefore
# similar, so contiguous blocks would put all the slow ones on one machine.
# Dealing them out one at a time mixes lengths without anything having to know
# what they are.
#
# The FIRST shard also runs the build and the checks that are not lanes, because
# something has to and doing it in all of them is the same work N times.
# MANY LANES AT ONCE ON ONE MACHINE, which is a different thing from many
# machines.
#
#   bash tools/ci/local.sh --jobs 6
#
# --shard was written for CI, where each shard is a bare machine that has to
# build for itself. On one machine that is exactly wrong: six copies of the
# build would race in one directory. So this builds ONCE and then deals the
# lanes out to N shards running side by side, which is what a machine with more
# cores than a lane can use is for.
#
# The number is the caller's because only the caller knows the machine. A lane
# is not one core: lavapipe draws with the processor and takes about four, so
# six lanes want twenty-four. On the two-core bench this is worth nothing and
# saying so is the point - the old note under --shard says "it buys nothing
# HERE", and HERE stopped being one place the day the work moved to a machine
# with twenty-four cores.
#
# Each lane already has its own display number and its own temporary directory,
# so there is nothing to keep apart beyond the build.
#
# SINCE 23.09 THE N IS A QUEUE, NOT N SHARDS. The shards were dealt in advance
# and the one that drew the long lanes held the wall; now N workers take lanes
# one at a time, the longest first by the last run's prices. See
# tools/ci/lane_queue.py. --shard stays as it was: it is for CI, where each
# shard is a machine.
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
#
# Two projects build and run on this machine. xvfb_own.sh already keeps two
# runs off one display; this keeps two runs off one MACHINE, which is a
# different failure - they do not collide on the screen, they collide on the
# processor, and what comes out is not an error but lanes whose timings and
# frames disagree with the reference. See tools/ci/bench_lock.sh and
# claude/DF-Shared-Bench-Lock.md.
#
# A compile does not take it. "local.sh debug" is a build, it finishes in
# seconds, and making it queue behind somebody's sweep would be a rule that
# costs more than the thing it prevents. The lock is taken when the selected
# stages include one that starts an engine.
_bench_note=""
for stage in "${STAGES[@]}"; do
    case "$stage" in
        smoke*|badbsp|noassets|fog|move|prepass|internalpak|internalimages)
            _bench_note="${#STAGES[@]} stage(s), first $stage"
            break
            ;;
    esac
done
# A SHARD OF --jobs RUNS UNDER ITS PARENT'S LOCK, and must not ask for it.
#
# The parent takes the bench before it fans out, and every shard is this same
# script with lanes in its list - so each shard asked for the lock too, found
# its own parent holding it, and waited for a process that was waiting for it.
# Sixteen shards sat at no processor for ten minutes and then gave up. It went
# unseen because the lock (13.09) came after the last --jobs sweep (01.09). The
# parent exports its pid; a shard skips the lock when the lock names that pid.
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
        #
        # internallibs builds an engine out of the vendored zlib, libpng and
        # libjpeg; internalpak and internalimages then RUN that engine. Round
        # robin put them in three different shards, and the two consumers came
        # up in one second each with "not built: /tmp/df3-local/internal/
        # df3.x86_64" - a message about a build that had not happened yet and
        # was going to, in another process, a minute later.
        #
        # Dealing them together keeps them in one shard and in this order,
        # because the list is walked in order and appended to in order. The
        # producer carries the group's place in the deal; the followers are
        # skipped where they stand.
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
    # its header says why. Until 23.09 this dealt the lanes out to N shards in
    # advance and the shard that drew the long ones held the wall: 59 minutes,
    # with shards finishing anywhere from 40 to 58.
    #
    # Each lane is one call of this script, under this run's bench lock
    # (DF3_BENCH_LOCK_PARENT - a lane that asked for the lock itself would
    # wait for the run that started it) and without the build, which is done.
    # Two image decoding threads per engine rather than one per core: sixteen
    # engines with twenty-three decoders each is 368 threads on 24, and the
    # sweep measured every lane at 2.6 to 2.9 times its own time alone. Two and
    # not none, so that the decode workers - and the races they have had - are
    # still what every lane runs through.
    #
    # The logs go to DF3_LOCAL_LOG_DIR, else beside the build, and outlive the
    # run; the price list the order comes from is beside the build too.
    #
    # DF3_LANE_MAP=DIR makes the lane map on the way (BENCH-TIME rule 3): each
    # lane gets its own coverage directory and open log, and DIR/lane_map.json
    # is written at the end. Only on a coverage build - see tools/ci/lane_map.py.
    #
    # The queue draws cheaply in every lane that does not refuse it
    # (BENCH-TIME rule 4; the set, the refusals and the measurement are in
    # smoke_headless.sh under DF3_SMOKE_CHEAP). On by default since 24.09, by
    # the owner's word, after ten lanes went from 1685 s to 474 s of lane time
    # with every one green and no measurement lost. DF3_QUEUE_CHEAP=0 draws
    # every lane in full, which is the first thing to try when a lane fails in
    # the queue and passes by hand. A map made with it on is a map of the cheap
    # run, and one made with it off is not.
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
# Every stage says how long it took, and there is a table at the end.
#
# The list has grown from twenty-six stages to thirty-one in two days and a
# person asked whether it had got slower. That question should not need asking
# twice: a bench that cannot say where its own time goes is in the same position
# as a renderer that cannot say why a surface is black, and this project has
# spent enough afternoons on the second version of that.
#
# Wall clock, not CPU: what matters is how long a person waits.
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
#
# Between CONFIGURATIONS it buys nothing: Release, Debug and the sanitizer build
# compile the same files with different flags, which are different cache entries.
# What it buys is the way this project actually works - mutation testing. Every
# fix here is proved by breaking it again: change a line, build, run the lane,
# put the line back, build, run it again. That second build is a cache hit on
# every object, and there are several of those a day.
#
# CI on GitHub uses sccache and stores its objects in the Actions cache, which is
# the same idea for a machine that starts empty every time.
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
    #
    # CMakeCache.txt records the source directory and the generator it was made
    # with, and cmake refuses outright when either differs: "does not match the
    # source used to generate cache", "Does not match the generator used
    # previously". Both refusals are right and both leave a person in the wrong
    # place: the build trees live under /tmp, the source can be a sandbox one
    # day and a checkout on a mounted disk the next, somebody configures a tree
    # by hand with the default generator, and the fix is always the same -
    # delete the tree.
    #
    # The source half was found by a full sweep on hardware: every lane ran and
    # the cmake4 stage failed in one second on a cache left behind by a session
    # whose source was somewhere else. The generator half was found by this
    # function the day after, on a release tree somebody had configured without
    # -G Ninja - which cost nothing to diagnose only because the first half had
    # already taught it to say the reason out loud.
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
    #
    # The rig has been building into /root/jkx-build since 4 September, which is
    # the point of it: an incremental tree is why a lane is a minute and not
    # twenty. But when gate c35 died with "'CBlockStream' was not declared", the
    # first suspect was a stale object file, and the only way to rule it out was
    # to delete 102 MB and build it all again. It was not the cause - BEN-86
    # was - and the gate paid for a full cycle to find that out.
    #
    # BEN-85 asked for "the number of objects older than HEAD", and that ruler
    # was tried and thrown away rather than shipped: on a healthy tree it reads
    # 490 of 490. HEAD is made AFTER the build that proves it, so every object
    # predates the commit it belongs to, and a number that says the same thing
    # about a healthy tree and a rotten one is not a measurement. Objects older
    # than the newest source file is no better - 341 of 490, because ninja
    # rebuilds what depends on a file and not the rest, which is its whole job.
    #
    # What does separate them is the SPREAD. A tree whose oldest object is from
    # this morning cannot be holding anything from last week; one whose oldest
    # object is nine days old is exactly the tree c35 was afraid of. Three
    # dates, no verdict.
    #
    # DELIBERATELY NOT A RULE THAT DELETES. Wiping before every gate would
    # double the gate to insure against a case that has come up once in a month
    # and was a false alarm when it did. This prints; the reader decides.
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
    #
    # The build trees are separate; the dependency tree is not. FetchContent
    # clones zlib, RmlUi, the Vulkan headers and SDL into one place so that six
    # build trees do not download SDL six times - and it has no lock. Two
    # configures that both decide a dependency needs populating run two git
    # checkouts in the same work tree, and the second one reads a source
    # directory the first is in the middle of writing.
    #
    # What that looks like: "File /tmp/df3-local/deps/sdl3-src/include/
    # build_config/SDL_build_config.h.cmake does not exist", from a directory
    # that has the file in it by the time anybody goes to look. It cost the
    # internallibs stage of a parallel sweep, on the first sweep after SDL was
    # added to the dependency tree, which is exactly when a new clone happens.
    #
    # A lock around the configure rather than around the fetch, because the
    # fetch is inside cmake and we do not get to put anything around it.
    # Configures are seconds and there are half a dozen of them in a sweep;
    # ninja is where the time goes and it is not serialised by this.
    # compile_commands.json, because one check needs the REAL command line.
    #
    # check_g2timing.py compiles two translation units with a define set, and a
    # checker with its own idea of the include paths proves something about a
    # build that does not exist. Ninja writes this file for nothing when asked.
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
    python3 "$ROOT/tools/ci/check_jk2mode.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_msvc.py" "$ROOT" &&
    python3 "$ROOT/tools/ci/check_commits.py" &&
    stage_workflows
}

# An invalid workflow file fails with no log to read, so it is worth catching
# here. Skipped rather than failed when actionlint is not installed: this script
# should not need the network.
#
# The skip is loud on purpose. It read as "(not checked)" once and got skimmed
# past, and CI then went red on two shellcheck findings in workflow shell that
# nothing local had looked at - which is the exact failure this stage exists to
# prevent. If it says SKIPPED, the workflows are unchecked and CI is the first
# thing that will look at them.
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
    # one: the YAML is read and the shell inside "run:" is not. That is the half
    # this stage exists for, and it degrades in silence - actionlint says nothing
    # about the tool it could not find and exits zero.
    #
    # It has now cost two red builds. The second was a run: block whose folded
    # scalar had a whitespace-only line left in the middle of it, so the command
    # was cut in two and the second half began with -DDF3_VK_TRACE. shellcheck
    # calls that SC2215, "this flag is used as a command name"; local actionlint
    # called it nothing at all and the stage passed.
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
    configure "$BUILD_ROOT/release" -DCMAKE_BUILD_TYPE=Release || return 1

    local rc=0
    deps_read cmake --build "$BUILD_ROOT/release" --parallel "$JOBS" || rc=$?

    # AND THAT WHAT WAS JUST BUILT IS STILL THERE.
    #
    # On 07.09 the rig linked against an object file that was 74% NUL bytes at
    # the correct length: the compiler had written it, the disk had lost most
    # of it, and ar put it in the archive anyway with a warning nobody was
    # reading. The link then failed with 45 undefined references, all naming
    # SOURCE symbols, and two gates went on the theory that the source was
    # wrong. It was not. The object was.
    #
    # THE CHECK RUNS WHETHER OR NOT THE BUILD SUCCEEDED, and that is the whole
    # point. The first version of this line was chained to the build with &&,
    # so a build that FAILED skipped it - which is precisely the case it
    # exists for. A green build does not need to be told its objects parse;
    # a red one does, because the error it prints names the source.
    #
    # 0.04 seconds for 425 objects - it reads each ELF header rather than
    # spawning nm - so this is free on every lane that builds.
    python3 "$ROOT/tools/verify/check_toolchain_noise.py" \
        --objects "$BUILD_ROOT/release" || rc=1

    return $rc
}

# EVERY CMakeLists IN THE TREE, CONFIGURED BY A CURRENT CMake.
#
# CMake 4.0 removed compatibility with everything below 3.5, which turns a
# cmake_minimum_required naming a single low number into a configure ERROR rather
# than a warning. tools/winsymbol/CMakeLists.txt said 3.1 and was found that way -
# by installing CMake 4 beside the system one and trying, not by reading release
# notes.
#
# CI runs on ubuntu-24.04, where CMake is 3.28, and would not have found it. It
# would not find the next one either, which is what this is for.
#
# From pip, into a directory of its own, because the point is a version NEWER
# than whatever the machine happens to carry - and on a machine that already has
# one, this quietly agrees rather than skipping.
#
# Configure only. Building with it proves nothing this does not, and costs five
# minutes.
stage_cmake4() {
    local venv="$BUILD_ROOT/cmake4-venv"
    local cm="$venv/bin/cmake"

    if [ ! -x "$cm" ]; then
        python3 -m venv "$venv" &&
        "$venv/bin/pip" install --quiet --upgrade cmake || return 1
    fi

    echo "  $( "$cm" --version | head -1 )"

    # UNDER THE SAME LOCK AS EVERY OTHER CONFIGURE, and this stage was outside
    # it. See the long note in configure(): FetchContent unpacks into one shared
    # directory for every build tree, so two configures at once can have one
    # updating a clone while the other reads it. That lock was written for
    # exactly this failure - and this stage does not go through configure(),
    # because it needs its own cmake binary, so it took no lock at all.
    #
    # What it cost: a sweep of 29.08 lost internallibs in three seconds to
    # "Failed to get the hash for HEAD" in deps/sdl3-src, and with it the two
    # lanes that RUN the engine internallibs builds. The same three lanes had
    # passed twenty minutes earlier when they were the only thing on the
    # machine. Nothing about them was wrong; they were dealt into a shard
    # running beside this one.
    deps_write "$cm" -S "$ROOT" -B "$BUILD_ROOT/cmake4" -G Ninja \
        "${SEED_ARGS[@]}" >/dev/null &&
    deps_write "$cm" -S "$ROOT/tools/winsymbol" -B "$BUILD_ROOT/cmake4-winsymbol" -G Ninja >/dev/null
}

# THE SAME TREE ON OUR OWN COPIES OF zlib, libpng AND libjpeg.
#
# Every other stage here builds against the system libraries, because that is
# what Linux gives you and it is the right default. The consequence went unnoticed
# for the life of this project: third_party/zlib, third_party/libpng and the
# bundled JPEG ARE NEVER COMPILED BY ANY CHECK WE RUN - and they are exactly what
# the Windows build the user actually launches is made of, because win_cross.sh
# passes -DUseInternalLibs=ON.
#
# So the copies could rot, and had: zlib was 1.2.8 from 2013 and the decoder was
# jpeg-9a from 2014. THAT REPLACEMENT HAS SINCE HAPPENED - DEP-02, DEP-03 and
# DEP-04 on 25.08 - and this comment went on saying otherwise for a week, which
# is how a stale note becomes a wrong decision: it was read on 02.09 as evidence
# that the Windows build still decodes JPEGs with a 2014 library, and that went
# into a commit message before anybody checked third_party/.
#
# What is there now is zlib 1.3, minizip from it, and libjpeg-turbo 2.1.5 -
# WITHOUT SIMD, which is a decision rather than an oversight and is the part
# still worth work: turbo's speed lives in hand-written assembly that needs NASM
# at build time, on the cross-build for Windows as well, and the simd/ tree is
# not vendored at all. On Linux this stage is the only place it matters, because
# every other build links the system libjpeg-turbo, which does have SIMD.
#
# Build only - no lanes of its own. What it answers is "do our copies still
# compile and link into a working binary", and the binary it produces is then
# handed to the ordinary lanes by the stage below.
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
#
# Shaders off, and that is not a shortcut. Nothing ever LAUNCHES this build - the
# engine runs out of the Release tree and out of the sanitizer tree - so its six
# hundred and four glslc invocations and its shaders.pak were being produced for
# a binary nobody starts. The slot table the C++ includes is still generated, so
# this compiles exactly what it compiled before.
#
# Measured: four hundred and eighty-one glslc runs saved on every run that
# touches a shader, about a third of ninety-five seconds.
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
        -DDF3_ENABLE_ASAN=ON -DDF3_ENABLE_UBSAN=ON &&
    deps_read cmake --build "$BUILD_ROOT/san" --parallel "$JOBS"
}

stage_tests() {
    python3 "$ROOT/tools/verify/selftest.py" &&
    python3 "$ROOT/tools/fontgen/selftest.py" &&
    python3 "$ROOT/tools/fontgen/build_fonts.py" --check &&
    python3 "$ROOT/tools/iconsgen/icons.py" --selftest &&
    python3 "$ROOT/tools/iconsgen/icons.py" --check &&
    python3 "$ROOT/tools/verify/make_test_bsp.py" --check &&
    python3 "$ROOT/tools/verify/make_test_material.py" --check &&
    python3 "$ROOT/tools/verify/make_test_glm.py" --check &&
    python3 "$ROOT/tools/verify/make_test_gla.py" --check &&
    python3 "$ROOT/tools/verify/make_test_seam.py" --check &&
    python3 "$ROOT/tools/verify/glm_strip_shaders.py" --check &&
    python3 "$ROOT/tools/ui/menu2rml.py" --selftest &&
    python3 "$ROOT/tools/verify/tga_colour_where.py" --selftest &&
    python3 "$ROOT/tools/verify/tga_roughness.py" --selftest &&
    python3 "$ROOT/tools/texgen/packmaps.py" --selftest &&
    python3 "$ROOT/tools/watergen/oceanfft.py" --selftest &&
    python3 "$ROOT/tools/watergen/build_water.py" --check &&
    python3 "$ROOT/tools/verify/tga_fade_sequence.py" --selftest &&
    python3 "$ROOT/tools/verify/tone.py" --selftest &&
    python3 "$ROOT/tools/verify/make_test_ibi.py" --check &&
    python3 "$ROOT/tools/verify/check_sav_codecs.py" --quick &&
    python3 "$ROOT/tools/shadergen/shadergen.py" selftest &&
    python3 "$ROOT/tools/skygen/make_clouds.py" --check &&
    python3 "$ROOT/tools/audit/cvar_reach.py" --selftest &&
    python3 "$ROOT/tools/audit/cvar_inventory.py" --selftest &&
    python3 "$ROOT/tools/package/assemble.py" --selftest &&
    stage_package &&
    stage_tests_cxx
}

# The one command that turns a build directory into a folder somebody can run
# the game from, run for real against the release build.
#
# Assembling by hand is what went wrong: five things under base/, instructions
# naming two of them, and three that never reached the install for months. A
# tool that fixes that and is never executed anywhere would be the same problem
# one level up, so it is executed here - and its output is then checked against
# the manifest, which is the same check the engine makes at startup.
stage_package() {
    local out="$BUILD_ROOT/dist"

    rm -rf "$out" || return 1
    python3 "$ROOT/tools/package/manifest.py" --check "$BUILD_ROOT/release/base" || return 1
    python3 "$ROOT/tools/package/assemble.py" \
        --build "$BUILD_ROOT/release" --out "$out" --quiet || return 1

    # And what came out is a complete install by the manifest's own reckoning.
    # Checking the source directory alone would pass on a tool that copied
    # nothing at all.
    python3 "$ROOT/tools/package/manifest.py" --check "$out/base" || return 1

    # The engine and one game module. The manifest says nothing about these -
    # it describes base/ - so without this the check is silent about exactly
    # the half a person cannot run the game without.
    [ -f "$out/df3.$(uname -m)" ] || {
        echo "assemble: no engine in $out" >&2; return 1; }
    # UNDER base/, which is where the engine looks for it first: the loader
    # tries the mod directory, then BASEGAME, then the root, so a module at the
    # root is found on the third pass after two misses that get printed and
    # read as a broken install.
    ls "$out"/base/*game*.so >/dev/null 2>&1 || {
        echo "assemble: no game module in $out/base" >&2; return 1; }

    ls "$out"/*game*.so >/dev/null 2>&1 && {
        echo "assemble: a game module is still at the root of $out" >&2
        return 1; }

    # AND A BUILD WITH NO SHADERS IS REFUSED.
    #
    # Every Vulkan shader is compiled into base/shaders.pak by the build and
    # none is compiled at runtime, so a folder assembled without it does not
    # start at all - the renderer calls Com_Error on the first frame. The
    # Windows cross-build turns the shader toolchain off, because MinGW has no
    # glslc, and six weeks of Windows packages were assembled, zipped and
    # delivered without one. Nothing said so: the manifest is read by the
    # engine, and the engine never got far enough to read it.
    #
    # So the refusal is checked here, on a copy of the release build with that
    # one file taken out - which is the state the cross-build is always in.
    local bare="$BUILD_ROOT/dist-noshaders"

    rm -rf "$bare" "$BUILD_ROOT/dist-bare" || return 1
    cp -a "$BUILD_ROOT/release" "$bare" || return 1
    rm -f "$bare/base/shaders.pak" || return 1

    if python3 "$ROOT/tools/package/assemble.py" \
            --build "$bare" --out "$BUILD_ROOT/dist-bare" --quiet >/dev/null 2>&1; then
        echo "assemble: a build with no shaders.pak was packaged anyway, and" >&2
        echo "that package cannot start - the renderer needs that file and" >&2
        echo "compiles nothing at runtime" >&2
        return 1
    fi

    # And it is TAKEN when one is offered, because refusing outright would make
    # an honest cross-build impossible to package. SPIR-V is the same on every
    # platform.
    rm -rf "$BUILD_ROOT/dist-bare" || return 1
    python3 "$ROOT/tools/package/assemble.py" \
        --build "$bare" --out "$BUILD_ROOT/dist-bare" --quiet \
        --shaders "$BUILD_ROOT/release/base/shaders.pak" || return 1

    # The manifest was written by a build that did not have the file, so it has
    # to have been written again - otherwise the thing the engine trusts to say
    # what should have arrived does not mention what did.
    python3 "$ROOT/tools/package/manifest.py" --check "$BUILD_ROOT/dist-bare/base" \
        || return 1

    rm -rf "$bare" "$BUILD_ROOT/dist-bare" || return 1
}

# The C++ checks that need no renderer. Compiled here rather than through CMake
# because they depend on one header apiece and nothing else, and a test that
# takes two seconds to build is a test people run.
stage_tests_cxx() {
    local out="$BUILD_ROOT/tests"
    mkdir -p "$out" || return 1

    c++ -O2 -Wall -Werror -o "$out/sky_projection_test" \
        "$ROOT/tests/sky_projection_test.cpp" || return 1
    "$out/sky_projection_test" || return 1

    # RATL'S NEVER-INSTANTIATED MEMBERS. A member of a class template is not
    # compiled until somebody names it, and members of map_vs had never been
    # named in twenty years - so they had never been compiled. This file names
    # them.
    #
    # It is the only proof available for that kind of fix: the release build
    # cannot go red over a template nobody instantiates, so "it still builds"
    # says nothing at all. Before the repair this compilation failed with the
    # defects at their own line numbers - previous() asking the VALUE for a
    # child where next() asks the node, insert() calling a dependent base
    # unqualified.
    #
    # list_vs was covered here too, and went with graph_triangulate.h under
    # RATL-09.
    # The two -Wno- are the ones the root CMakeLists already grants this code
    # (see the "Legacy noise we accept for now" block): RATL is Raven's and is
    # full of unused parameters and members initialised out of declaration
    # order. Granting them here and nothing more keeps the test honest without
    # turning it into a style sweep of a library this commit is not rewriting.
    c++ -O1 -g -std=c++20 -Wall -Wextra -Werror \
        -Wno-unused-parameter -Wno-reorder \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/ratl_containers_test" \
        "$ROOT/tests/ratl_containers_test.cpp" || return 1
    "$out/ratl_containers_test" || return 1

    # RATL-01, and this one was a live defect rather than dead code: the string
    # pool handed out the hash SLOT INDEX as a handle, zero included, while its
    # only caller spells zero "no string". About one string in SIZE_HANDLES was
    # therefore silently empty and equal to every other such string. The test
    # searches the same three-letter space the defect was measured over, finds
    # the string that lands in slot zero - "tkw" - and asserts its handle is
    # not the value that means nothing.
    #
    # SEEN RED against the header as it was, by compiling this same file
    # against git show HEAD:src/core/ratl/hash_pool_vs.h.
    c++ -O1 -g -std=c++20 -Wall -Wextra -Werror \
        -Wno-unused-parameter -Wno-reorder \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/hstring_handle_test" \
        "$ROOT/tests/hstring_handle_test.cpp" || return 1
    "$out/hstring_handle_test" || return 1

    # RATL-03: handle_pool's index mask is CAPACITY-1 rounded UP to a power of
    # two, and the table it indexes has CAPACITY entries. The two agree only
    # when CAPACITY is a power of two, and neither live pool is - 20 open files
    # against a mask of 31, 100 troopers against a mask of 127. Any handle from
    # outside the pool read past the end of the table.
    #
    # The sanitiser IS the assertion here: against the header as it was this
    # prints
    #   handle_pool_vs.h:157: runtime error: index 100 out of bounds for
    #   type 'int [100]'
    c++ -O1 -g -std=c++20 -Wall -Wextra -Werror \
        -Wno-unused-parameter -Wno-reorder \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/handle_pool_bounds_test" \
        "$ROOT/tests/handle_pool_bounds_test.cpp" || return 1
    "$out/handle_pool_bounds_test" || return 1

    # RATL-06: grid2_vs stepped a row by YSIZE_MAX where the layout is
    # x + y*XSIZE_MAX, and rangeBegin took its copy of the coordinates BEFORE
    # truncating them to the grid's bounds, so the truncation was thrown away.
    # The grid in the test is 8 by 5 on purpose: a square one cannot tell the
    # two dimensions apart, which is how the row step stayed wrong.
    #
    # SEEN RED against the header as it was - "FAIL: one row down is the same
    # column, one row on", then an abort inside rangeBegin's own assert.
    c++ -O1 -g -std=c++20 -Wall -Wextra -Werror \
        -Wno-unused-parameter -Wno-reorder \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/grid_bounds_test" \
        "$ROOT/tests/grid_bounds_test.cpp" || return 1
    "$out/grid_bounds_test" || return 1

    # RATL-10: one pool slot lost for good per duplicate insert. alloc_key
    # takes a slot, insert_internal returns on an exact match without linking
    # it, and only clear() could ever reclaim it.
    #
    # -DNDEBUG ON PURPOSE, and it is not a way around a check. 13d1c40 made the
    # duplicate-key assert live, so a Debug build now stops before this path is
    # reached - the assert is the development signal and the leak is what the
    # shipped build does. This measures the shipped build.
    #
    # SEEN RED against the header as it was: size grows from 2 to 7 across five
    # duplicate inserts of one key while the walk still sees 2.
    c++ -O1 -g -std=c++20 -DNDEBUG -Wall -Wextra -Werror \
        -Wno-unused-parameter -Wno-reorder \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/map_duplicate_slot_test" \
        "$ROOT/tests/map_duplicate_slot_test.cpp" || return 1
    "$out/map_duplicate_slot_test" || return 1

    # The sun's shadow volume: a basis, an orthographic projection and a fit to
    # eight points. Five claims about a matrix, none of which needs a renderer,
    # a window or a map - the same argument tr_sky_projection.h is here for.
    c++ -O2 -Wall -Werror -o "$out/sun_shadow_test" \
        "$ROOT/tests/sun_shadow_test.cpp" || return 1
    "$out/sun_shadow_test" || return 1

    # The cluster grid: where the frustum is cut and which lights reach which
    # piece of it. Four claims about arithmetic, and the expensive one to get
    # wrong is a light that switches off at a cluster boundary - a straight edge
    # across the floor that moves when the player turns, and the hardest kind of
    # wrong to attribute by looking.
    #
    # UNDER THE SANITISERS HERE TOO, and it was not. The workflow has built this
    # one sanitised since it was written and this stage has not, so the two
    # spellings of "run the cluster test" answered different questions - and the
    # one a person watches was the weaker of the two. The file now runs the
    # shader's own source, which indexes a uniform array by an index it computes,
    # so a step off the end is exactly the failure to catch here.
    c++ -O2 -Wall -Werror -fsanitize=address,undefined -o "$out/cluster_test" \
        "$ROOT/tests/cluster_test.cpp" || return 1
    "$out/cluster_test" || return 1

    # THE RENDER GRAPH, which only the workflow ran until RG-01 gave it an
    # executor: the layer that turns compile()'s barriers into the one device
    # call and calls the passes. Its tests record that call instead of making
    # it. Sanitised, like the workflow's, and against the headers the build
    # already fetched rather than whatever the machine has installed.
    local vkh="${DF3_DEPS_DIR:-$BUILD_ROOT/release/_deps}/vulkanheaders-src/include"
    [ -d "$vkh" ] || vkh="$BUILD_ROOT/release/_deps/vulkanheaders-src/include"
    c++ -std=c++20 -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all \
        -I "$ROOT/third_party/volk" -I "$vkh" -o "$out/rg_test" \
        "$ROOT/tests/render_graph_test.cpp" "$ROOT/src/render/vulkan/rg_graph.cpp" \
        "$ROOT/src/render/vulkan/rg_execute.cpp" || return 1
    "$out/rg_test" || return 1

    # The frame profile's arithmetic. Not the clock - a clock cannot be tested
    # against itself - but the percentile: given a set of frame timings, is the
    # number reported as the 95th the one a person would find by sorting them
    # and counting. That is where a profiler lies and it lies quietly, because
    # an off-by-one in the rank is invisible on a thousand similar frames and
    # wrong by a factor of ten on the tail, which is the only part anybody
    # reads. Mutated five ways; every one of them goes red.
    c++ -O2 -Wall -Werror -o "$out/profile_test" \
        "$ROOT/tests/profile_test.cpp" || return 1
    "$out/profile_test" || return 1

    # The ext_data concatenation - the twenty lines that SIX loaders in this
    # tree each carried their own copy of, and that did not agree. Under the
    # sanitizers because the claim is not "the buffer does not overflow" but
    # the one a bound alone does not give you: NO FILE IS EVER READ BEFORE IT
    # IS KNOWN TO FIT. The two vehicle loaders read the file into a fixed
    # scratch buffer and asked afterwards - measured on the shipped code, a
    # .vwp one byte over the cap wrote past the end of a 262144-byte region
    # inside the read itself. Twenty thousand documents, seven mutations of
    # the header, every one of them red.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/ext_data_test" \
        "$ROOT/tests/ext_data_test.cpp" || return 1
    "$out/ext_data_test" || return 1

    # THE .wav HEADER, and the sample count that was a promise.
    #
    # Every sound in the game arrives in a pk3 and the reader was still Quake
    # 2's: five file globals and a chunk walk whose only boundary was "the
    # cursor is not past the end yet" - which is seven bytes short of a chunk
    # header. Measured on the shipped reader: a four-byte "RIFF" reads one byte
    # past a four-byte region, a bit depth of zero divides by it, and a chunk
    # length of 0x7fffffff overflows the round-up and leaves the cursor BELOW
    # the buffer. The fourth needs no broken file at all - the sample count was
    # the declared data length over the width, compared with nothing.
    #
    # The shipped reader is reproduced inside the test and every well-formed
    # file goes through both: safe and different is not an improvement. Eleven
    # mutations, every one red.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/wav_parse_test" \
        "$ROOT/tests/wav_parse_test.cpp" || return 1
    "$out/wav_parse_test" || return 1

    # THE MIXER'S SAMPLE ARITHMETIC (SND-10): rate conversion as a sound loads
    # and the limiter on the mix. A constant stays put at every quality and
    # ratio, a tone under both Nyquists comes through, a tone the lower rate
    # cannot hold is removed rather than folded down, and the limiter is
    # untouched below its knee and rising, symmetric and in range above it.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/snd_dsp_test" \
        "$ROOT/tests/snd_dsp_test.cpp" || return 1
    "$out/snd_dsp_test" || return 1

    # THE .roq PLAYER'S THREE FIXED BUFFERS, sized by the file.
    #
    # A frame size of 65536 passes a guard that says `> 65536` and then asks
    # FS_Read for RoQFrameSize + 8 into byte file[65536] - a WRITE of size 65544
    # off the end, wrong by exactly the chunk header. Quad info of 1024x1024
    # reads four megabytes out of a two-megabyte linbuf; 65535x65535 reads
    # seventeen gigabytes. Half the test is the other way round: 512x512,
    # 512x256, 320x240 and 256x256 have to keep playing, because a check that
    # refuses everything breaks every cutscene in the game.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/roq_check_test" \
        "$ROOT/tests/roq_check_test.cpp" || return 1
    "$out/roq_check_test" || return 1

    # THE .rof MOTION FILE, whose four header numbers were compared with
    # nothing. A four-byte "ROFF" reads past the end INSIDE G_ValidRoff - the
    # function whose job was to say whether the file is valid; a version 1
    # header claiming a thousand million frames presents twenty-four gigabytes
    # to the allocator; and the note-track walk is strlen with no boundary of
    # any kind. The frame count of version 1 is a float from the file cast to
    # int, so a NaN there was undefined before it was anything else. Fourteen
    # mutations, every one red.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/roff_check_test" \
        "$ROOT/tests/roff_check_test.cpp" || return 1
    "$out/roff_check_test" || return 1

    # "CHOP THE EXTENSION" - four copies of three lines in the two games that
    # turn "models/x/y.md3" into "models/x/y" so that "_d1.md3" can be pasted
    # on. len was strlen(ent->model) - 4 in an int, and ent->model is F_LSTRING
    # straight out of the map's entity lump. Measured under asan on buffers of
    # exactly MAX_QPATH: model "" puts the terminator four bytes BEFORE the
    # array, a 199-character name puts it 131 bytes after, and the Outcast form
    # hands strncpy a size of -4. The assert beside one of the four is not a
    # guard - NDEBUG is defined in everything but Debug.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/strip_ext_test" \
        "$ROOT/tests/strip_ext_test.cpp" || return 1
    "$out/strip_ext_test" || return 1

    # THE VALUE INSIDE A LINE'S QUOTES, from a .str or .sp file. The trim that
    # takes trailing whitespace off checked "is there anything here" ONCE,
    # before the loop that erases, so a value of nothing but spaces after the
    # opening quote emptied the string and then indexed it at minus one. The
    # measurement is the part worth having: at three spaces the run is GREEN
    # under asan, because a string that short lives inside the std::string
    # object, and at forty it is a read before the heap region.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/inside_quotes_test" \
        "$ROOT/tests/inside_quotes_test.cpp" || return 1
    "$out/inside_quotes_test" || return 1

    # THE AMBIENT SET READER'S TOKENISER, and the claim that matters is not a
    # bound: the same file in every form of line ending is taken apart
    # identically. sscanf's %s does not stop at the end of a line, so on a file
    # with LF endings the subWaves list never ended - five keywords and two
    # numbers were registered as sounds, every setting after it silently kept
    # its default, and the read ran three bytes past the end. On CRLF it did
    # not. Raven authored on Windows.
    #
    # On mutated files the claim is CONSERVATION, not "does it still parse": a
    # tokeniser that returns one empty string parses everything.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/amb_parse_test" \
        "$ROOT/tests/amb_parse_test.cpp" || return 1
    "$out/amb_parse_test" || return 1

    # AND THE GRAMMAR ABOVE IT, through the real entry point with no engine.
    #
    # The tokeniser's 1358266 checks say nothing about which keyword belongs to
    # which kind of set, when a set ends, or WHERE THE CURSOR IS LEFT when it
    # ends - and that last one cost a defect the same day, introduced by the
    # rewrite below it. sscanf reads a token without CONSUMING it, so when the
    # keyword loop ended on the name of the next set the scan resumed on that
    # name and found it; a reader that consumes does not, and a file with two
    # generalSet lines gave ONE. Nothing in the tree would have caught it.
    #
    # The claim is the tokeniser's one storey up: one file, four forms of line
    # ending, one answer - the sets AND the list of sounds it asked for, in
    # order - and the same on 40000 mutations.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/amb_sets_test" \
        "$ROOT/tests/amb_sets_test.cpp" || return 1
    "$out/amb_sets_test" || return 1

    # THE GPU TIMER'S QUERY-POOL LAYOUT AND ITS ZONE STATE MACHINE.
    #
    # Two ways to be wrong that no device reports: two different things landing
    # on the same query - which is one pass's time filed under another's, a
    # plausible table and a wrong one - and a pair only half written, which
    # vkGetQueryPoolResults answers with something undefined rather than with a
    # small number.
    #
    # The claim is conservation: every query index of every block is used by
    # exactly one (buffer, zone, entry, end), walked over a range of shapes so
    # that arithmetic right for 2 buffers and 5 zones cannot pass by accident.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/gpu_zones_test" \
        "$ROOT/tests/gpu_zones_test.cpp" || return 1
    "$out/gpu_zones_test" || return 1

    # THE GROUND RASTER MAP-01a DERIVES FROM A MAP, checked against the plane
    # equation on triangles the test writes down.
    #
    # AND THE FIXTURE IS A RAMP, NOT A FLOOR, which is the part worth repeating
    # here: a horizontal floor cannot tell a correct rasteriser from almost any
    # incorrect one - swap x and y, take the bottom surface instead of the top,
    # sample the middle of a face instead of interpolating, and every one of
    # those is invisible on a plane of constant height. Same lesson the water
    # lane learned by tilting its pool.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/heightfield_test" \
        "$ROOT/tests/heightfield_test.cpp" || return 1
    "$out/heightfield_test" || return 1

    # THE JOB POOL, AND THE ONLY TEST HERE THAT RUNS TWICE.
    #
    # The claim is conservation - every index of the dispatched range runs
    # EXACTLY ONCE, counted per index rather than in total, because a total is
    # satisfied by one index running twice and another not at all - over every
    # combination of worker count, range and group size, plus a job that
    # dispatches and waits, which is the deadlock a waiter that does not help
    # would produce.
    #
    # AND UNDER THE THREAD SANITISER AS WELL, because it is the only one of the
    # three that can see what this file is most likely to get wrong. Measured:
    # weakening the counter's release to relaxed passes every check under asan
    # and is a data race under tsan. The two cannot be combined in one binary,
    # so it is built twice.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/jobs_test" \
        "$ROOT/tests/jobs_test.cpp" "$ROOT/src/core/jobs.cpp" -pthread || return 1
    "$out/jobs_test" || return 1

    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=thread \
        -o "$out/jobs_test_tsan" \
        "$ROOT/tests/jobs_test.cpp" "$ROOT/src/core/jobs.cpp" -pthread || return 1
    "$out/jobs_test_tsan" || return 1

    # THE RULE BEHIND g_forceManual, on every combination of its four inputs.
    #
    # The engine half of that cvar cannot be checked here: observing it takes
    # Outcast's retail start scripts and the bench has none. So the DECISION is
    # a header with a test on it and the wiring is one call - which is the
    # honest split rather than a claim that the feature is covered.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/force_floor_test" \
        "$ROOT/tests/force_floor_test.cpp" || return 1
    "$out/force_floor_test" || return 1

    # WHICH SIDE EACH FORCE POWER IS ON - the table Academy shipped and nobody
    # read. Its three saber entries were labelled one place out of step with the
    # enum and cost nothing only because all three were nought, so the
    # replacement is a list of NAMES and this asks it about every power by name.
    # Order and completeness are somebody else's job: the compiler in a real
    # build (-Wswitch, no default) and tools/ci/check_force_side.py.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/force_side_test" \
        "$ROOT/tests/force_side_test.cpp" || return 1
    "$out/force_side_test" || return 1

    # WHAT A DECODER SAYS FROM A THREAD THAT MUST NOT PRINT - LOAD-01. The
    # picture decoders are moving onto workers, and Com_Printf writes into one
    # shared console buffer with no lock, so a complaint about a malformed file
    # goes into a buffer of the worker's own and the main thread replays it.
    #
    # The subtlety is all in the encoding, and it is one byte wide: the print
    # level is stored PLUS ONE because PRINT_ALL is nought, and a nought byte is
    # what ends the buffer. Stored as it comes, the commonest level in the engine
    # terminates the buffer in front of its own message and everything after it
    # is silently gone. Six mutations were run against this; the plus one, the
    # minus one, the room left for the next terminator, both drop counters and
    # the terminator Begin writes are each caught by a named check.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/decode_sink_test" \
        "$ROOT/tests/decode_sink_test.cpp" || return 1
    "$out/decode_sink_test" || return 1

    # THE .skin READER'S ARITHMETIC. Three places wrote a suffix test as an
    # index - &surfName[strlen(surfName)-4] against "_off", the store that
    # removes it, and name + strlen(name) - 5 against ".skin" - and strlen is
    # size_t, so a name shorter than the suffix wraps: measured under ubsan on
    # a one-character name, "index 18446744073709551613 out of bounds for type
    # 'char [64]'". Both inputs come out of a pk3. And RE_SplitSkins has three
    # output buffers, no size, and an output five characters LONGER than the
    # input it was measured against: asan, WRITE of size 6.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/skin_parse_test" \
        "$ROOT/tests/skin_parse_test.cpp" || return 1
    "$out/skin_parse_test" || return 1

    # THE SAVED-GAME CHUNK HEADER, which is somebody else's and was never
    # looked at: read_chunk takes two 32-bit lengths out of a .sav and hands
    # BOTH to std::vector::resize before a byte of payload has been read.
    # Twenty-four bytes of file ask for four gigabytes, twice. The bound was
    # returned by FS_FOpenFileRead the whole time and cast to void.
    #
    # And the sign of the declared size comes out of a BIT now: the shipped
    # -static_cast<int32_t>(size) is signed overflow for 0x80000000.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/saved_game_chunk_test" \
        "$ROOT/tests/saved_game_chunk_test.cpp" || return 1
    "$out/saved_game_chunk_test" || return 1

    # THE JPEG ERROR HANDLER, WHICH RETURNED. libjpeg has no way of returning
    # an error - everything goes through err->error_exit, and the library's own
    # rule is that it must not return. The shipped one called jpeg_destroy,
    # which frees the memory manager and every pool with it, and then returned
    # into a library that carries on as though nothing had happened. Measured
    # on sixty-four bytes that are not a JPEG: fifteen trips round the handler
    # and then SEGV inside jpeg_read_header. Any .jpg in any pk3, and the
    # screenshot inside a .sav.
    #
    # The test uses the ENGINE'S handler out of tr_image_jpg_error.h, not a
    # copy: putting the return back in that header is what turns this red, and
    # it turns it red with the same SEGV.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/jpeg_handler_test" \
        "$ROOT/tests/jpeg_handler_test.cpp" -ljpeg || return 1
    "$out/jpeg_handler_test" || return 1

    # THE PNG READER, WHICH HAD NO END. ReadBytes was a memcpy with nothing to
    # stop it, and PNGFileReader was built from a pointer and nothing else -
    # LoadPNG reads the length one line above and did not pass it. How far past
    # the buffer the engine reads was decided by the chunk lengths in the file.
    # And the output was asked for as width * height * 4, all png_uint_32:
    # 65536 x 16384 are both powers of two, both inside libpng's limits, and
    # four times their product is exactly 2^32.
    #
    # The mutations of the fixture have their CRC repaired afterwards. Without
    # that the first run was 40000 refused and 0 decoded - PNG has a checksum
    # on every chunk, so a raw mutation never reaches the decoder at all, and a
    # run that measured a checksum cannot be reported as a run that measured a
    # reader.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/png_bounds_test" \
        "$ROOT/tests/png_bounds_test.cpp" -lpng -lz || return 1
    "$out/png_bounds_test" || return 1

    # THE READER OF .sp FILES. A retail install's .sp files are the only copy
    # of Outcast's English text anybody has, and a mod can put its own beside
    # them, so every byte this sees came from outside. It had no test and could
    # not have one: a static function inside a file that includes server.h.
    #
    # Every buffer here is allocated to exactly its size on the heap, and that
    # is not tidiness: the mutation that writes the terminator one byte past
    # the end came back GREEN when the harness passed &std::string[0], because
    # a std::string of size n owns n+1 bytes for its own terminator. A
    # sanitizer that cannot see the fault it is on for is worse than none.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/sp_parse_test" \
        "$ROOT/tests/sp_parse_test.cpp" || return 1
    "$out/sp_parse_test" || return 1

    # The Outcast-to-Academy bone remap and, more to the point, the decision
    # about when to apply it. Neither half shows up in a frame until a character
    # is already folded up, and the bench draws no Outcast model at all.
    c++ -O2 -Wall -Werror -o "$out/ghoul2_bonemap_test" \
        "$ROOT/tests/ghoul2_bonemap_test.cpp" || return 1
    "$out/ghoul2_bonemap_test" || return 1

    # The Targa reader, against forty thousand malformed files. Built with the
    # sanitizers on and only here: the point of the mutation loop is that a read
    # or a write one byte outside a buffer is a fault, and without asan it is a
    # value nobody notices. Two seconds.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/image_tga_test" \
        "$ROOT/tests/image_tga_test.cpp" \
        "$ROOT/src/render/vulkan/tr_image_tga_decode.cpp" || return 1
    "$out/image_tga_test" || return 1

    # The BSP lump table, against forty thousand malformed headers. A map is
    # read before anything is drawn, so it is the earliest place a stranger's
    # bytes reach - and every lump offset in one used to be trusted.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/bsp_header_test" \
        "$ROOT/tests/bsp_header_test.cpp" \
        "$ROOT/src/core/cm_bsp_check.cpp" || return 1
    "$out/bsp_header_test" || return 1

    # The three model headers. A .glm arrives in a pk3 and R_LoadMDXM allocates
    # and copies ofsEnd bytes out of a buffer whose real length nothing had
    # looked at.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/mdx_header_test" \
        "$ROOT/tests/mdx_header_test.cpp" \
        "$ROOT/src/render/common/mdx_check.cpp" || return 1
    "$out/mdx_header_test" || return 1

    # Welding the normals of coincident model vertexes, and - the half that
    # matters - not welding the ones that are deliberate edges. The threshold is
    # the feature: in the retail kyle the angle between coincident normals runs
    # the whole way to a hundred and eighty degrees.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/mdx_weld_test" \
        "$ROOT/tests/mdx_weld_test.cpp" \
        "$ROOT/src/render/common/mdx_weld.cpp" || return 1
    "$out/mdx_weld_test" || return 1

    # THE SIZE OF A PICTURE WITHOUT DECODING IT - LOAD-01, and the piece the
    # whole change rests on. If this ever disagrees with the decoder, a texture
    # is created at one size and filled from another, silently. The engine
    # checks it against every picture it reads; this checks the files the retail
    # data cannot produce - truncated, lying, and not pictures at all. Twenty
    # mutations, and two of them found real gaps in the test rather than in the
    # reader.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/image_header_test" \
        "$ROOT/tests/image_header_test.cpp" \
        "$ROOT/src/render/common/image_header.cpp" || return 1
    "$out/image_header_test" || return 1

    # Which game is in a directory. The launcher's first question, driven
    # through a fake filesystem so that the shapes players actually have -
    # half-deleted installs, merged folders, a mod directory pointed at by
    # mistake - can be asked about at all.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/install_scan_test" \
        "$ROOT/tests/install_scan_test.cpp" \
        "$ROOT/src/app/install_scan.cpp" || return 1
    "$out/install_scan_test" || return 1

    # Which half of the launcher's command line is a directory and which half is
    # the engine's. Four lines of code and nine cases, because a launcher is
    # reached by dragging a folder onto it - so its argument list is whatever a
    # file manager, a shortcut or a shell script handed over, including an empty
    # word from an unset variable.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/launcher_args_test" \
        "$ROOT/tests/launcher_args_test.cpp" \
        "$ROOT/src/app/launcher_args.cpp" || return 1
    "$out/launcher_args_test" || return 1

    # And where a game might be, against a machine that does not exist: a
    # registry, a set of directories and a libraryfolders.vdf all written by the
    # test. None of that can be reached from here, which is exactly why the
    # search takes it through callbacks.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/install_find_test" \
        "$ROOT/tests/install_find_test.cpp" \
        "$ROOT/src/app/install_find.cpp" || return 1
    "$out/install_find_test" || return 1

    # Q_strncpyz, and the one case the C library will not promise: a buffer
    # copied onto itself. ADDRESS SANITIZER IS THE CHECK HERE - strncpy is
    # declared restrict on both pointers, so ASan stops at
    # "strncpy-param-overlap" the moment the dest == src guard comes out. The
    # rest of the file is there so the guard cannot be a behaviour change
    # wearing a bug fix: the padding strncpy leaves behind is asserted too.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror -DARCH_STRING='"x86_64"' \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/qstring_test" \
        "$ROOT/tests/qstring_test.cpp" \
        "$ROOT/src/core/q_string.cpp" || return 1
    "$out/qstring_test" || return 1

    # The vector type, against the array it replaces. Layout first - it is
    # checked by writing through one view and reading through the other, not by
    # asking the type about itself - then every operator against the same
    # arithmetic spelled out the old way.
    c++ -O2 -std=c++17 -Wall -Wextra -Werror \
        -o "$out/vec3_test" "$ROOT/tests/vec3_test.cpp" || return 1
    "$out/vec3_test" || return 1

    # The second pass over a model file: every LOD, every surface, every bone.
    # The header test above covers the top-level arrays; this covers what is
    # inside them, which is where both formats nest and where every offset is a
    # number out of a stranger's pk3.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/mdx_deep_test" \
        "$ROOT/tests/mdx_deep_test.cpp" \
        "$ROOT/src/render/common/mdx_check.cpp" || return 1
    "$out/mdx_deep_test" || return 1

    # Where the player is in the campaign, decided from two strings. Every
    # question the tier hub asks of tier_storyinfo and tiers_complete has a way
    # of being wrong that looks like a working screen - a substring match that
    # marks an unplayed mission finished, a list whose last word is dropped, a
    # campaign file that stops in the middle of a block.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/campaign_test" \
        "$ROOT/tests/campaign_test.cpp" \
        "$ROOT/src/core/campaign.cpp" || return 1
    "$out/campaign_test" || return 1

    # The savegame's run-length coding, round-tripped and then attacked. A .sav
    # is a file players send each other and every chunk of one goes through it.
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -o "$out/rle_test" \
        "$ROOT/tests/rle_test.cpp" \
        "$ROOT/src/core/rle.cpp" || return 1
    "$out/rle_test" || return 1

    # df3migrate's deciding half - text normalising, the consolidation rules,
    # the manifest, placing, the pk3 reader and the engine's search order, the
    # TGA reader, the PNG writer, .shader into .dfm, the model readers and the
    # glTF writer (own skeletons and the humanoid too) - on
    # two small games the test builds itself (AMG-01). No retail data.
    c++ -O1 -g -std=c++20 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -I "$ROOT" \
        -o "$out/migrate_test" \
        "$ROOT/tests/migrate_test.cpp" "$ROOT/tools/migrate/migrate.cpp" \
        "$ROOT/tools/migrate/image.cpp" "$ROOT/tools/migrate/material.cpp" \
        "$ROOT/tools/migrate/model.cpp" "$ROOT/tools/migrate/gltf.cpp" -lz || return 1
    "$out/migrate_test" "$out/migrate_test_tmp" || return 1

    # One zip handle, two readers. A pack keeps a single unzFile open and hands
    # it to every caller that did not ask for its own, and a zip handle carries
    # one position - so the second file opened from a pack used to take the
    # first one's place with nothing returning an error.
    #
    # minizip is third-party and is compiled without our warning set: it is not
    # our code to keep clean, and -Wextra -Werror on it stops the build on
    # unused callback parameters that are part of zlib's own interface.
    cc -O1 -g -w -I "$ROOT/third_party/minizip/include" \
        -I "$ROOT/third_party/minizip/include/minizip" \
        -c "$ROOT/third_party/minizip/unzip.c" -o "$out/unzip.o" || return 1
    cc -O1 -g -w -I "$ROOT/third_party/minizip/include" \
        -I "$ROOT/third_party/minizip/include/minizip" \
        -c "$ROOT/third_party/minizip/ioapi.c" -o "$out/ioapi.o" || return 1
    c++ -O1 -g -std=c++17 -Wall -Wextra -Werror -pthread \
        -I "$ROOT/third_party/minizip/include" \
        -o "$out/pk3_share_test" \
        "$ROOT/tests/pk3_share_test.cpp" "$out/unzip.o" "$out/ioapi.o" -lz || return 1
    "$out/pk3_share_test" "$out/pk3_share_test.pk3" || return 1

    # The sound codec, against a real compressed file. The headless bench never
    # plays one, so without this the decoder is unverified.
    c++ -O2 -std=c++20 -Wall -Werror -DARCH_STRING='"x86_64"' -DDF3_ENGINE \
        -I "$ROOT/src" -I "$ROOT/src/client" \
        -I "$ROOT/third_party" \
        -o "$out/snd_codec_test" \
        "$ROOT/tests/snd_codec_test.cpp" "$ROOT/src/audio/snd_codec.cpp" \
        "$ROOT/third_party/stb/stb_vorbis.c" || return 1
    "$out/snd_codec_test" "$ROOT/tools/verify/fixtures" || return 1

    # AND THE TWO DEBUG BLOCKS THAT WERE NOT SWITCHED OFF BUT UNCOMPILABLE.
    #
    # DEBUG_G2_TIMING guards a block in src/render/vulkan/tr_ghoul2.cpp and
    # another in src/render/ghoul2/G2_bones.cpp. Both call Com_OPrintf, which is
    # defined in tr_subs.cpp and was declared nowhere, so neither had been
    # compiled since the renderer stopped being a separate binary - and nobody
    # could tell "off" from "broken" by looking. Two front-end runs, taking the
    # real command line out of compile_commands.json rather than inventing
    # flags. Last, because it needs the release build to have configured.
    python3 "$ROOT/tools/ci/check_g2timing.py" "$BUILD_ROOT/release" || return 1
}

# Every smoke lane below this line runs under the Vulkan validation layer, and
# until today only this one did.
#
# DF3_SMOKE_NO_VALIDATION=1 sat in fourteen of the fifteen lanes. It got there
# by copying: the first lane that needed it needed it for a real reason, and
# every lane written afterwards started from that lane's four lines. What it
# cost is not theoretical. The layer named the two worst crashes of the last two
# days in one line each - the physically-based path binding a descriptor set it
# had not filled, and the sky drawing with set zero unbound - and in both cases
# the lane that would have caught it first had the layer switched off.
#
# Before switching them on, all fifteen were surveyed with it on, and the result
# is the reason this is a small change rather than a project: THIRTEEN OF THEM
# WERE ALREADY CLEAN. Not one validation message between them. The two that are
# not:
#
#   smokevidrestart   13 x VUID-vkCmdDrawIndexed-None-02721
#                     10 x VUID-vkCmdDrawIndexed-None-04007
#                      1 x VUID-vkCmdDrawIndexed-viewType-07752
#                     the missing sky after a restart, which is what that lane
#                     is currently for. It stays out of the stage list.
#
#   smokesan          not surveyed and still off - the sanitizers and the layer
#                     are both slow and this bench has two cores.
#
# The cost is time, and it was measured rather than feared: with the layer on a
# lane takes between forty-four and ninety seconds, which is inside every
# timeout as they stand. No lane needed its timeout raised.
stage_smoke() {
    DF3_SMOKE_LEAN=0 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE DEBUG BUILD WAS COMPILED AND NEVER RUN, for as long as there has been a
# debug stage. stage_debug configures and builds and stops; every smoke stage
# above and below runs "$BUILD_ROOT/release". So everything that exists ONLY in
# a debug build - which is to say every assert in the engine - had never once
# been executed by the bench.
#
# It went unnoticed because a green debug build reads like coverage. It is not:
# NDEBUG deletes the assert, so release proves the code compiles without it and
# debug proves it compiles with it, and neither runs it.
#
# What made this worth a stage rather than a note: 13d1c40 revived the
# duplicate-key refusal in ratl's set_vs and map_vs, dead for twenty years
# because nobody instantiated the member that carried it. Its only live
# consumer is ragl's navigation graph. "Does it fire" is a question about a
# RUN, and there was nothing to ask.
#
# The fixture has no navigation graph, so this lane does not answer that
# question either - it makes the question askable, and every other assert in
# the engine gets executed on the way past. The retail map with the graph on it
# is a separate lane and needs retail on a Linux disk.
#
# The debug tree is configured DF3_BUILD_SHADERS=OFF, so it has no shaders.pak
# of its own. The release one is the same artefact from the same sources
# through the same glslc - copied, not rebuilt, because building them twice
# would put four hundred glslc runs into a lane that is about asserts.
#
# It BUILDS the debug tree itself rather than assuming one is lying about.
# "debug" is not in LANE_STAGES - it never was - so a lane that only ran the
# binary would be running whatever the last person left there, which is the
# stale-object trap BEN-85 is about, with nobody watching.
stage_smokedebug() {
    if [ ! -f "$BUILD_ROOT/release/base/shaders.pak" ]; then
        echo "  no shaders.pak in the release tree - the release stage builds it"
        return 1
    fi

    stage_debug &&
    mkdir -p "$BUILD_ROOT/debug/base" &&
    cp "$BUILD_ROOT/release/base/shaders.pak" "$BUILD_ROOT/debug/base/shaders.pak" &&
    DF3_SMOKE_LEAN=0 bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/debug"
}

# The depth pre-pass, checked the only way it can honestly be checked: it is a
# change that is supposed to draw exactly the same picture. Filling the depth
# buffer with the opaque geometry before shading it lets the hardware discard
# occluded fragments, and every way of getting it wrong - a vertex transformed
# differently in the two passes, a surface that writes depth and then does not
# write colour - shows up as geometry that disappears. Comparing frames catches
# that; a run that reaches the end of the map does not.
#
# The tolerance is sixteen pixels, and all three numbers behind it were
# measured rather than chosen.
#
# The floor: six pairs of identical runs differ by at most one pixel, on the
# edge of the fixture's floor where the horizon crosses a pixel boundary.
# Getting it that low was most of the work - the sky moved, the view settled
# onto the floor over real time rather than over frames, the third-person camera
# trailed, a console cursor blinked. DF3_SMOKE_PLAIN in smoke_headless.sh lists
# what had to go.
#
# The tail: that distribution is not bounded at one. A tolerance of two failed
# once at four pixels, in the same place, which is a flaky gate - and a gate
# that fails at random teaches people to ignore it, which is worse than not
# having it.
#
# The scale of a real defect: the failures this stage exists to catch are a
# surface that vanishes because its two passes disagree about depth. That is
# hundreds to thousands of contiguous pixels. Sixteen sits an order of magnitude
# above the noise and an order of magnitude below the smallest thing worth
# catching, which is the whole of the argument for it.
#
# Multisampling is off here, and df3_sky.tga is out of the comparison. Both are
# scope rather than convenience, and the second one cost three wrong guesses,
# which is worth writing down because the wrong guesses were all plausible.
#
# The moment the fixture's floor became visible - it had been culled and never
# drawn, see make_test_bsp.py's drawindexes() - this lane went red on the sky
# frame, and only on the sky frame. Every other frame in the lane compares at
# zero.
#
#   Guess one: multisampling. The 1134 differing pixels were a quarter of the
#   way from black to white and never more, which is one sample of four. Turning
#   multisampling off took it to two pixels and looked like the answer. It was
#   not: it came back at 52.
#
#   Guess two: the screen wipe. The shot is taken after r_dissolveFreeze is set
#   back to -1, and how far a wipe gets in a given number of frames is a
#   question about real time. The wait went from twenty frames to two hundred.
#   Identical failure, same pixels.
#
#   Then the measurement, which should have come first. Dumping the differing
#   pixels: single pixels scattered along the line where the white floor meets
#   the black sky, white in one run and black in the other. And the control that
#   settles it - r_depthPrepass 0 against r_depthPrepass 0, the SAME setting on
#   both sides - differs by NINETY pixels on that frame, which is more than the
#   A/B comparison it was failing on.
#
# So this frame is not measuring the depth pre-pass. It is measuring where the
# floor's silhouette lands, which moves sub-pixel between runs and has done ever
# since there was a floor to have a silhouette. The pin in smoke_headless.sh -
# setviewpos before the shot - used to be enough when the frame was sky against
# nothing; it is not enough now.
#
# Skipping it keeps the other eight frames exact, which is what the lane is for.
# Widening the tolerance instead would have put it above ninety, and the
# defects this stage exists to catch - a surface that vanishes because its two
# passes disagree about depth - start at a few hundred contiguous pixels. That
# is not a margin, that is an overlap.
#
# What would earn the frame back: making the silhouette deterministic, which is
# a fixture question and is written down as one rather than left as a skip.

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
# would move every colour check in the shared fixture. RB_FogPass had never run
# in a headless test at all: the generated map carried no fogs and the retail
# maps are not in this repository, so a second blended pass over every fogged
# surface, its shader permutation and its texture coordinate generation went
# unexecuted.
#
# The check is two frames from one standing position seconds apart, differing by
# r_drawfog alone - so the floor is the same floor, unfogged white in one and
# fog-coloured in the other.
#
# The animated model is back in this lane, and the open defect it was taken out
# for does not exist. The note said "a fog run stops responding at the end -
# stuck inside the driver in vk_present_frame, three times out of three" and
# blamed the batch mesh path for leaving state the fog pass chokes on.
#
# Line 20 of that run's log:
#
#   WARNING: the command line holds more than 96 +commands; the last 9 were
#   dropped and will not run
#
# The last nine were r_drawfog, the fog screenshot, imagelist and +quit. The
# engine finished the frame before them, had nothing left to do, and rendered an
# idle map until the timeout - and an idle render loop's main thread is always
# inside vk_present_frame. The stack was read as a deadlock because it looked
# like one.
#
# Measured rather than argued: the futex the main thread waits on CHANGES
# between samples, so it is cycling and not stuck, and the process answers
# SIGTERM and shuts down cleanly through vk_shutdown.
#
# The bench had a check for this already - forbid 'were dropped and will not
# run'. It never fired, because the steps that would have tripped it had been
# removed from this lane on account of the hang they were believed to cause. A
# check cannot see a configuration that was deleted to avoid the thing the check
# is for.
#
# Both groups of steps are files now: eleven +commands for the model and
# thirteen for the fog become two apiece. Removing the model alone left the
# count at exactly ninety-seven, and the one command dropped was the +quit.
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
#
# Every other engine lane here loads a map that is right and asks whether the
# picture is right. None of them asks what happens to a map that is WRONG, and
# the answer to that is not a cosmetic question: SV_SpawnServer calls Hunk_Clear
# before CM_LoadMap, so a loader that walks off the end of a lump does it with
# the renderer's world already freed and no frame left to photograph. What a
# player gets is a dead process on a map that "sometimes does not work".
#
# The stage passes when a kind is refused with a message and the process
# survives to +quit. The kinds that do something else today are in
# tools/ci/badbsp_baseline.txt with what they do, and that file is the point of
# the lane rather than an apology for it - a strip that comes up green the day
# it is written is a strip nobody has shown to catch anything. On the commit it
# was written against, eight of twenty-two were refused, nine were loaded and
# stood in without a word, four segfaulted and one never came back.
#
# It is not a smoke lane and does not go through smoke_headless.sh: there is no
# picture to check, no screenshot to compare and no validation layer, and the
# twenty-two runs together take about as long as one smoke run does.
stage_badbsp() {
    DF3_BADBSP_DISPLAY="${DF3_BADBSP_DISPLAY:-:89}" \
        bash "$ROOT/tools/verify/bad_bsp.sh" "$BUILD_ROOT/release"
}

# The other upload path, run rather than merely compiled.
#
# This was a build option, and a build option that removes code selects a branch
# nobody compiles - DF3_NO_UPLOAD_QUEUE named struct members renamed years ago
# and functions that no longer existed. The answer then was a stage that BUILT
# it; the answer now is better, because it is a cvar and the bench can take the
# branch instead of only compiling it.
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
# the test, and it matters more now than when it was two builds: the branches it
# reaches are runtime branches, and a runtime branch nobody takes is not caught
# by any compiler.
# THE LIGHT A MODEL GETS WHEN THE MAP GIVES IT NONE - PBR-47.
#
# Its own stage rather than a rider on a character lane, because it needs the
# room's light switched off and every other character lane wants it on.
# THE LIGHT GRID PAST THE OVERBRIGHT BREAK, and the fixture is the mutation.
#
# DF3_SMOKE_GRIDHOT_FIXTURE picks which half-and-half grid the room is built
# with: gridhot (the default) puts both records over the break, where the shift
# normalises them to the same three bytes; gridsplit puts the same two halves
# under it, where they stay far apart. The check asserts the two frames AGREE,
# so the control is the run where they must not.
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
#
# This stage used to say "validation is off, and that is an exception rather
# than a preference: four device objects survive to vkDestroyDevice on this
# path". They do not any more. The whole lane runs clean under the layer, and
# the note is left here rather than deleted because the sequence is worth
# keeping: the objects were named by a lane that had the layer switched off, and
# what closed them was three unrelated fixes elsewhere. Nobody went looking.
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
#
# The fall is the measurement and the jump is the gate. A fall has no input in
# it: the player is dropped and gravity is integrated until he lands, so the
# speed he arrives at is a property of the integration alone. On a busy machine
# a whole fall takes ten steps and arrives seven per cent slow; with
# pmove_fixed on, the loaded runs land on the idle numbers. The figures are in
# smoke_headless.sh beside the code that produces them.
#
# Nothing here is gated on either number yet, and that is deliberate: the fix
# they measure is off by default, so a gate would be asserting the defect. What
# is gated is that he fell at all, that he came to rest ON the floor rather than
# through it, and that the jump left the ground - which is what caught the
# fixture having no collision in the first place.
#
# The jump's height is not gated and should not be until the input is held for
# a stated number of milliseconds rather than three frames: force jump keeps
# assigning the vertical velocity while the key is down, so the input itself
# changes with the frame rate. Five identical runs gave 12.54, 10.45, 12.63,
# 10.63, 10.45.
stage_move() {
    DF3_SMOKE_MOVE=1 \
    DF3_SMOKE_PLAIN=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MOVE_DISPLAY:-:87}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same fixture, out of a pk3.
#
# Every run before this one read loose files, so the archive half of the
# filesystem had never executed here at all: FS_LoadZipFile, the per-pack hash
# table, the pak branch of FS_FOpenFileRead, unzReadCurrentFile in FS_Read and
# the pk3 case of FS_Seek. That is how retail assets arrive and how every
# downloaded mod arrives, and none of it was covered.
#
# make_pk3.py deletes what it packs, so there is no loose copy to fall back to
# and no way for this lane to pass by reading the directory instead. Sound is on
# because the sound cache is one of the few callers that opens a file, keeps the
# handle and reads it in pieces.
#
# What this still does not reach, so that the next person does not have to
# re-derive it: the pk3 case of FS_Seek, which needs a caller that seeks
# backwards in an archived file, and the archive path under the sanitizers - the
# san lane above reads loose files.
stage_smokepak() {
    DF3_SMOKE_LEAN=0 \
    DF3_SMOKE_PK3=1 \
    DF3_SMOKE_SOUND=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PAK_DISPLAY:-:89}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Leak detection is off: the engine frees its zone in one go at exit and reports
# what it freed, which is a different accounting from the one LeakSanitizer does,
# and the noise would bury the errors worth reading. The validation layer is off
# too - one slow thing at a time, and the release run above already ran it.
#
# Sound is on here and nowhere else in the fast stages. Every run before this one
# passed s_initsound 0, so the mixer, the codecs and the ambient set code had
# never executed under a sanitizer at all - which is the cheapest place to look
# at a subsystem the bench has been walking past.
# A character wearing a skin that does not exist.
#
# This lane exists because of a sentence in the gamecode that was wrong and had
# been wrong since 2003: "it still loads the default skin's tga's because
# they're referenced in the .glm". A retail model references nothing - every one
# of the eighty-two surfaces in kyle/model.glm has an empty shader name - so a
# skin that fails to register does not leave a model with its own textures, it
# leaves a model with none, drawn through the default shader.
#
# The Academy gamecode reaches that every time g_char_model names a model whose
# skins are not in three parts while g_char_skin_* still hold their defaults.
# Reproduced with the retail files on the bench, and then made reproducible
# without them: the lane strips the shader names out of the fixture's own model
# and asks for a three-part skin it does not have. Green means the fallback to
# model_default.skin happened; anything else means it did not.
#
# A character wearing a skin that does not exist, and the two numbering spaces
# staying in step while it happens.
#
# This lane has now found two separate defects and it is worth saying what each
# was, because the second one only became visible after the first was fixed.
#
#   A .glm names no shaders of its own - all eighty-two surfaces of the retail
#   kyle carry an empty shader name - so a skin that fails to register leaves a
#   model with no materials at all rather than with its own. The gamecode falls
#   back to model_default.skin now.
#
#   And RE_RegisterSkin took a handle before it read the file, so a failed
#   registration still consumed one. The gamecode stores a CONFIGSTRING INDEX in
#   mCustomSkin and the renderer resolves it as a HANDLE; those agree only
#   because both sides count the same skins in the same order, and one failure
#   put them off by one for everything after it. That is the shape of the bug a
#   person playing reported as "models with no textures", and it is why the
#   coincidence held for twenty years and then did not.
#
# The lane makes a registration fail on purpose, which is exactly the input that
# desynchronises them, so it measures both. Mutation tested twice: against the
# build before the fallback the colour is absent, and against the build before
# the handle was released it is absent again, for the second reason.
# The same save-and-load round trip, as Jedi Outcast.
#
# It exists because of what was being changed the day it was written: Outcast's
# playerState_t grew Academy's fields so that one binary could hold one layout,
# and playerState_t is the structure a saved game is most sensitive to. The
# round trip was covered in one game of two, which is the same shape of hole as
# a lane that lives on one machine.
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
#
# Every surface in the fixture map was LIGHTMAP_BY_VERTEX with an empty lightmap
# lump, so R_LoadLightmaps, the lightmap atlas, the atlas texture coordinates
# and every lightmapped shader permutation were outside this bench entirely -
# and that is how every real map in both games is lit.
#
# It also makes the map's brightness a number. The ordinary floor is white by
# design, which is what makes the pixel checks exact and what makes "is the map
# brighter" unanswerable; the lightmap page is a flat 32 and its shader draws
# the page and nothing else, so the floor comes out at exactly
# 32 * 2^r_mapOverBrightBits. That question arrived from a player report about
# maps being too dark and the bench could not answer it at the time.
#
# Mutation tested: with the page at 200 instead of 32 the lane fails, and with
# r_mapOverBrightBits at anything but 2 it fails.
stage_smokelightmap() {
    DF3_SMOKE_LIGHTMAP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_LIGHTMAP_DISPLAY:-:92}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The other half of the lightmap fork: an EXTERNAL HDR page.
#
# R_LoadLightmaps splits on whether the BSP's lightmap lump has anything in it,
# and what is on the far side of that branch is not a variant - it is a second
# loader. Radiance floats instead of bytes, an R16G16B16A16_SFLOAT image instead
# of RGBA8, eight bytes per pixel instead of four. Every map built in the last
# ten years ships this way and this bench had never once taken the path.
#
# The first real map ever pointed at the engine segfaulted during load, in a
# memcpy sixteen megabytes past the end of a scratch buffer that had been
# allocated at four bytes a pixel and was being read at eight. Reintroducing
# that line makes this lane exit 139; that is what it is here for.
#
# The number it asserts is 81: the file is a flat 1.0, the loader's only scale
# on this path is the 1/pi it passes to R_ColorShiftLightingFloats - the
# overbright exponent the internal page gets is skipped - and 1/pi as a half
# float times 255 is 81.2. Predicted before the first run and matched exactly.
stage_smokehdrlightmap() {
    DF3_SMOKE_HDRLIGHTMAP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_HDRLIGHTMAP_DISPLAY:-:74}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A console command that reaches the GAME, which is a wire nothing here has ever
# tested.
#
# Every command this harness sends is a cvar or a command the ENGINE registers -
# map, screenshot_tga, wait, imagelist - and Cmd_ExecuteString finds all of those
# before it gets anywhere near the game's own table. So the branch that ends in
# ge->ConsoleCommand() had never executed on this bench, and a report that
# exitview did nothing on a live cutscene could not be told apart from a report
# that exitview never arrived.
#
# It arrives. entitylist prints ET_PLAYER, which nothing else in this engine
# prints, and exitview is claimed silently rather than coming back as unknown.
#
# What that settles, measured both ways with the same binary and the same file:
# run the cfg BEFORE the map and both commands come back Unknown command,
# because Cmd_ExecuteString falls through to CL_ForwardCommandToServer and
# sv.state is not SS_GAME yet. Run it after and they work. The wire was never
# the problem; the ordering was, and now something asserts the wire so the next
# report about a game command can be about the command.
# Retail Academy items in the fixture room: are the MD3 pickups drawn, and does
# spawning one from the console leave the level standing (FIX-62, FIX-63; the
# checks are in smoke_headless.sh under DF3_SMOKE_RETAILITEMS).
#
# NOT IN LANE_STAGES, and that is the point rather than an omission: it needs a
# retail install on a Linux disk, which CI does not have and must not be given,
# and tools/ci/check_lanes.py holds every stage in the default run to having a
# CI step. So it runs by name - "local.sh smokeretailitems" - on a machine with
# the data, and says SKIPPED on one without rather than going green.
stage_smokeretailitems() {
    local retail="${DF3_RETAIL_JA:-/opt/retail/ja/GameData/base}"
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
# HOWEVER SHORT THE FRAME. The trail is played again each cgame frame, and a
# primitive whose .efx names no life used to live the 50 ms default, so the
# copies on screen at once were ceil( 50 / frame time ): seven stacked at 144
# fps, one at 20. CFxOneFrame makes such a primitive live one frame.
#
# One repeater bolt, fired in df3_room with the retail Academy effects behind
# the run's own (fs_cdpath), counted by fx_census every two frames while it
# flies, the largest count kept - live primitives, a statement about the world
# rather than a picture. When the bolt leaves the muzzle is the weapon's
# business, so the lane samples rather than guessing a frame.
#
# THE FRAME IS SHORTENED WITH timescale, NOT com_maxfps. A software rasteriser
# draws twenty-odd frames a second whatever the cap says - asked for 125 it
# counted what it counted at 30 - and the effects run on game time, so a tenth
# of the timescale is a tenth of the frame as the trail sees it. "Long" is
# com_maxfps 20 at timescale 1, a 50 ms frame; "short" is timescale 0.1, a
# frame of a few milliseconds. Both are set only once the repeater is in hand:
# "wait" counts frames, and the weapon takes time to come up. The steps start
# with a wait of their own: run first, "give all" was lost often enough to
# leave the repeater unregistered and nothing to count.
#
# Four runs, long and short, with fx_oneFrameTrails on and off. On, both
# counts are what repeater/projectile.efx spawns - three Particles, the third
# "count 1 2", so three or four. Off is the control and has to show the defect:
# more in the short frame than in the long one. A run that counted nothing
# fired nothing and measured nothing.
#
# Not in LANE_STAGES, for the reason smokeretailitems is not: it needs a
# retail install. Runs by name, says SKIPPED without one.
stage_smokeretailfx() {
    local retail="${DF3_RETAIL_JA_ROOT:-/opt/retail/ja/GameData}"
    if [ ! -d "$retail/base" ]; then
        echo "  SKIPPED: no retail Academy under $retail (set DF3_RETAIL_JA_ROOT)"
        return 0
    fi
    local trails frame pace out kept n bad=0 samples="" i
    declare -A count
    for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16; do
        samples="$samples;wait 2;fx_census repeater/projectile"
    done
    for trails in 1 0; do
        for frame in long short; do
            if [ "$frame" = long ]; then pace="set com_maxfps 20;set timescale 1"
            else pace="set com_maxfps 30;set timescale 0.1"; fi
            out=$(mktemp)
            DF3_SMOKE_KEEP_RUN=1 DF3_SMOKE_CDPATH="$retail" DF3_SMOKE_MAP=df3_room \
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
#
# Found by reading a warning nobody had read: nine hundred lines of
# "RE_AddPolyToScene: NULL poly shader" per run, every run, traced with a
# conditional breakpoint to CG_PlayerShadow. cgs.media.shadowMarkShader is
# RegisterShader("markShadow"), which returns zero for a shader that is not
# there, and this fixture has never had one - so every frame of every lane has
# been asking for a shadow with no material and being told no.
#
# What the lane asserts is exactly that and no more: with the shader written in,
# not one shaderless polygon. Remove the shader and it goes red on the first
# frame; that is the mutation test and it was run.
#
# It does NOT assert the shadow is visible. The camera is first person, the
# ground under the player's feet is behind it, and cg_thirdPerson set at startup
# does not move it - the frame comes back identical to the pixel either way.
# Whatever decides third person in single player is not that cvar alone, and
# that is a separate piece of work.
stage_smokeshadow() {
    DF3_SMOKE_SHADOW=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SHADOW_DISPLAY:-:72}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# An entity whose refEntity type this renderer has no surface for, and what that
# used to cost.
#
# The lane was written to catch a coloured cross - RB_SurfaceEntity's default
# was RB_SurfaceAxis, a developer's orientation aid, drawn in front of the
# player in normal play. It found something worse on its first run:
# R_AddEntitySurface has no case for RT_CLOUDS either, and ITS default is
# Com_Error( ERR_DROP, "Bad reType" ). A map with an fx_cloudlayer in it - "mostly
# for bespin undercity but could be used other places" - did not look wrong, it
# threw the player back to the menu with four words.
#
# RT_LATHE reaches the same two defaults and is live in Jedi Outcast's cgame for
# the Galak Mech shield bubble, so fighting Galak in JK2 did the same.
#
# Both types are routed through now and draw nothing, and the renderer says
# which type once. What the lane asserts is that the level SURVIVES and that the
# type is named - not that clouds are drawn, because they are not implemented.
# Implementing RB_SurfaceClouds and RB_SurfaceLathe is a separate piece of work
# and the message is what will say when it is needed.
#
# The whole default branch of both switches was unreachable from this bench
# until the fixture had one of these entities, which is why this could only ever
# be reported from a real map.
stage_smokecloud() {
    DF3_SMOKE_CLOUD=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_CLOUD_DISPLAY:-:71}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A model the MAP owns, which is a path this bench had never taken.
#
# Everything drawn here until now was put on screen by the console - testmodel -
# or was the player himself. A map's prop is a different route in every respect
# that matters: G_ModelIndex gives it a CONFIGSTRING index at spawn, and cgame
# turns that index into a renderer handle in two separate places, the loop in
# CG_RegisterGraphics behind the loading screen and CG_ConfigStringModified
# afterwards. Which of the two a prop goes through is the difference between a
# level that is furnished when it appears and one where the furniture arrives a
# moment later in front of the player, which is what was reported from hardware.
#
# The lane photographs the same scene at thirty frames and at two hundred and
# requires them to agree. What it says today is a negative and worth having:
# the plain configstring path is NOT the pop-in - the prop is drawn in the same
# frame as the floor and the two counts are equal. Mutation tested by building
# the map without the prop.
stage_smokemapent() {
    DF3_SMOKE_MAPENT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MAPENT_DISPLAY:-:86}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A Ghoul2 model drawn by the menu system.
#
# Item_Model_Paint, its own refdef, its own light and ItemParse_asset_model_go
# had never executed on this bench. The menu system itself always has - the
# first screenshot of every run is the fixture's main menu - but every item in
# it was a coloured rectangle until now.
#
# It is honest about what it is not: it was written to measure the untextured
# lightsaber hilt and it does not, which the mutation test showed. See
# tools/verify/fixtures/base/ui/df3_model.menu.
stage_smokemenumodel() {
    DF3_SMOKE_MENUMODEL=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MENUMODEL_DISPLAY:-:85}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The same model, LIT rather than painted.
#
# The lane above draws it in a constant colour, which is what makes its check
# exact and also what makes it blind: a constant colour looks the same under any
# light, including none at all. So the menu's lighting - the no-world branch of
# R_SetupEntityLighting, which is the one every model a player sees before he
# has loaded anything goes through - had never reached a pixel on this bench.
#
# It was reported from hardware as "both models in the menu are burnt out", and
# this lane is what turned that into three numbers. df3/menu_lit is white and
# lit, so the pixel IS the lighting sum read back off the screen, and the gate
# is an equality on it. What each value means is written above the check in
# smoke_headless.sh.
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
#
# This lane crashed from the day it was written and was kept out of the stage
# list for it. What it was: both sky draw items were the only ones in the
# renderer that did not ask for their uniform descriptor set, so they recorded
# an empty range and RB_BindDescriptorSets bound nothing for them. In an
# ordinary run the cubemap sky pipeline does not exist and the draw is skipped;
# a renderer rebuilt by vid_restart has it, and the draw goes out with set zero
# unbound. VUID-vkCmdDrawIndexed-None-08600, and a segmentation fault in a
# lavapipe rasteriser thread.
#
# Mutation tested: put either sky item back to the old value and the lane
# segfaults again.
#
# Then it reported the next defect rather than crashing, which is what a lane is
# for: after a restart the sky came back as three faces that were "the wrong one,
# or the wrong way up", and the validation layer counted the reason.
#
#   before          15300 x VUID-vkCmdDrawIndexed-None-04007
#                   15300 x VUID-vkCmdDrawIndexed-None-02721
#                    1530 x VUID-vkCmdDrawIndexed-viewType-07752
#                   plus three faces reported wrong by the fixture
#
#   after                0, and the run ends on its own OK
#
# R_SkyCubePipeline remembered its pipeline INDEX in a file static, and file
# statics survive RE_Shutdown and R_Init while the pipeline table does not. The
# remembered number still looked valid after a restart and pointed at whatever
# pipeline had landed in that slot the second time round - a skeletal one, hence
# a bone vertex binding nothing bound, and a two-dimensional sampler handed the
# sky's cube view. Now the index is checked against the definition it is
# supposed to describe, which costs one memcmp and cannot go stale.
#
# IN the stage list as of this change. It was out of it from the day it was
# written, through two separate defects, and both of them were real.
#
# EIGHTEEN HUNDRED SECONDS, HERE AND IN EVERY OTHER LANE THAT PINS ITS OWN.
#
# Seven lanes set DF3_SMOKE_TIMEOUT for themselves because they are the long
# ones - twenty frames photographed, or two maps loaded, or a window resized
# four times - and nine hundred was the number that fitted them. It stopped
# fitting when lavapipe went single-threaded: the same work takes about twice
# the wall clock, and a sweep runs twenty-two of them at once. Measured on the
# first sweep after that change: smokealltargets was killed at 900 having spent
# 912 seconds, which reads as a hang and was a setting.
#
# Raising the DEFAULT from 600 to 1200 did nothing for these seven, because a
# pinned value is a pinned value. That is the lesson worth the paragraph: a
# per-lane override is invisible to anybody fixing the general case.
stage_smokevidrestart() {
    DF3_SMOKE_VIDRESTART=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_VIDRESTART_DISPLAY:-:83}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Bloom switched on and off in a running game.
#
# The TARGETS rung again, and the first setting moved onto it that was LATCHED
# before: turning a blur on used to destroy the device, re-upload every texture
# and reload the level. What it needs is the attachments, the render passes that
# name them and the pipelines built against those passes, which is what
# vk_restart_swapchain rebuilds.
#
# The threshold and the intensity move with it. Both are read where a pipeline
# is created, so they are the same rung; leaving them latched while r_bloom was
# not would have been two settings for one effect applying at different moments.
stage_smokebloom() {
    DF3_SMOKE_BLOOM=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_BLOOM_DISPLAY:-:102}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The scene's own attachments, switched in a running game.
#
# r_refraction and r_softParticles were latched and r_liquids was not, which was
# the worse of the two states: turning liquids on in a session that started
# without them gave water with no body, and the cvar's description said so
# instead of the code fixing it.
#
# The fixture has a pool, so this lane has a picture as well as the renderer's
# own line at each of the four states it walks through - and it walks back, so
# that a rung which rebuilds the targets and does not put them back is caught.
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
#
# The first rung of the ladder that replaces vid_restart, and the reason it is
# first: ON VULKAN r_swapInterval DID NOTHING AT ALL. The window layer's handler
# sits inside a GRAPHICS_API_OPENGL branch and the Vulkan present mode is chosen
# when the swapchain is built, so the setting has been dead since the renderer
# was transplanted - on did nothing, off did nothing, whatever the menu showed.
#
# What the lane asserts is that the CHEAP path ran: vk_restart_presentation
# rebuilds the swapchain and the framebuffers and leaves the render passes, the
# attachments and every pipeline alone. Measured, two changes in one run, both
# inside the same second; the lane costs the same 94 seconds as a plain smoke
# run. The expensive path - vk_restart_swapchain, which rebuilds every pipeline -
# is still what a surface going out of date gets, because that one may have
# changed format or size.
stage_smokevsync() {
    DF3_SMOKE_VSYNC=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_VSYNC_DISPLAY:-:99}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The window resized while the game runs, without restarting the renderer.
#
# Second rung of the ladder, and the one that took four numbers rather than one.
# The window resizes, the swapchain follows, and so must everything worked out
# FROM the window size - which vk_initialize computes once, at a moment when the
# window and the render target are equal by construction, and nothing recomputed
# afterwards:
#
#   gls.windowWidth       the floor the swapchain extent is clamped up to, so a
#                         shrunk window asked for a swapchain bigger than its
#                         own surface allows
#   vk.blitX0 / filter    where inside the window the picture lands. Quake3e,
#                         which this renderer descends from, keeps render size
#                         and window size deliberately separate for
#                         r_renderScale; we inherited the mechanism and only
#                         ever ran it at startup
#   vk.xscale2D           640x480 interface coordinates into pixels
#   gls.captureWidth      what a screenshot is a picture OF - the last one, and
#                         the one the lane could see, because the frame kept
#                         coming back at the launch size
#
# The observable is the SIZE of the picture and not its content: a screenshot is
# the window, so a resize that silently did nothing produces a perfectly good
# frame at the wrong dimensions, which no pixel check can catch.
stage_smokeresize() {
    DF3_SMOKE_RESIZE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_RESIZE_DISPLAY:-:76}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The sample count changed while the game runs.
#
# Third rung, and the one whose failure was not in the renderer at all. The rung
# itself is four lines - vk_set_multisample() re-reads r_ext_multisample and
# vk_restart_swapchain rebuilds the attachments, the render passes and every
# pipeline against the new count, which is why this one cannot be the cheap
# path. The lane set the cvar to zero and the run kept reporting "using 4x".
#
# r_ext_multisample is registered TWICE: once by the renderer and once by
# src/platform/sdl/sdl_window.cpp, which needed it back when the window carried a GL
# context and its sample count. A cvar's flags are the union of every
# registration, so the CVAR_LATCH in the window's copy latched the renderer's
# too, and the value the player set sat in latchedString waiting for the
# vid_restart this whole ladder exists to remove. Un-latching it in one of two
# places is un-latching it in neither.
#
# The observable is the renderer's own line, "MSAA max: Nx, using Mx", printed
# once per initialisation: the lane asks for a count and looks for a run that
# reports it. A screenshot cannot carry this - the fixture's geometry is axis
# aligned and four samples of a vertical edge are four identical samples.
#
# :75 rather than the next number up, because :76 to :99 were all spoken for and
# a lane that attaches to somebody else's server inherits its size. The stages
# here run one at a time so a collision would not usually bite, but the failure
# it produces - correct picture, wrong dimensions - costs an afternoon to read,
# and the range is cheaper to extend than that.
stage_smokemsaa() {
    DF3_SMOKE_MSAA=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_MSAA_DISPLAY:-:75}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Dynamic glow changed while the game runs, which finishes the TARGETS rung.
#
# Same machinery as the sample count above: vk.dglowActive decides whether the
# extract target, its multisample twin and the whole blur chain exist, and
# therefore whether the render passes naming them and the pipelines built
# against those passes exist. All three are rebuilt.
#
# The lane found a real defect on its first run, and it was not in the rung.
# vk_init_descriptors allocates the glow descriptor sets only if the effect was
# on when it ran - and it runs once, from vk_initialize. Turning glow on
# afterwards left an array of VK_NULL_HANDLE for
# vk_update_attachment_descriptors to write into: a segfault, inside the
# validation layer, during vk_restart_swapchain. They are allocated
# unconditionally now; the pool was already sized for them.
#
# Bloom, refraction and the cubemap are allocated the same conditional way and
# will need the same line when they get rungs.
#
# Two of these cvars are not in the rung and it is not an oversight: nothing in
# this renderer reads r_DynamicGlowWidth or r_DynamicGlowHeight. The glow
# targets are sized from gls.captureWidth. Both were CVAR_LATCH, which charged a
# video restart to apply a value nobody would then read; they are not latched
# any more.
stage_smokedglow() {
    DF3_SMOKE_DGLOW=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_DGLOW_DISPLAY:-:70}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Texture settings changed while the game runs - the TEXTURES rung, and the last
# one before EVERYTHING.
#
# A different KIND of rung from the three before it. Vertical sync, the window
# size, the sample count and dynamic glow all change the shape of the render
# target, so the answer is to rebuild what was built against it. These do not:
# r_picmip, r_texturebits, compression and r_intensity are applied when a
# texture is UPLOADED, and nothing keeps the original bytes. The answer is to
# read every file-backed texture from disk again, which R_ReloadImages does in
# place through the same replace-an-image machinery that was built to stop a
# crash when a cinematic changed size mid-level.
#
# Two exact numbers and a control. A sky face is 64 by 64 and r_picmip 1 makes
# it 32 by 32; textures/df3/wide is 4096 by 64 and stays there, because it is
# declared nopicmip so that the lane proving the 4096 ceiling is gone cannot be
# quietly halved. A reload that applied picmip regardless of the flag would pass
# the first check and break the lane next door.
#
# The first version of this lane measured the wide texture - the biggest thing
# in the fixture and the one texture in it that opts out. The fixture said so,
# in a comment directly above the shader.
#
# Found on the way: the reload fired during start-up, because registering a cvar
# marks it modified and this rung watches seven of them; and destroying an image
# whose upload was still recorded in the unsubmitted staging command buffer -
# vk_wait_idle waits for what was SUBMITTED, which that is not.
stage_smokepicmip() {
    DF3_SMOKE_PICMIP=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PICMIP_DISPLAY:-:69}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Cubemaps, which had never been generated on this bench.
#
# r_cubeMapping defaults to zero, so every run so far has skipped
# R_LoadCubemapEntities, R_AssignCubemapsToWorldSurfaces, the convolve command,
# vk_generate_cubemaps and the whole prefilter - two render passes, two
# framebuffers, two pipelines and their offscreen images, created and destroyed
# on a path nothing here took. The fixture needs no new data for it: the entity
# list the loader falls back to includes info_player_start, which the generated
# map already has.
#
# It found something on the first run, and closing it took two attempts and a
# reverted one in between - which is worth keeping, because the failed attempt
# is what made the right answer visible.
#
# Twelve validation errors, six per filter and one per cube face:
#
#   UNASSIGNED-CoreValidation-DrawState-InvalidImageLayout
#   ... expects VkImage to be in layout SHADER_READ_ONLY_OPTIMAL - instead,
#   current layout is COLOR_ATTACHMENT_OPTIMAL
#
# None of them carries a VUID number, and that is how the bench's own reporting
# defect was found: the block that prints validation findings tested a wider
# pattern than it printed and died under set -e when the two disagreed.
#
# THE FIRST ATTEMPT, reverted. The barrier at the top of vk_generate_cubemaps
# names SHADER_READ_ONLY_OPTIMAL as both the old and the new layout, which
# transitions nothing and asserts something. That reads like the wrong end, so
# it was corrected to say COLOR_ATTACHMENT_OPTIMAL as the old layout - and the
# count got worse, thirty-six VUID-...-commandBuffer-recording. The reason is a
# second finding worth having: vk_record_image_layout_transition has a case for
# COLOR_ATTACHMENT_OPTIMAL as a NEW layout and none for it as an old one, so the
# helper can put an image into being a colour attachment and cannot take one
# out, and the default arm is Com_Error( ERR_DROP ) - which drops the frame with
# the command buffer half recorded.
#
# Correcting both ends together cleared the original twelve and produced
# twenty-four of a new shape: half expecting SHADER_READ_ONLY and finding
# COLOR_ATTACHMENT, half the exact reverse. That symmetry is the message. It is
# not one end being wrong, it is the two ends disagreeing - and it says the
# barrier at the top was RIGHT all along.
#
# THE FIX, one deleted line. vk_generate_cubemaps ended by transitioning the sky
# cubemap to COLOR_ATTACHMENT_OPTIMAL. Nothing wants it there outside a render
# pass: the capture pass that fills it declares initialLayout = finalLayout =
# SHADER_READ_ONLY_OPTIMAL and moves it to the attachment layout internally
# through its own attachment reference. So the pass handed the image back
# read-only and this function then put it somewhere no one expected. Removing
# that transition takes the run to zero validation messages.
#
# Mutation tested: put the line back and the twelve come back.
#
# In the stage list as of this change. Twenty-four stages. It matters past
# cubemaps - the convolve is the machinery image-based lighting runs on, and the
# reflection term glass needs comes out of it (claude/Glass.md).
# Blending, which had never been measured here.
#
# The fixture drew opaque squares and one fogged pass, so blendFunc, its
# pipeline state and the ORDER surfaces are drawn in were exercised only by
# whatever the interface happens to do - which is 2D, unsorted, and says nothing
# about a translucent surface in a world.
#
# Four squares in one frame: an opaque backdrop and three translucent ones in
# front of it, one per blendFunc. All four are grey, so the histogram of grey
# levels IS the four composites, and the gate is an equality on each level.
# Predicted before the first run and measured after it, all four exact:
#
#   backdrop  rgbGen const 0.4                102, 73862 px
#   add       dst + src                       165,  4550 px
#   blend     src*a + dst*(1-a), a = 0.25     140,  4278 px
#   filter    dst * src                        51,  4620 px
#
# It is a sorting check as well, without being written as one: all three of
# those numbers are wrong if the backdrop is drawn after the squares, because
# they would be blending against the sky and the floor instead. A translucent
# surface that lands in front of something it should be behind shows up here as
# a different number rather than as a shrug.
#
# Mutation tested: turn the additive material opaque and the lane reports level
# 165 at zero pixels and names the blendFunc.
# Soft particles: a translucent surface fading out where it approaches solid
# geometry. Three squares at three distances from one backdrop, twice - with the
# fade off and on - so the lane measures the effect and not just the picture.
# CLUSTERED LIGHTING DRAWS THE SAME PICTURE - the only thing this lane is
# allowed to say.
#
# Everything else in this file measures a difference. This one measures its
# absence: the grid decides which lights a fragment tests, a light outside the
# radius contributed nothing anyway, and so a correct grid is invisible. Three
# frames, and the third - the lamp switched off - is what stops "invisible" from
# being satisfied by a room the lamp never lit.
#
# WHAT MUTATES IT, AND WHAT DOES NOT - because three mutations that ought to have
# broken it did not, and the reason is a fact about the design rather than a
# weakness in the lane.
#
# A mask can only change the picture where it says NO to a light that would
# otherwise have contributed. Saying YES to a light that is out of range costs
# nothing: the loop's own distance test rejects it a line later. And the cluster
# bounds are deliberately generous - the axis-aligned box of a frustum slab is
# larger than the slab - so the edge of the mask always sits OUTSIDE the edge of
# the light, where the falloff has already reached nought.
#
# So these three changed not one pixel, and all three are honest attempts:
#
#   the fragment's tile shifted by one     the neighbouring tile has the same
#                                          answer; the disagreement lands in the
#                                          margin
#   the y flip doubled, mirroring the      within a slice, every tile of this
#   tile row                               fixture's grid holds the lamp or none
#                                          of them does
#   the two tile counts swapped in the     iz*144 + ix*9 + iy against
#   flat index                             iz*144 + iy*16 + ix - the same SLICE,
#                                          permuted inside it
#
# What does break it is a grid that under-reports reach: halving the radius in
# ClusterAssignMask takes the equality from zero to 39381 pixels, and that is the
# defect this lane is actually for - the processor telling the card a lamp stops
# short of where it stops.
# THE FRAME PROFILE, PROVING IT PROFILED SOMETHING.
#
# Two dumps in one run: before com_profile is set, where it has to report
# nothing, and after two hundred frames, where the table has to be a table of a
# running game - frame above nought, scene and record and cull inside frame,
# percentiles climbing.
#
# The control half is the one that would be left out and it is the one that
# matters most: a profiler that ignores its cvar prints exactly the same
# plausible numbers as one that obeys it.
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
# second is the water. The lane above uses a one-stage material and passed for
# as long as the water existed while retail water was covered up on every map.
# What the pool reflects, with a sky over it to reflect.
#
# The lane above has no sky in its room, which is right for it and is exactly
# why it cannot ask this question: with no sky faces a liquid keeps the constant
# colour, and the constant is what this is here to replace.
stage_smokewatersky() {
    DF3_SMOKE_WATERSKY=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_WATERSKY_DISPLAY:-:92}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE SAME POOL WITH SOFT PARTICLES OFF, and every check in the water lane again.
#
# One startup cvar apart from smokewater, and it reuses that lane's whole battery
# rather than asserting anything new - because what broke was not a check, it was
# the assumption underneath all of them.
#
# r_softParticles gated the copy of the scene taken at the transparency break,
# and a liquid reads exactly that copy for a different reason: its body, its
# refraction and its shore foam are all measured against it. With the cvar off,
# the pool with r_liquids 1 and the pool with r_liquids 0 came back IDENTICAL -
# nought pixels apart - and the only thing left of the water was the wave normal
# and a highlight added over the top.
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
#
# The converter is the ruler for the whole migration, so it is measured against
# the thing it converts rather than against a file somebody wrote down: the
# fixture's own .menu becomes a document, and the two frames have to be the same
# picture apart from the old system's mouse cursor.
# The settings screen: shown, clicked, and asked how wide its rows are.
#
# Two questions no screenshot answers on its own. A click has to change ONE row
# and leave the other twenty alone, which is a statement about every pixel
# rather than about the average of the ones that moved; and a row has to fill
# the frame it is in, which is what says the document laid out as blocks rather
# than as a paragraph of inline boxes.
stage_smokermlsettings() {
    DF3_SMOKE_RMLSETTINGS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_RMLSETTINGS_DISPLAY:-:86}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The front screen, put up by the ENGINE rather than by the lane.
#
# Every other menu lane names a document. This one names none: it switches the
# new interface on and waits to see what the client decides to show, which is
# the only way to find out whether a player would ever reach it.
# The icon sheets, drawn and located.
#
# The first thing this interface draws that is not text, a box or a colour, and
# the first that needs a size from the renderer: a sprite sheet is placed INSIDE
# an image rather than stretched over a rectangle, so RmlUi divides by the
# image's dimensions and a nought there draws nothing at all.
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
# chosen by which file exists: rml/outcast/main.rml, or rml/main.rml where the
# two agree. A lane that only ever ran one game would pass with the fallback
# hard-wired and nobody would know until the other game shipped.
stage_smokejormlsettings() {
    DF3_SMOKE_GAME=jo \
    DF3_SMOKE_RMLSETTINGS=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_JORMLSETTINGS_DISPLAY:-:97}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# The light amplification goggles, which had never executed here.
#
# Three overlays hang over the game - binoculars, the disruptor's scope and
# these - and none was reachable from this bench: they need a zoom mode and a
# battery charge, and the fixture player had neither. Only the goggles are
# covered, because only they are a RENDERER path; the other two are retail
# sprites the redesign removes.
# Turning on the spot, with the turn animations off and then on.
#
# The switch exists, the animations exist in the retail skeleton, and the
# authors left two FIXMEs saying why it is off by default. None of that could
# be measured here until today, because the fixture skeleton had ONE FRAME and
# no skeletal animation in it could move a pixel: the lane that turned the
# feature on and off saw identical frames and could not tell "does nothing"
# from "cannot be shown".
stage_smoketurn() {
    DF3_SMOKE_TURN=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_TURN_DISPLAY:-:91}" \
    DF3_SMOKE_TIMEOUT=1800 \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# A compiled ICARUS script, which is what every retail level is made of and
# what this bench had never executed one line of.
#
# The blocker was that scripts are compiled and the compiler is a tool nobody
# has; make_test_ibi.py writes the .ibi directly. The lane asserts three
# things: the interpreter ran a statement, the statement reached the screen,
# and a script that waits on a task group nobody declared says so - which it
# did not do for twenty years, under a TODO asking for exactly that.
# AI-01: THE FIRST LANE ON THIS BENCH THAT ASKS ABOUT AN NPC RATHER THAN THE
# PLAYER.
#
# NOT IN LANE_STAGES AND NOT IN CI, DELIBERATELY, UNTIL ITS OBSERVABLE IS SOUND.
# Run it by name - "local.sh smokenav" - and read the findings in the commit
# that built it. Two things came out of its first run and both are fatal to a
# verdict:
#
#   the fixture's waypoint entities CRASH the map. Measured by bisecting the
#   fixture five ways: both variants carrying --navpath die before the run
#   reaches its own deadline marker, all three without it survive. Nothing is
#   printed between "Server: df3_nav" and the process ending.
#
#   and SET_NAVGOAL COMPLETES ITS TASK WHETHER OR NOT THERE IS ANYWHERE TO GO.
#   The variant with an NPC and no navgoal at all printed ARRIVED, and so did
#   the one whose character is NOTSOLID and therefore not even linked into the
#   world. The argument this lane was built on - that a print after SET_NAVGOAL
#   is a statement about arrival - is WRONG, and the bisect is what said so.
#
# A lane that cannot fail is not a lane, and a lane that passes on a character
# who never moved is worse. It stays out of the run until it asserts on the
# character's POSITION rather than on a print.
#
# stage_move is the player's fall, his jump and his gravity. Nothing until now
# has asked whether a CHARACTER can get anywhere, and that question is about to
# decide NAV-01 - replacing both games' navigation with Recast/Detour - with no
# number on the thing being replaced. This is that number's instrument.
#
# It needs the script trace (its verdict is two print statements) and it needs
# real time (a character walking 350 units), so it gets the script lane's
# timeout rather than the default.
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
#
# Everything the script lane asserts ran on Academy and only on Academy:
# stage_smokescript never set DF3_SMOKE_GAME, so it took the default, and
# stage_smokejo never set DF3_SMOKE_SCRIPT, so the Outcast lane ran the ordinary
# fixtures and no scripts at all. Outcast's interpreter had no cover of any kind.
# That matters because the next architectural step is to adopt Academy's ICARUS
# into Outcast, which would have been a change to the half nothing watches - a
# before-and-after with no before.
#
# It costs one stage and no new fixtures, and that was measured rather than
# hoped for:
#
#   * the two games' ICARUS ids are THE SAME. 77 names appear in both headers -
#     Outcast's tokenizer.h and interpreter.h against Academy's
#     IcarusImplementation.h - and all 77 carry the same value, TK_STRING 4
#     through ID_EOF 50. The compiled .ibi format is common, so every fixture
#     make_test_ibi.py already writes runs here unchanged.
#   * the 28 WL_DEBUG formats in TaskManager.cpp are byte for byte identical in
#     both trees, so every require and forbid in the lane matches on both sides
#     without a word changed.
#   * everything else the lane leans on exists in both: misc_model_breakable
#     with e_DieFunc behind "if ( ent->health )", SET_SKILL in the setTable and
#     in GetFloat, SET_CENTERTEXTCOLOR, the cvar_ prefix in GetFloat,
#     g_ICARUSDebug, and the three warnings the lane forbids.
#
# What is NOT claimed: that it passes. The point of the lane is to find out, and
# a red one here is a finding about Outcast, not a broken lane.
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
#
# Half of what a character looks like exists only in the moments after he is
# hit, and nothing on this bench had ever hit the player - so the shield, the
# pain animations and the head-up display reacting to damage were all
# unreachable. hurtme is a console cheat that damages the player the ordinary
# way, through G_Damage, so the armour absorbs it exactly as it does from a
# saber.
stage_smokeshield() {
    DF3_SMOKE_SHIELD=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SHIELD_DISPLAY:-:88}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Who the story is going to want back in one piece.
#
# g_saberRealisticCombat sets dismember outright and used to skip every check
# that could have spared anybody - including the one word Jedi Outcast's own
# bespin_platform says about Tavion through common/nodismember.ibi. The lane
# reads the rule out of the engine for five characters under three settings,
# because the fixture's character is a green quad with no limbs to take off and
# a body that keeps them looks the same as one that never could.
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

# Which definition of a material wins when two files declare the same name.
#
# Everything we will ever put on a retail level rests on this: we ship a
# material under a name the game already uses, and either ours is the one in
# force or the level looks exactly as it did and nothing says so.
#
# Measured, in four runs of which these two are the guards: a loose file beats
# one inside a pk3 whatever either is called, and between two loose files the
# LATER name wins. The other two runs are the controls - DF3_SMOKE_OVERRIDE
# takes early, late, loose and swapped - and their results are written in the
# comment beside the fixture.
# SKY-07: a surface shaded by the direction the eye is looking, and standing
# still while it does it. The second half is the defect being fixed: the material
# this replaces is one picture at two scales creeping at two speeds.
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
#
# They were run by hand when the rule was first measured and then left out of
# the sweep, which is the same as not having them: a rule with no control is a
# coincidence somebody wrote down. Both earned their place the day the file
# list learned to sort itself -
#
#   early    caught the sort reaching across search paths, where it turned "a
#            loose file beats a pk3" into "whichever is named later wins" and
#            would have stopped a base/shaders override from reaching a retail
#            install depending on what it was called;
#
#   swapped  is what says the loose-versus-loose answer follows the NAME rather
#            than which of the two files happened to be written first.
#
# Two minutes between them.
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

stage_smokepatch() {
    DF3_SMOKE_PATCH=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PATCH_DISPLAY:-:65}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# Two curved surfaces sharing an edge, and the crack between them closed.
#
# The lane above draws ONE patch, and the note beside its CI step used to claim
# that made "the patch stitching" run. It did not: R_StitchPatches works on a
# pair, and with one patch in the map R_TryStitchingPatch has nothing to pair
# it with. Eight MAX_GRID_SIZE breaks and the whole of the crack-closing code
# had never executed on this bench.
#
# What it reads is the engine's own count, not a picture, because a picture
# cannot tell a closed seam from a seam that was never open - both are a wall.
# One save file loaded three times, and the zone asked after each - SAV-14.
#
# JACoders/OpenJK#556 has said since 2014 that the save/load path leaks and that
# later loads run out of memory. Nobody there measured it and neither had we.
# LeakSanitizer is the wrong instrument - the engine frees its zone in one go at
# exit, which is a different accounting and would bury the errors worth reading -
# and the right one has been in the engine all along: zone_stats. A leak is a
# number that goes up once per load and never comes down, and three loads of one
# file show it where one load cannot.
stage_smokesaveleak() {
    DF3_SMOKE_SAVELEAK=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SAVELEAK_DISPLAY:-:112}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

# THE THREE SELECTION OVERLAYS, which until UI-89 were drawn by nothing at all.
#
# The cgame used to draw them and asked the engine where to put them, out of the
# retail HUD.MENU layout. That layout is not loaded, the ask returns false, and
# CG_DrawWeaponSelect has been returning early ever since - so "the weapon
# picker is on screen" was not a thing any lane could have told you, and this is
# the lane that can.
#
# ITS OWN LANE RATHER THAN A LINE IN THE SHARED IN-MAP STEP. Everything after an
# in-map step compares frames against each other, and an overlay that appears
# over a corner of the room would be a change to every one of them. The
# save-leak lane is here for the same reason and says so.
stage_smokeselect() {
    DF3_SMOKE_SELECT=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_SELECT_DISPLAY:-:113}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokepatchstitch() {
    DF3_SMOKE_PATCHSTITCH=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_PATCHSTITCH_DISPLAY:-:111}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokebigface() {
    DF3_SMOKE_BIGFACE=1 \
    DF3_SMOKE_DISPLAY="${DF3_SMOKE_BIGFACE_DISPLAY:-:109}" \
        bash "$ROOT/tools/verify/smoke_headless.sh" "$BUILD_ROOT/release"
}

stage_smokeshipsky() {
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
#
# The VBO model path has no vertex-colour attribute - no model format here
# carries one - so the shader supplies the missing factor itself, and it
# supplied zero. Four squares, four gens, four different wrong answers; the
# fixture and the levels are in df3_smoke.shader and the check is at the bottom
# of smoke_headless.sh.
#
# Its own display, like every other lane: two X servers on one number is how a
# frame from the wrong lane gets measured.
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
# extra frames a software rasteriser needs to settle between two debug views
# pushed the phys lane past its timeout and made six checks fail on screenshots
# that were never taken.
#
# A PHYSICALLY-BASED WORLD SURFACE USED TO COME OUT BLACK, for months, and the
# check is written against arithmetic rather than against a shade: 185, 63, 63
# is ambientColor times the albedo, which is what the sum has to be when NL is
# zero. The long note is at the check itself in smoke_headless.sh.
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

# The one lane that still switches the validation layer off, and the only reason
# is arithmetic: this bench has two cores, the sanitizers already multiply the
# run, and the layer multiplies it again. Every other lane runs under it, so a
# Vulkan usage error here would be caught by its release twin anyway - what this
# lane is for is the memory, not the API.
#
# AND IT RUNS THE SCRIPT FIXTURE, which is not decoration either.
#
# A compiled ICARUS file is a packed byte stream with no padding, so after one
# string of odd length every int in the rest of it is at an address that is not
# a multiple of four - and the interpreter read those ints by casting the
# pointer, which is undefined behaviour that happens to work on x86. It survived
# twenty-three years there and it survived this bench, because every string the
# fixture had ever written came to an even number of bytes and every script it
# produced was aligned end to end.
#
# It was found on a retail map instead, by this sanitizer, on a student putting
# his weapon away. The fixture now writes one statement whose data is three
# bytes, and this is the lane where that costs nothing and asks the question.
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
#
# The table below says where the forty minutes go, and it is not the builds:
# release 8s, debug 7s, windows 13s, sanitizers 10s, tests 32s, policy 3s -
# seventy-three seconds between them, because ccache and the shader skip in the
# Debug tree already did their job. The other forty minutes are twenty-five
# headless lanes at about ninety-five seconds each, run in sequence.
#
# So they were run two at a time. Measured, same commit, same machine:
#
#   sequential            2528s
#   two lanes at a time   2385s     six per cent
#   and                   FAILED: smokecubemap, smokephysshaded
#
# Six per cent, and two lanes failed because of the neighbour rather than
# because of a defect: smokecubemap went from 112s to 148s and smokephysshaded
# from 97s to 175s, straight past their timeouts. The reason is arithmetic that
# should have been done first - THIS MACHINE HAS TWO CORES, and lavapipe is a
# software rasteriser that already uses both of them. Two lanes do not share an
# idle machine; they fight over the same one.
#
# It stays sequential until the bench runs somewhere with cores to spare, and
# then this note is the thing to re-measure rather than a decision to reverse.
# On a machine with eight, twenty-five lanes at four at a time is worth having.
# A BUILD THAT FAILED LEAVES THE PREVIOUS TREE'S BINARY WHERE IT WAS, AND THE
# LANES THEN JUDGE THAT.
#
# Measured, 31 August: a game-module source failed to compile, "release" went
# red in three seconds, and the run carried straight on into tests,
# smokegamecmd and smokejo. All three executed. smokejo reported ok in 215
# seconds - against the engine and the .so left in /tmp/df3-local/release by
# the PREVIOUS build, which happened to be a mutation from an hour earlier that
# truncated an item's classname on purpose.
#
#     === where the time went ===
#         238s  smokegamecmd
#         215s  smokejo
#          32s  tests
#           3s  release
#     FAILED: release smokegamecmd
#
# A green lane on a binary that is not this tree is worse than a red one:
# nobody reads a green line. It is the same shape as the failure this file
# already carries a rule against - half a sweep measured against one version of
# a check and half against another - and it cost half an hour here hunting a
# defect in a fixture that did not have one, because smokegamecmd went red for
# the right arithmetic and entirely the wrong reason.
#
# So a stage that consumes a build directory does not run when the stage that
# fills it failed. It is REPORTED as not run rather than skipped quietly - an
# absent line reads as a pass to whoever greps the log for FAILED.
#
# WHICH DIRECTORY A STAGE NEEDS IS READ OUT OF THE STAGE, not out of a table
# here. A table is a second list to keep in step with the first, and the way it
# fails is silent: a lane added later against a build directory nobody added a
# row for is a lane back in the situation this exists to prevent. The bodies
# are walked transitively, because stage_tests reaches the release build
# through stage_package and names no directory of its own.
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
    stage_text "stage_$1" | grep -q 'cmake --build'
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
