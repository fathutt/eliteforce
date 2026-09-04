#!/bin/bash
#
# Eight retail maps, loaded and quit, and nothing looked at but words.
#
# WHY THIS EXISTS, and it is not "more coverage". Three defects were fixed on
# one day - a stage colour applied twice, a patch flush that went to a draw
# during a load, a skin precache that took a sentinel for a directory - and all
# three commits had to say "no bench check". Not through carelessness: the
# fixture is a room with flat walls and one character, and every one of those
# three needs terrain, a curved surface big enough to overflow a tessellator
# pass, or an NPC that names the player. Inventing a fixture for each is more
# work than running the real maps, and the real maps were finding them anyway.
#
# WHAT IT CHECKS IS NOT THE PICTURE. Retail assets cannot enter this repository
# and there is no reference frame to compare against, so this reads the log and
# the exit code:
#
#   the map reached "where the load went"          it started at all
#   no "Script was not found"                      ICARUS resolved every name
#   no "PrecacheScript: Failed"                    and so did every precache
#   no ghoul2 skin missing                         every character was textured
#   no "Unexpected grid"                           the world buffer agreed with
#                                                  what was reserved for it
#   the process exited on its own                  no core dump on the way
#
# Every one of those lines was seen failing on 28 August 2026, on this list of
# maps, before the day's four commits: two of eight maps started.
#
# NOT IN CI, and it cannot be: CI has no retail installation. This is run by
# hand on a machine that has one, and it is not a per-commit check - it is what
# you run before believing a change to loading, materials, patches, models or
# ICARUS.
#
#   tools/verify/retail_maps.sh <build dir> <retail dir> [map...]
#
# The retail directory is what fs_cdpath is pointed at: the extracted game,
# holding base/. Nothing is copied out of it.

set -u

HERE="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
ROOT="$( cd "$HERE/../.." && pwd )"

BUILD="${1:-}"
RETAIL="${2:-}"
shift 2 2>/dev/null || true

if [ -z "$BUILD" ] || [ -z "$RETAIL" ]; then
    echo "usage: $0 <build dir> <retail dir> [map...]" >&2
    exit 2
fi

ARCH="$(uname -m)"
ENGINE="$BUILD/df3.$ARCH"

[ -f "$ENGINE" ] || { echo "not built: $ENGINE" >&2; exit 2; }
[ -d "$RETAIL/base" ] || { echo "no base/ under $RETAIL" >&2; exit 2; }

# The list, and it is the whole first act of Jedi Academy plus the two that
# were broken. Order is deliberate: the two that start fastest first, so a
# build that is broken outright says so in forty seconds instead of ten
# minutes.
MAPS=( "$@" )
if [ "${#MAPS[@]}" -eq 0 ]; then
    MAPS=( yavin1 hoth2 t1_sour t1_rail kor1 t2_trip t3_bounty vjun1 )
fi

# vjun1 is the heaviest of the eight - thirteen thousand VBO surfaces against
# t1_sour's eight - and on a software rasteriser it needs every second of this.
# A run that is killed by the clock reads exactly like a map that will not
# load, which cost an hour once already.
TIMEOUT="${DF3_RETAIL_TIMEOUT:-420}"
INMAP_WAIT="${DF3_RETAIL_WAIT:-150}"

WORK="$(mktemp -d)"
DIST="$WORK/dist"

