#!/usr/bin/env bash
#
# A screenshot of a RETAIL map, headless.
#
# WHY THIS IS NOT A LANE. Every other check on this bench runs against a fixture
# this repository generates, because the retail data is licensed and cannot be
# shipped, mirrored or committed. So this cannot gate anything and CI cannot run
# it: it is a diagnostic, and it exists because half the open questions in the
# backlog end with "judged by eye on retail" and then wait for somebody to be at
# their computer.
#
# What it answers that a fixture cannot: the fixture pool is 240 units across and
# the water's finest band tiles every 256, so what shows there is detail with
# none of the shape it is meant to sit on. Water is judged against a river, fog
# against a canyon, a sky against a horizon. Those exist in the retail maps and
# nowhere else.
#
# The data never enters this repository and never leaves the machine it is read
# on. Point JKX_RETAIL_BASE at an unpacked base/ - the loose directories, not the
# pk3s - and nothing is copied into the tree.
#
#   JKX_RETAIL_BASE=/tmp/retail-jka \
#   tools/verify/retail_shot.sh <build> <map> [console commands...]
#
# Each extra argument is a console command run before the shot, so a camera
# position, a cvar or a whole sequence is one more argument.

set -u

HERE="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
BUILD="${1:?usage: retail_shot.sh <build-dir> <map> [commands...]}"
MAP="${2:?a map name, e.g. yavin1}"
shift 2

BASE="${JKX_RETAIL_BASE:?set JKX_RETAIL_BASE to an unpacked retail base/}"
ENGINE="$BUILD/jkx.x86_64"
DISPLAY_NUM="${JKX_RETAIL_DISPLAY:-:120}"

[ -f "$ENGINE" ] || { echo "not built: $ENGINE" >&2; exit 2; }
# Checked per entry below, since BASE may name several.

RUN="$( mktemp -d )"
trap '[ "${JKX_RETAIL_KEEP:-0}" = "1" ] || rm -rf "$RUN"' EXIT

mkdir -p "$RUN/base" "$RUN/home" "$RUN/xdg"

# THE PAK DIRECTORIES ARE MERGED INTO base/, NOT LEFT AS SUBDIRECTORIES.
#
# An unpacked assets0.pk3 is a directory called assets0 whose CONTENTS are what
# the engine expects to find in base/ - maps/, textures/, default.cfg. Left as
# subdirectories the search path finds nothing at all, which is what the first
# run of this script did: "No game data found", looking for base/default.cfg.
#
# Ours goes down first and the retail data is copied over it with --no-clobber,
# so where both define a name ours wins. That is the same order a player gets by
# putting our loose files in base/, and it is the whole point of the exercise:
# this has to be a picture of OUR engine on THEIR map.
for d in "$BUILD/base"/*/; do
    cp -r "$d" "$RUN/base/" 2>/dev/null
done

for f in "$BUILD/base"/*; do
    [ -f "$f" ] && cp "$f" "$RUN/base/"
done

# More than one set, colon separated, in the order they should win.
#
# The retail data is not always enough on its own: this set has no weapon models
# at all, and cgame stops with Com_Error on the first one it cannot find - so a
# directory of stand-ins goes down beside it rather than into it. Nothing is
# written back to either.
IFS=':' read -r -a BASE_DIRS <<< "$BASE"
for base in "${BASE_DIRS[@]}"; do
    [ -d "$base" ] || { echo "no such base: $base" >&2; exit 2; }
    for a in "$base"/*/; do
        cp -rn "$a"/. "$RUN/base/" 2>/dev/null
    done
done

# THE FIXTURE'S MINIMAL INTERFACE, and it is not a shortcut.
#
# The old menu system refuses to start without ui/menus.txt and a menu called
# mainMenu, and that whole tree - assets1/ui - is fifty-eight megabytes of retail
# data whose only job here is to satisfy a system we are in the middle of
# deleting. The bench already carries a four-file version of it for exactly this
# reason, and using it means this run boots on the same minimum a player with no
# retail interface would.
#
# Copied LAST and over the top, so if a retail ui/ is present it loses. What is
# on screen is meant to be our interface.
cp -r "$HERE/fixtures/base/ui" "$RUN/base/" 2>/dev/null

