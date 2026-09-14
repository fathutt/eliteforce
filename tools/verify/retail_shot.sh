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
# on. Point DF3_RETAIL_BASE at an unpacked base/ - the loose directories, not the
# pk3s - and nothing is copied into the tree.
#
#   DF3_RETAIL_BASE=/tmp/retail-jka \
#   tools/verify/retail_shot.sh <build> <map> [console commands...]
#
# Each extra argument is a console command run before the shot, so a camera
# position, a cvar or a whole sequence is one more argument.

set -u

HERE="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
BUILD="${1:?usage: retail_shot.sh <build-dir> <map> [commands...]}"
MAP="${2:?a map name, e.g. yavin1}"
shift 2

BASE="${DF3_RETAIL_BASE:?set DF3_RETAIL_BASE to an unpacked retail base/}"
ENGINE="$BUILD/df3.x86_64"
DISPLAY_NUM="${DF3_RETAIL_DISPLAY:-:120}"

[ -f "$ENGINE" ] || { echo "not built: $ENGINE" >&2; exit 2; }
# Checked per entry below, since BASE may name several.

RUN="$( mktemp -d )"
trap '[ "${DF3_RETAIL_KEEP:-0}" = "1" ] || rm -rf "$RUN"' EXIT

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

# THE FALLBACK NAMES ARE NOT NEEDED ANY MORE, and what they worked around is
# worth keeping written down.
#
# The fixture's layout used to be copied down under jahud.txt, jk2hud.txt and
# hud.txt as well as its own name. cg_hudFiles was CVAR_ARCHIVE and the retail
# default.cfg set it, so a +set on the command line did not survive: what
# reached cgame was Academy's own ui/jahud.txt, absent from this data set, and
# the fallback was the same file again. Both names missed and the run stopped
# before the map with "default menu file not found: ui/hud.txt" - a message
# naming a third file nothing ever opened.
#
# UI-90 took the reader, the cvar and the question out. Nothing opens a layout
# file, so no name has to be satisfied.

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
    echo "screenshot_tga df3_retail"
    echo "wait 30"
    echo "quit"
} > "$RUN/base/df3_retail.cfg"

# The display is owned rather than guessed at - see xvfb_own.sh, and the sweep
# it cost when this arithmetic lived in more than one file.
. "$HERE/xvfb_own.sh"

df3_xvfb_own "$DISPLAY_NUM" "1280x720" || exit 2
XVFB="$XVFB_PID"
trap 'kill $XVFB 2>/dev/null; [ "${DF3_RETAIL_KEEP:-0}" = "1" ] || rm -rf "$RUN"' EXIT

( cd "$RUN" && \
  DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="$RUN/xdg" \
  VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
  timeout -k 10 "${DF3_RETAIL_TIMEOUT:-900}" "./$( basename "$ENGINE" )" \
      +set fs_basepath "$RUN" +set fs_homepath "$RUN/home" \
      +set com_errorDialog 0 +set con_notifytime 0 +set s_initsound 0 \
      +set com_game academy +set devMode 1 \
      +set com_maxfps "${DF3_RETAIL_MAXFPS:-15}" \
      +set r_mode -1 +set r_customwidth 1280 +set r_customheight 720 \
      +exec df3_retail.cfg \
) > "$RUN/run.log" 2>&1

SHOT="$RUN/home/jedi academy/screenshots/df3_retail.tga"
OUT="${DF3_RETAIL_OUT:-/tmp/df3_retail.tga}"

if [ -f "$SHOT" ]; then
    cp "$SHOT" "$OUT"
    echo "wrote $OUT"
else
    echo "no screenshot; the last of the log:" >&2
    tail -40 "$RUN/run.log" >&2
    echo "run kept at $RUN (DF3_RETAIL_KEEP=1 to keep it next time)" >&2
    DF3_RETAIL_KEEP=1
    exit 1
fi

grep -E "liquid surfaces|material maps found|^ERROR|WARNING: .*(could not find|missing)" \
    "$RUN/run.log" | sort | uniq -c | sort -rn | head -20
