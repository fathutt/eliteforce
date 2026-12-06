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
mkdir -p "$RUN/assets" "$RUN/data/ja" "$RUN/data/shared" "$RUN/user" "$RUN/xdg"
cp -r "$BUILD/assets/." "$RUN/assets/" 2>/dev/null || true
[ -d "$BUILD/data/shared" ] && cp -r "$BUILD/data/shared/." "$RUN/data/shared/" 2>/dev/null || true
[ -d "$BUILD/data/ja" ] && cp -r "$BUILD/data/ja/." "$RUN/data/ja/" 2>/dev/null || true

IFS=':' read -r -a BASE_DIRS <<< "$BASE"
for base in "${BASE_DIRS[@]}"; do
    [ -d "$base" ] || { echo "no such base: $base" >&2; exit 2; }
    for a in "$base"/*/; do
        cp -rn "$a"/. "$RUN/data/ja/" 2>/dev/null
    done
done

cp -r "$HERE/fixtures/game/ui" "$RUN/data/ja/" 2>/dev/null

cp "$ENGINE" "$RUN/"

for lib in "$BUILD/src/game"/*/*.so; do
    [ -f "$lib" ] && cp "$lib" "$RUN/"
done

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
} > "$RUN/data/ja/df3_retail.cfg"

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
      +set fs_basepath "$RUN" +set fs_homepath "$RUN/user" \
      +set com_errorDialog 0 +set con_notifytime 0 +set s_initsound 0 \
      +set com_game ja +set devMode 1 \
      +set com_maxfps "${DF3_RETAIL_MAXFPS:-15}" \
      +set r_mode -1 +set r_customwidth 1280 +set r_customheight 720 \
      +exec df3_retail.cfg \
) > "$RUN/run.log" 2>&1

SHOT="$RUN/user/ja/screenshots/df3_retail.tga"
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