# AND UNDER THE NAME THE GAME MODULE FALLS BACK TO.
#
# cg_hudFiles is CVAR_ARCHIVE and the retail default.cfg sets it, so a +set on
# the command line does not survive: the value that reaches cgame is Academy's
# own ui/jahud.txt, which is not in this data set, and the fallback is the same
# file again. Both names then miss and the run stops before the map with
# "default menu file not found: ui/hud.txt" - a message that names a third file
# nothing ever opens.
#
# So the fixture's list goes down under every name the module can ask for.
for n in jahud.txt jk2hud.txt hud.txt; do
    cp "$HERE/fixtures/base/ui/jkx_hud.txt" "$RUN/base/ui/$n" 2>/dev/null
done

cp "$ENGINE" "$RUN/"

# The game library, which the engine loads out of base/ by name. Not part of the
# data at all - it is the other half of the binary - and forgetting it gives
# "Failed to load jagame library" three hundred lines into a log that otherwise
# looks like a clean start.
for lib in "$BUILD/games"/*/game/*.so; do
    [ -f "$lib" ] && cp "$lib" "$RUN/base/"
done

# The commands, as a config rather than as command line arguments: a map load is
# long, and +commands run before the map is up.
{
    echo "wait 10"
    echo "map $MAP"
    echo "wait 200"
    for cmd in "$@"; do
        echo "$cmd"
    done
    echo "wait 40"
    echo "screenshot_tga jkx_retail"
    echo "wait 30"
    echo "quit"
} > "$RUN/base/jkx_retail.cfg"

for pid in $( pgrep -f "Xvfb $DISPLAY_NUM " 2>/dev/null || true ); do
    pgid=$( ps -o pgid= -p "$pid" 2>/dev/null | tr -d ' ' )
    if [ -n "$pgid" ] && ! kill -0 "-$pgid" 2>/dev/null; then
        kill "$pid" 2>/dev/null || true
        sleep 1
    fi
done

Xvfb "$DISPLAY_NUM" -screen 0 1280x720x24 >/dev/null 2>&1 &
XVFB=$!
trap 'kill $XVFB 2>/dev/null; [ "${JKX_RETAIL_KEEP:-0}" = "1" ] || rm -rf "$RUN"' EXIT
sleep 2

( cd "$RUN" && \
  DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="$RUN/xdg" \
  VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
  timeout -k 10 "${JKX_RETAIL_TIMEOUT:-900}" "./$( basename "$ENGINE" )" \
      +set fs_basepath "$RUN" +set fs_homepath "$RUN/home" \
      +set com_errorDialog 0 +set con_notifytime 0 +set s_initsound 0 \
      +set com_game academy +set helpUsObi 1 \
      +set com_maxfps "${JKX_RETAIL_MAXFPS:-15}" \
      +set r_mode -1 +set r_customwidth 1280 +set r_customheight 720 \
      +set cl_hudLayout 1 \
      +set cg_hudFiles ui/jkx_hud.txt \
      +exec jkx_retail.cfg \
) > "$RUN/run.log" 2>&1

SHOT="$RUN/home/jedi academy/screenshots/jkx_retail.tga"
OUT="${JKX_RETAIL_OUT:-/tmp/jkx_retail.tga}"

if [ -f "$SHOT" ]; then
    cp "$SHOT" "$OUT"
    echo "wrote $OUT"
else
    echo "no screenshot; the last of the log:" >&2
    tail -40 "$RUN/run.log" >&2
    echo "run kept at $RUN (JKX_RETAIL_KEEP=1 to keep it next time)" >&2
    JKX_RETAIL_KEEP=1
    exit 1
fi

grep -E "liquid surfaces|material maps found|^ERROR|WARNING: .*(could not find|missing)" \
    "$RUN/run.log" | sort | uniq -c | sort -rn | head -20