# DF3_RETAIL_KEEP=1 leaves the logs behind. Decided here rather than at the
# end, because a trap that has to ask a question is a trap that deletes the
# thing you wanted on the path where it exits early.
cleanup() {
    [ -n "${XVFB_PID:-}" ] && kill "$XVFB_PID" 2>/dev/null
    if [ "${DF3_RETAIL_KEEP:-0}" = "1" ]; then
        echo "logs kept in $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

echo "assembling $BUILD into $DIST"
python3 "$ROOT/tools/package/assemble.py" --build "$BUILD" --out "$DIST" --quiet >/dev/null || {
    echo "assemble failed" >&2; exit 2; }

# The display is owned rather than guessed at - see xvfb_own.sh, and the sweep
# it cost when this arithmetic lived in more than one file. This one used to
# check whether a server was already there and reuse it, which is the same
# mistake in a friendlier shape: a server somebody else made is a server
# somebody else can take away, at a size nobody here chose.
. "$HERE/xvfb_own.sh"

df3_xvfb_own "${DF3_RETAIL_DISPLAY:-:97}" "1280x720" || exit 2

fail=0
printf '%-11s %-4s %-8s %s\n' map exit loaded "what the log said"

for m in "${MAPS[@]}"; do
    HOME_DIR="$WORK/home"
    rm -rf "$HOME_DIR"; mkdir -p "$HOME_DIR"
    LOG="$WORK/$m.log"

    pkill -9 -f "df3.$ARCH" >/dev/null 2>&1
    sleep 1

    DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="$WORK" \
    VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
    timeout -k 10 "$TIMEOUT" "$DIST/df3.$ARCH" \
        +set fs_basepath "$DIST" +set fs_homepath "$HOME_DIR" \
        +set fs_cdpath "$RETAIL" +set com_game academy \
        +set com_errorDialog 0 +set con_notifytime 0 +set helpUsObi 1 \
        +set com_maxfps 30 +set r_drawfog 0 \
        +wait 40 +map "$m" +wait "$INMAP_WAIT" +quit \
        > "$LOG" 2>&1
    rc=$?

    loaded=$(grep -c "where the load went" "$LOG")
    said=""

    [ "$rc" -eq 0 ] || said="$said exit=$rc"
    [ "$loaded" -ge 1 ] || said="$said never-loaded"

    for pattern in \
        "Script was not found:script-missing" \
        "PrecacheScript: Failed:precache-failed" \
        "no skin for:no-skin" \
        "Unexpected grid:grid-mismatch" \
        "Unexpected surface type:surface-type" \
        "Unexpected grid flush:grid-flush"
    do
        needle="${pattern%%:*}"
        label="${pattern##*:}"
        n=$(grep -c "$needle" "$LOG")
        [ "$n" -eq 0 ] || said="$said $label=$n"
    done

    # A SKIN THAT DID NOT REGISTER, but only the shape where that means
    # something.
    #
    # models/players/<model>/model_*.skin is the ghoul2 form, and every surface
    # in a .glm carries an empty shader name - so a miss there is a character
    # drawn with no textures. lower_*, upper_* and head_* are the md3 form, and
    # an md3 carries its own shaders: CG_RegisterClientSkin tolerates a miss on
    # the legs out loud, with its print commented out, and the retail mouse
    # droid is an md3 with one part and no skin files at all. Counting those
    # would make this lane red on every map with a mouse droid in it, for a
    # fact about the retail data that is nobody's defect.
    n=$(grep -cE 'did not register' "$LOG" | head -1)
    # [^ ]* and not [^ ]+ on the model name, on purpose: the empty one is a
    # case, not a typo. "models/players//model_default.skin" is what a caller
    # with no model name at all produces - fourteen of them on the retail
    # t2_trip - and it is the ghoul2 form, so it belongs on this side of the
    # line and not among the md3 misses.
    g=$(grep -cE 'RE_RegisterSkin: models/players/[^ ]*/model_[^ ]*\.skin did not register' "$LOG")
    [ "$g" -eq 0 ] || said="$said ghoul2-skin-missing=$g"
    if [ "$n" -gt "$g" ]; then
        # Said, not failed: this is the md3 shape, and it is worth seeing in
        # the table without turning the lane red.
        said_note=" (md3 skins not found: $(( n - g )))"
    else
        said_note=""
    fi

    if [ -n "$said" ]; then
        fail=1
        printf '%-11s %-4s %-8s FAIL%s%s\n' "$m" "$rc" "$loaded" "$said" "$said_note"
        # The first line that looks like a cause, so the table is usable on its
        # own and the log is only needed when it is not obvious.
        grep -m1 -E "ERROR|Script was not found|PrecacheScript: Failed|no skin for|model_[^ ]*\.skin did not register|Unexpected" "$LOG" \
            | sed 's/^/              /'
    else
        printf '%-11s %-4s %-8s ok%s\n' "$m" "$rc" "$loaded" "$said_note"
    fi
done

if [ "$fail" -ne 0 ]; then
    echo
    if [ "${DF3_RETAIL_KEEP:-0}" != "1" ]; then
        echo "run again with DF3_RETAIL_KEEP=1 to keep the logs" >&2
    fi
    exit 1
fi

echo
echo "OK: ${#MAPS[@]} retail map(s) loaded, no script, skin or geometry complaint"
