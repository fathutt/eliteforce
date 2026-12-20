#!/bin/bash
# Eight retail maps, loaded and quit, and nothing looked at but words.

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
    MAPS=( yavin1 hoth t1_sour t1_rail korriban t2_trip t3_bounty vjun )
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
        +set com_errorDialog 0 +set con_notifytime 0 +set devMode 1 \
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
